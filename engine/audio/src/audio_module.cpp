// Made by AI
// Keeps track of what is playing, how far away it is and how loud that makes
// it. Making the sound itself is up to an AudioOutput.

#include "accursed/audio/audio.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

#include "accursed/kernel/kernel.hpp"
#include "accursed/world/geometry.hpp"
#include "accursed/world/world_module.hpp"

namespace accursed {

double loudnessAt(double distance, double volume) { return volume > 0 ? std::clamp(1 - distance / volume, 0.0, 1.0) : 0; }

namespace {

constexpr double closeBy = 1; // meters. Nearer than this, a sound moves to the middle instead of to one side

class Silent final : public AudioOutput {
public:
    void play(PlayId, std::shared_ptr<const SoundClip>, bool, double) override {}
    void place(PlayId, double, double) override {}
    void stop(PlayId) override {}
};

class AudioModule final : public Module, public Audio {
public:
    explicit AudioModule(std::string output) : wanted_(std::move(output)) {
        outputs_.add("speakers", makeSpeakers);
        outputs_.add("silent", [] { return std::make_unique<Silent>(); });
    }

    ModuleInfo info() const override { return {"AI_accursed-audio", {0, 1}, {{"audio", {1, 1}}}, {{"world", {1, 0}}}}; }

    void start(Kernel& kernel) override {
        world_ = &kernel.get<World>();
        sceneRemoved_ = kernel.messages().subscribe<SceneRemoved>([this](const SceneRemoved& message) {
            stopWhere([&](const Playing& one) { return one.scene == message.scene; });
        });
        kernel.provide<Audio>(*this);
    }

    void update(double seconds) override {
        heard_.clear();
        for (auto entry = playing_.begin(); entry != playing_.end();) {
            auto& [id, one] = *entry;
            const Sound& sound = sounds_.at(one.sound);
            const Scene* scene = world_->findScene(one.scene);
            const bool gone = one.object != 0 && !(scene && scene->has(one.object));
            if ((!scene && !one.scene.empty()) || (one.loops ? gone : one.age >= sound.length())) {
                silence(id, one);
                entry = playing_.erase(entry);
                continue;
            }
            if (one.object != 0 && !gone) one.position = scene->placement(one.object).position;
            if (one.scene == listener_.scene || one.scene.empty()) {
                heard_.push_back(hear(id, one, sound));
                sendOut(id, one, sound, heard_.back());
            } else {
                silence(id, one);
            }
            one.age += seconds;
            ++entry;
        }
    }

    void stop() noexcept override {
        sceneRemoved_.reset();
        output_.reset();
        playing_.clear();
        heard_.clear();
        sounds_.clear();
        listener_ = {};
        world_ = nullptr;
    }

    void setSounds(const std::vector<Sound>& sounds) override {
        std::map<std::string, Sound> all;
        for (const auto& sound : sounds) {
            checkVolume(sound.volume);
            if (sound.name.empty()) throw AudioError("A sound needs a name");
            checkLoudness(sound.loudness);
            if (!(sound.length() > 0)) throw AudioError("The sound '" + sound.name + "' has to last longer than 0 seconds");
            if (!all.emplace(sound.name, sound).second) throw AudioError("There are two sounds named '" + sound.name + "'");
        }
        stopWhere([&](const Playing& one) { return !all.contains(one.sound) || all.at(one.sound).clip != sounds_.at(one.sound).clip; });
        sounds_ = std::move(all);
    }
    const std::map<std::string, Sound>& sounds() const override { return sounds_; }

    void setVolume(const std::string& sound, double meters) override {
        checkVolume(meters);
        find(sound).volume = meters;
    }

    PlayId play(const std::string& sound, const std::string& scene, ObjectId object, bool loops) override {
        const Scene* found = world_->findScene(scene);
        if (!found || !found->has(object)) throw AudioError("Scene '" + scene + "' has no object " + std::to_string(object) + " to play a sound");
        return begin({sound, scene, object, found->placement(object).position, loops});
    }
    PlayId playAt(const std::string& sound, const std::string& scene, Vec3 position, bool loops) override {
        if (!world_->findScene(scene)) throw AudioError("There is no scene named '" + scene + "' to play a sound in");
        return begin({sound, scene, 0, position, loops});
    }
    PlayId playEverywhere(const std::string& sound, bool loops) override { return begin({sound, "", 0, {}, loops}); }
    void setPlayLoudness(PlayId id, double loudness) override {
        checkLoudness(loudness);
        if (const auto found = playing_.find(id); found != playing_.end()) found->second.loudness = loudness;
    }
    void stop(PlayId id) override {
        const auto found = playing_.find(id);
        if (found == playing_.end()) return;
        silence(id, found->second);
        playing_.erase(found);
    }

