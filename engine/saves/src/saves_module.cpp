// Made by AI
#include "accursed/saves/saves.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <ctime>
#include <map>
#include <utility>

#include "accursed/commands/commands.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/project/project.hpp"
#include "accursed/work/work.hpp"

namespace accursed {

namespace {

constexpr const char* usualName = "game"; // for 'save' without a name
constexpr const char* autosaveName = "autosave";

std::string timeNow() {
    const std::time_t now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm parts{};
#ifdef _WIN32
    localtime_s(&parts, &now);
#else
    localtime_r(&now, &parts);
#endif
    char text[32]{};
    std::strftime(text, sizeof(text), "%Y-%m-%d %H:%M:%S", &parts);
    return text;
}

class SavesModule final : public Module, public Saves, public GamePart {
public:
    SavesModule() { storages_.add("files", makeFileStorage); }

    ModuleInfo info() const override {
        return {"AI_accursed-saves", {0, 1}, {{"saves", {1, 1}}}, {{"commands", {1, 0}}, {"game parts", {1, 0}}, {"work", {1, 0}}}};
    }

    void start(Kernel& kernel) override {
        messages_ = &kernel.messages();
        work_ = &kernel.get<Work>();
        parts_ = &kernel.get<GameParts>();
        parts_->add(*this);
        auto& commands = kernel.get<Commands>();
        const auto check = [](const std::string& rest) { (void)checkName(rest); };
        commands.add({"save", "save <name>: saves the game. The name can be left out", [this](const std::string& rest, const Doer&) { save(rest); }, check});
        commands.add({"open save", "open save <name>: goes on from a saved game", [this](const std::string& rest, const Doer&) { open(rest); }, check});
        // "saved" and "saved my game" are 1 when there is one.
        commands.addReader([this](const std::string& name, const Doer&) -> std::optional<std::string> {
            if (name != "saved" && !name.starts_with("saved ")) return std::nullopt;
            const std::string wanted = name.size() > 6 ? name.substr(6) : usualName;
            const auto names = storage().names();
            return std::find(names.begin(), names.end(), wanted) != names.end() ? "1" : "0";
        });
        kernel.provide<Saves>(*this);
    }

    void stop() noexcept override {
        try {
            if (work_) work_->finish();
        } catch (const std::exception&) {
            // Only what listens to messages can throw here, and the game is ending.
        }
        if (parts_) parts_->remove(*this);
        project_ = nullptr;
        storage_.reset();
        sinceSave_ = 0;
        entered_.clear();
        own_.clear();
        held_ = false;
    }

    void save(const std::string& given) override {
        const std::string name = nameOr(given);
        if (!project_) throw SaveError("There is no game to save yet");
        SaveData data = project_->save();
        data["saved game"] = {{"version", std::to_string(version_)}, {"when", timeNow()}, {"scene", project_->currentScene()}};
        sinceSave_ = 0;
        // Only one at a time, so that the last one is what is kept.
        work_->finish();
        work_->start([to = storageShared(), name, text = writeSave(data)] { to->write(name, text); }, [this, name](const std::string& problem) {
            if (problem.empty()) messages_->publish(GameSaved{name});
            else messages_->publish(SaveFailed{name, problem});
        });
    }

    void open(const std::string& given) override {
        const std::string name = nameOr(given);
        if (!project_) throw SaveError("There is no game to go on with yet");
        const auto text = storage().read(name);
        if (!text) throw SaveError("There is no saved game named '" + name + "'");
        SaveData data = readSave(*text, name);
        const int version = versionOf(data);
        if (version > version_) throw SaveError("The saved game '" + name + "' is from a newer version of this game");
        for (int from = version; from < version_; ++from) {
            if (const auto found = renames_.find(from); found != renames_.end()) rename(data, found->second);
            if (const auto found = upgrades_.find(from); found != upgrades_.end()) found->second(data);
        }
        project_->restore(std::move(data));
        messages_->publish(GameOpened{name});
    }

    void remove(const std::string& given) override { storage().remove(checkName(given)); }

    std::vector<SavedGame> list() override {
        std::vector<SavedGame> all;
        for (const auto& name : storage().names()) {
            try {
                SaveData data = readSave(storage().read(name).value_or(""), name);
                auto& about = data["saved game"];
                all.push_back({name, about["scene"], about["when"]});
            } catch (const std::exception&) {
                all.push_back({name, "", ""}); // damaged, but it can still be removed
            }
        }
        std::stable_sort(all.begin(), all.end(), [](const SavedGame& a, const SavedGame& b) { return a.when > b.when; });
        return all;
    }

    void useName(const std::string& name) override { own_ = name.empty() ? "" : checkName(name); }

    void holdAutosaves(bool hold) override {
        held_ = hold;
        sinceSave_ = 0;
        soon_ = false;
    }

    void addUpgrade(int from, Upgrade upgrade) override { upgrades_[from] = std::move(upgrade); }
    PartShelf<SaveStorage>& storages() override { return storages_; }

    // ---- As a part of the game ----

    std::vector<std::string> sections() const override { return {"saves", "save"}; }

