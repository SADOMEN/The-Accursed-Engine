// Made by AI
// Plays sounds with XAudio2, which is part of Windows.

#include <windows.h>

#include <wrl/client.h>
#include <xaudio2.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>
#include <utility>
#include <vector>

#include "accursed/audio/output.hpp"

namespace accursed {

namespace {

using Microsoft::WRL::ComPtr;

void check(HRESULT result, const char* doing) {
    if (FAILED(result)) throw AudioError(std::string("Windows could not play sound while ") + doing);
}

class Speakers final : public AudioOutput {
public:
    Speakers() {
        const bool usesCom = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED));
        try {
            check(XAudio2Create(&engine_), "starting");
            check(engine_->CreateMasteringVoice(&all_), "looking for speakers");
        } catch (...) {
            engine_.Reset();
            if (usesCom) CoUninitialize();
            throw;
        }
        usesCom_ = usesCom;
        XAUDIO2_VOICE_DETAILS details{};
        all_->GetVoiceDetails(&details);
        channels_ = details.InputChannels;
    }
    ~Speakers() override {
        for (auto& [id, voice] : voices_) voice.voice->DestroyVoice();
        all_->DestroyVoice();
        engine_.Reset();
        if (usesCom_) CoUninitialize();
    }
    Speakers(const Speakers&) = delete;
    Speakers& operator=(const Speakers&) = delete;

    void play(PlayId id, std::shared_ptr<const SoundClip> clip, bool loops, double fromSeconds) override {
        stop(id);
        WAVEFORMATEX format{};
        format.wFormatTag = WAVE_FORMAT_PCM;
        format.nChannels = 1;
        format.nSamplesPerSec = static_cast<DWORD>(clip->rate);
        format.wBitsPerSample = 16;
        format.nBlockAlign = 2;
        format.nAvgBytesPerSec = format.nSamplesPerSec * 2;
        IXAudio2SourceVoice* voice = nullptr;
        check(engine_->CreateSourceVoice(&voice, &format), "starting a sound");
        voices_[id] = {voice, clip};
        place(id, 0, 0);
        XAUDIO2_BUFFER buffer{};
        buffer.Flags = XAUDIO2_END_OF_STREAM;
        buffer.AudioBytes = static_cast<UINT32>(clip->samples.size() * sizeof(std::int16_t));
        buffer.pAudioData = reinterpret_cast<const BYTE*>(clip->samples.data());
        buffer.PlayBegin = static_cast<UINT32>(std::clamp(fromSeconds * clip->rate, 0.0, static_cast<double>(clip->samples.size() - 1)));
        buffer.LoopCount = loops ? XAUDIO2_LOOP_INFINITE : 0;
        check(voice->SubmitSourceBuffer(&buffer), "sending a sound");
        check(voice->Start(), "starting a sound");
    }

    // As loud in total on every side. Only the front speakers are used.
    void place(PlayId id, double loudness, double side) override {
        const auto found = voices_.find(id);
        if (found == voices_.end()) return;
        std::vector<float> parts(channels_);
        const double angle = (side + 1) * std::numbers::pi / 4;
        if (channels_ == 1) parts[0] = static_cast<float>(loudness);
        else {
            parts[0] = static_cast<float>(loudness * std::cos(angle));
            parts[1] = static_cast<float>(loudness * std::sin(angle));
        }
        found->second.voice->SetOutputMatrix(nullptr, 1, channels_, parts.data());
    }

    void stop(PlayId id) override {
        const auto found = voices_.find(id);
        if (found == voices_.end()) return;
        found->second.voice->DestroyVoice(); // waits until nothing reads the clip anymore
        voices_.erase(found);
    }

private:
    struct Voice {
        IXAudio2SourceVoice* voice = nullptr;
        std::shared_ptr<const SoundClip> clip; // has to stay while it plays
    };
    ComPtr<IXAudio2> engine_;
    IXAudio2MasteringVoice* all_ = nullptr;
    UINT32 channels_ = 2;
    std::map<PlayId, Voice> voices_;
    bool usesCom_ = false;
};

} // namespace

std::unique_ptr<AudioOutput> makeSpeakers() { return std::make_unique<Speakers>(); }

} // namespace accursed