    void setListener(const Listener& listener) override { listener_ = listener; }
    const std::vector<HeardSound>& heard() const override { return heard_; }
    void setLoudness(double loudness) override {
        checkLoudness(loudness);
        loudness_ = loudness;
    }
    void setGroupLoudness(const std::string& group, double loudness) override {
        checkLoudness(loudness);
        groups_[group] = loudness;
    }
    double groupLoudness(const std::string& group) const override {
        const auto found = groups_.find(group);
        return found == groups_.end() ? 1 : found->second;
    }
    PartShelf<AudioOutput>& outputs() override { return outputs_; }

private:
    struct Playing {
        std::string sound, scene;
        ObjectId object = 0;
        Vec3 position;
        bool loops = false;
        double age = 0;    // seconds
        bool sent = false; // whether the output is playing it
        double loudness = 1;
    };

    static void checkLoudness(double loudness) {
        if (!(loudness >= 0 && loudness <= 1)) throw AudioError("Loudness has to be from 0 to 1");
    }
    static void checkVolume(double meters) {
        if (!(meters >= 0 && meters <= Sound::mostVolume)) throw AudioError("A sound's volume has to be from 0 to 200 meters");
    }

    Sound& find(const std::string& name) {
        const auto found = sounds_.find(name);
        if (found == sounds_.end()) throw AudioError("There is no sound named '" + name + "'");
        return found->second;
    }

    PlayId begin(Playing one) {
        (void)find(one.sound);
        playing_[++last_] = std::move(one);
        return last_;
    }

    [[nodiscard]] HeardSound hear(PlayId id, const Playing& one, const Sound& sound) const {
        if (one.scene.empty() || sound.everywhere) return {id, one.sound, one.object, listener_.position, 0, one.loudness, 0};
        const Vec3 way = geometry::minus(one.position, listener_.position);
        const double distance = std::sqrt(geometry::dot(way, way));
        const double side = geometry::dot(way, listener_.right) / std::max(distance, closeBy);
        return {id, one.sound, one.object, one.position, distance, loudnessAt(distance, sound.volume) * one.loudness, std::clamp(side, -1.0, 1.0)};
    }

    // Only what can be heard is sent to the output. The rest goes on in silence, so it is at the right moment later.
    void sendOut(PlayId id, Playing& one, const Sound& sound, const HeardSound& heard) {
        if (!sound.clip || heard.loudness <= 0) {
            silence(id, one);
            return;
        }
        if (!output_) {
            try {
                output_ = outputs_.make(wanted_);
            } catch (const AudioError&) {
                output_ = outputs_.make("silent"); // a computer without speakers can still play the game
            }
        }
        if (!one.sent) output_->play(id, sound.clip, one.loops, std::fmod(one.age, sound.length()));
        one.sent = true;
        output_->place(id, heard.loudness * sound.loudness * groupLoudness(sound.group) * loudness_, heard.side);
    }

    void silence(PlayId id, Playing& one) {
        if (std::exchange(one.sent, false)) output_->stop(id);
    }

    template <typename Which>
    void stopWhere(const Which& which) {
        for (auto entry = playing_.begin(); entry != playing_.end();) {
            if (!which(entry->second)) {
                ++entry;
                continue;
            }
            silence(entry->first, entry->second);
            entry = playing_.erase(entry);
        }
    }

    std::string wanted_;
    PartShelf<AudioOutput> outputs_{"audio output"};
    std::unique_ptr<AudioOutput> output_;
    World* world_ = nullptr;
    std::map<std::string, Sound> sounds_;
    std::map<PlayId, Playing> playing_;
    PlayId last_ = 0;
    Listener listener_;
    std::vector<HeardSound> heard_;
    double loudness_ = 1;
    std::map<std::string, double> groups_;
    Subscription sceneRemoved_;
};

} // namespace

std::unique_ptr<Module> makeAudio(std::string output) { return std::make_unique<AudioModule>(std::move(output)); }

} // namespace accursed
