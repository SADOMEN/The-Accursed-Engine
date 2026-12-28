// Made by AI
#include "accursed/music/music.hpp"

#include <algorithm>
#include <vector>

#include "accursed/audio/audio.hpp"
#include "accursed/commands/commands.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/project/project.hpp"

namespace accursed {

namespace {

struct Track {
    PlayId id = 0;
    double level = 0, goal = 1, rate = 1; // rate is for each second
};

class MusicModule final : public Module, public Music, public GamePart {
public:
    ModuleInfo info() const override { return {"AI_accursed-music", {0, 1}, {{"music", {1, 0}}}, {{"audio", {1, 1}}, {"commands", {1, 0}}, {"game parts", {1, 0}}}}; }

    void start(Kernel& kernel) override {
        audio_ = &kernel.get<Audio>();
        parts_ = &kernel.get<GameParts>();
        parts_->add(*this);
        auto& commands = kernel.get<Commands>();
        const auto needsSound = [this](const std::string& name) {
            const auto& sounds = project_ ? project_->game().sounds : sounds_;
            const auto& all = loading_ ? loading_->sounds : sounds;
            if (std::none_of(all.begin(), all.end(), [&](const Sound& sound) { return sound.name == name; })) throw CommandError("There is no sound named '" + name + "'");
        };
        commands.add({"music", "music <sound>: plays it as music, instead of the music there was", [this](const std::string& rest, const Doer&) { play(rest, 1.5); }, needsSound});
        commands.add({"stop music", "stop music: lets the music fade away", [this](const std::string&, const Doer&) { play("", 1.5); }, {}});
        commands.add({"loudness", "loudness <group> <0 to 1>: how loud a group of sounds is, such as music", [this](const std::string& rest, const Doer&) {
            const auto [group, amount] = groupAnd(rest);
            audio_->setGroupLoudness(group, amount);
        }, [](const std::string& rest) { (void)groupAnd(rest); }});
        kernel.provide<Music>(*this);
    }

    void stop() noexcept override {
        parts_->remove(*this);
        tracks_.clear();
        name_.clear();
        project_ = nullptr;
        loading_ = nullptr;
    }

    void play(const std::string& sound, double fadeSeconds) override {
        if (sound == name_) return;
        const double rate = fadeSeconds > 0 ? 1 / fadeSeconds : 1e9;
        for (auto& track : tracks_) {
            track.goal = 0;
            track.rate = rate;
        }
        name_ = sound;
        if (sound.empty()) return;
        const PlayId id = audio_->playEverywhere(sound, true);
        audio_->setPlayLoudness(id, 0);
        tracks_.push_back({id, 0, 1, rate});
    }
    const std::string& playing() const override { return name_; }

    void tick(double seconds) override {
        std::erase_if(tracks_, [&](Track& track) {
            track.level = track.level < track.goal ? std::min(track.level + track.rate * seconds, track.goal) : std::max(track.level - track.rate * seconds, track.goal);
            audio_->setPlayLoudness(track.id, track.level);
            if (track.level > 0 || track.goal > 0) return false;
            audio_->stop(track.id);
            return true;
        });
    }

    // ---- As a part of the game ----

    std::vector<std::string> sceneSettings() const override { return {"music"}; }

    void load(const GameData& game) override {
        loading_ = &game;
        sounds_ = game.sounds;
        for (const auto& [name, scene] : game.scenes) {
            for (const auto& setting : scene.others) {
                if (setting.key != "music" || setting.value == "none") continue;
                if (std::none_of(sounds_.begin(), sounds_.end(), [&](const Sound& sound) { return sound.name == setting.value; })) throw ProjectError(setting.file, setting.line, "There is no [sound " + setting.value + "]");
            }
        }
    }

    // A scene without the setting keeps the music that plays, and 'music = none' ends it.
    void enter(Project& project, const RunningScene& scene) override {
        project_ = &project;
        loading_ = nullptr;
        for (const auto& setting : scene.data->others) {
            if (setting.key == "music") play(setting.value == "none" ? "" : setting.value, 1.5);
        }
    }
    void save(SaveData& to) const override { to["music"]["playing"] = name_; }
    void restore(const SaveData& from) override {
        const auto found = from.find("music");
        if (found == from.end() || !found->second.contains("playing")) return;
        const std::string& name = found->second.at("playing");
        if (name.empty() || audio_->sounds().contains(name)) play(name, 1.5);
    }

private:
    static std::pair<std::string, double> groupAnd(const std::string& rest) {
        const auto space = rest.rfind(' ');
        const auto amount = numberIn(space == std::string::npos ? "" : rest.substr(space + 1));
        if (!amount || *amount < 0 || *amount > 1) throw CommandError("'loudness' needs a group and a number from 0 to 1, such as: loudness music 0.5");
        return {trimmed(rest.substr(0, space)), *amount};
    }

    std::string name_;
    std::vector<Track> tracks_;
    std::vector<Sound> sounds_;
    const GameData* loading_ = nullptr; // while files are checked
    Audio* audio_ = nullptr;
    GameParts* parts_ = nullptr;
    Project* project_ = nullptr;
};

} // namespace

std::unique_ptr<Module> makeMusic() { return std::make_unique<MusicModule>(); }

} // namespace accursed
