// Made by AI
// Plays sounds on Linux with ALSA. The usual sound programs of desktops, PipeWire and PulseAudio, listen to it.

#include <alsa/asoundlib.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <map>
#include <mutex>
#include <numbers>
#include <thread>
#include <vector>

#include "accursed/audio/output.hpp"

namespace accursed {

namespace {

constexpr unsigned rate = 48000;         // samples per second
constexpr std::size_t piece = 480;       // samples that are mixed at once, which is 10 milliseconds
constexpr unsigned ahead = 50000;        // microseconds. Longer never stutters, shorter is heard sooner

void quiet(const char*, int, const char*, int, const char*, ...) {}

void check(int result, const char* doing) {
    if (result < 0) throw AudioError(std::string("Linux could not play sound while ") + doing + ": " + snd_strerror(result));
}

class Speakers final : public AudioOutput {
public:
    Speakers() {
        snd_lib_error_set_handler(quiet); // it writes about everything it tries
        check(snd_pcm_open(&to_, "default", SND_PCM_STREAM_PLAYBACK, 0), "looking for speakers");
        if (const int result = snd_pcm_set_params(to_, SND_PCM_FORMAT_S16, SND_PCM_ACCESS_RW_INTERLEAVED, 2, rate, 1, ahead); result < 0) {
            snd_pcm_close(to_);
            check(result, "starting");
        }
        mixer_ = std::thread([this] { mix(); });
    }
    ~Speakers() override {
        ends_ = true;
        mixer_.join();
        snd_pcm_drop(to_);
        snd_pcm_close(to_);
    }
    Speakers(const Speakers&) = delete;
    Speakers& operator=(const Speakers&) = delete;

    void play(PlayId id, std::shared_ptr<const SoundClip> clip, bool loops, double fromSeconds) override {
        if (clip->samples.empty()) return stop(id);
        Voice voice;
        voice.at = std::clamp(fromSeconds * clip->rate, 0.0, static_cast<double>(clip->samples.size() - 1));
        voice.clip = std::move(clip);
        voice.loops = loops;
        const std::lock_guard lock(using_);
        voices_[id] = std::move(voice);
    }

    // As loud in total on every side.
    void place(PlayId id, double loudness, double side) override {
        const std::lock_guard lock(using_);
        const auto found = voices_.find(id);
        if (found == voices_.end()) return;
        const double angle = (side + 1) * std::numbers::pi / 4;
        found->second.wanted[0] = loudness * std::cos(angle);
        found->second.wanted[1] = loudness * std::sin(angle);
    }

    void stop(PlayId id) override {
        const std::lock_guard lock(using_);
        voices_.erase(id);
    }

private:
    struct Voice {
        std::shared_ptr<const SoundClip> clip;
        double at = 0; // in samples of the clip
        bool loops = false, ended = false;
        double wanted[2]{}, now[2]{}; // how loud it is on the left and right. It gets there bit by bit, without a click
    };

    static void add(Voice& voice, std::vector<double>& sum) {
        const auto& samples = voice.clip->samples;
        const auto size = static_cast<double>(samples.size());
        const double step = static_cast<double>(voice.clip->rate) / rate;
        const double change[2]{(voice.wanted[0] - voice.now[0]) / piece, (voice.wanted[1] - voice.now[1]) / piece};
        for (std::size_t i = 0; i < piece && !voice.ended; ++i) {
            const auto first = static_cast<std::size_t>(voice.at);
            const std::size_t next = first + 1 < samples.size() ? first + 1 : voice.loops ? 0 : first;
            const double part = voice.at - static_cast<double>(first), value = samples[first] * (1 - part) + samples[next] * part;
            for (std::size_t c = 0; c < 2; ++c) {
                voice.now[c] += change[c];
                sum[i * 2 + c] += value * voice.now[c];
            }
            voice.at += step;
            if (voice.at >= size) {
                if (voice.loops) voice.at = std::fmod(voice.at, size);
                else voice.ended = true;
            }
        }
    }

    void mix() {
        std::vector<double> sum(piece * 2);
        std::vector<std::int16_t> out(piece * 2);
        while (!ends_) {
            std::fill(sum.begin(), sum.end(), 0.0);
            {
                const std::lock_guard lock(using_);
                for (auto& [id, voice] : voices_) add(voice, sum);
            }
            for (std::size_t i = 0; i < sum.size(); ++i) out[i] = static_cast<std::int16_t>(std::clamp(std::lround(sum[i]), -32768L, 32767L));
            // Waits until there is room. After a stutter, or when the computer slept, it goes on.
            for (std::size_t done = 0; done < piece && !ends_;) {
                snd_pcm_sframes_t count = snd_pcm_writei(to_, out.data() + done * 2, piece - done);
                if (count < 0) count = snd_pcm_recover(to_, static_cast<int>(count), 1);
                if (count < 0) return; // the speakers are gone. The game goes on without sound
                done += static_cast<std::size_t>(count);
            }
        }
    }

    snd_pcm_t* to_ = nullptr;
    std::mutex using_; // the voices are changed by the game and read by the mixer
    std::map<PlayId, Voice> voices_;
    std::atomic<bool> ends_ = false;
    std::thread mixer_;
};

} // namespace

std::unique_ptr<AudioOutput> makeSpeakers() { return std::make_unique<Speakers>(); }

} // namespace accursed