    void load(const GameData& game) override {
        double every = 0;
        bool scenes = false;
        int version = 1;
        std::string kind = "files";
        std::map<int, std::map<std::string, std::string>> renames;
        for (const auto& [scene, section] : game.others) {
            if (section.kind == "saves") {
                Fields fields(section);
                every = fields.number("autosave", 0);
                scenes = fields.yes("save new scenes", false);
                const double number = fields.number("version", 1);
                kind = fields.text("storage", kind);
                fields.finish();
                if (every < 0) throw ProjectError(section.file, section.line, "'autosave' should be a number of seconds, or 0 for never");
                if (number < 1 || number > 1e6 || number != std::floor(number)) throw ProjectError(section.file, section.line, "'version' should be a whole number of 1 or more");
                if (!storages_.has(kind)) throw ProjectError(section.file, section.line, "There is no storage named '" + kind + "'");
                version = static_cast<int>(number);
            } else if (section.kind == "save") {
                // [save upgrade 1]: the old name of something, and the new one.
                const auto [word, rest] = firstWord(section.name);
                const auto from = numberIn(rest);
                if (word != "upgrade" || !from) throw ProjectError(section.file, section.line, "This should be [save upgrade <version>], such as [save upgrade 1]");
                for (const auto& setting : section.settings) renames[static_cast<int>(*from)][setting.key] = setting.value;
            }
        }
        autosave_ = every;
        newScenes_ = scenes;
        version_ = version;
        renames_ = std::move(renames);
        folder_ = game.folder;
        if (kind != kind_) storage_.reset();
        kind_ = kind;
    }

    void enter(Project& project, const RunningScene& scene) override {
        project_ = &project;
        const bool isNew = !entered_.empty() && entered_ != scene.name;
        entered_ = scene.name;
        soon_ = newScenes_ && isNew;
    }
    void restore(const SaveData&) override { soon_ = false; } // it was just opened

    void tick(double seconds) override {
        if (held_) return;
        if (project_ && !project_->paused()) sinceSave_ += seconds;
        if (!soon_ && (autosave_ <= 0 || sinceSave_ < autosave_)) return;
        soon_ = false;
        save(own_.empty() ? autosaveName : own_);
    }

private:
    // The name to use, or a SaveError. It becomes the name of a file, so only simple ones are fine.
    static std::string checkName(const std::string& given) {
        const std::string name = trimmed(given);
        if (name.empty()) return usualName;
        const bool fine = name.size() <= 60 && std::all_of(name.begin(), name.end(), [](char c) {
            return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ' || c == '-' || c == '_';
        });
        if (!fine) throw SaveError("'" + name + "' cannot be the name of a saved game. Use letters, numbers, spaces, - and _");
        return name;
    }

    [[nodiscard]] std::string nameOr(const std::string& given) const { return trimmed(given).empty() && !own_.empty() ? own_ : checkName(given); }

    static int versionOf(const SaveData& data) {
        const auto about = data.find("saved game");
        if (about == data.end()) return 1;
        const auto version = about->second.find("version");
        return version == about->second.end() ? 1 : static_cast<int>(numberIn(version->second).value_or(1));
    }

    static void rename(SaveData& data, const std::map<std::string, std::string>& names) {
        for (auto& [group, values] : data) {
            if (group == "saved game") continue;
            for (const auto& [before, after] : names) {
                // "item gem" only means the item, and "block stone" the blocks that were built.
                if (before.starts_with("item ")) {
                    if (group != "items" && !group.ends_with("/items")) continue; // also those of guests
                    if (auto found = values.extract(before.substr(5))) {
                        found.key() = after;
                        values.insert(std::move(found));
                    }
                    continue;
                }
                if (before.starts_with("block ")) {
                    if (group != "blocks" && !group.ends_with("/blocks")) continue;
                    for (auto& [place, built] : values) {
                        const auto line = built.find('|');
                        if (line != std::string::npos && built.substr(line + 1) == before.substr(6)) built = built.substr(0, line + 1) + after;
                    }
                    continue;
                }
                if (auto found = values.extract(before)) {
                    found.key() = after;
                    values.insert(std::move(found));
                }
            }
        }
    }

    std::shared_ptr<SaveStorage> storageShared() {
        if (!storage_) {
            storage_ = storages_.make(kind_);
            storage_->open(folder_);
        }
        return storage_;
    }
    SaveStorage& storage() {
        work_->finish();
        return *storageShared();
    }

    PartShelf<SaveStorage> storages_{"save storage"};
    std::shared_ptr<SaveStorage> storage_;
    std::string kind_ = "files";
    std::filesystem::path folder_;
    double autosave_ = 0, sinceSave_ = 0; // seconds
    bool newScenes_ = false, soon_ = false, held_ = false;
    int version_ = 1;
    std::string entered_, own_; // the scene, and the name to use in place of the usual ones
    std::map<int, std::map<std::string, std::string>> renames_;
    std::map<int, Upgrade> upgrades_;
    MessageBus* messages_ = nullptr;
    Work* work_ = nullptr;
    GameParts* parts_ = nullptr;
    Project* project_ = nullptr;
};

} // namespace

std::unique_ptr<Module> makeSaves() { return std::make_unique<SavesModule>(); }

} // namespace accursed
