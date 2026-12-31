// Made by AI
#include <algorithm>
#include <cstdint>
#include <map>
#include <set>
#include <sstream>
#include <vector>

#include "accursed/commands/commands.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/looks/looks.hpp"
#include "accursed/network/network.hpp"
#include "accursed/outfits/outfits.hpp"
#include "accursed/project/game_part.hpp"
#include "accursed/project/project.hpp"
#include "accursed/project/text_file.hpp"

namespace accursed {

namespace {

struct Outfit {
    std::vector<std::pair<std::string, std::vector<std::string>>> looks; // the name of a [look], and what it can be. Without any it is all of them
    std::string file;
    int line = 0;
};

std::vector<std::string> parts(const std::string& text, char between) {
    std::vector<std::string> all;
    std::istringstream words(text);
    for (std::string one; std::getline(words, one, between);) {
        if (one = trimmed(one); !one.empty()) all.push_back(one);
    }
    return all;
}

class OutfitsModule final : public Module, public Outfits, public GamePart {
public:
    ModuleInfo info() const override {
        return {"AI_accursed-outfits", {0, 1}, {{"outfits", {1, 0}}}, {{"looks", {1, 0}}, {"network", {1, 3}}, {"game parts", {1, 2}}}};
    }
    void start(Kernel& kernel) override {
        looks_ = &kernel.get<Looks>();
        network_ = &kernel.get<Network>();
        parts_ = &kernel.get<GameParts>();
        parts_->add(*this);
        kernel.provide<Outfits>(*this);
    }
    void stop() noexcept override {
        parts_->remove(*this);
        project_ = nullptr;
    }

    std::string of(ObjectId object) const override {
        if (!project_) return "";
        for (const auto& one : project_->objects()) {
            if (one.id != object || !one.data) continue;
            const auto found = outfits_.find({scene_, one.data->name});
            return found == outfits_.end() ? "" : chosen(found->second, one.name);
        }
        return "";
    }

    // ---- As a part of the game ----

    std::vector<std::string> objectSettings() const override { return {"looks"}; }
    void load(const GameData& game) override {
        std::map<std::pair<std::string, std::string>, Outfit> outfits;
        for (const auto& [name, scene] : game.scenes) {
            for (const auto& object : scene.objects) {
                const Section section = othersOf(object);
                Fields fields(section);
                if (!fields.find("looks")) continue;
                Outfit made{.looks = {}, .file = section.file, .line = section.line};
                for (const auto& one : parts(fields.text("looks", ""), ';')) {
                    const auto colon = one.find(':');
                    made.looks.push_back({trimmed(one.substr(0, colon)), colon == std::string::npos ? std::vector<std::string>{} : parts(one.substr(colon + 1), ',')});
                }
                outfits[{name, object.name}] = std::move(made);
            }
        }
        outfits_ = std::move(outfits);
    }
    void check(const GameData& /*game*/) override {
        if (outfits_.empty()) return;
        const auto all = looks_->choices();
        for (const auto& [name, outfit] : outfits_) {
            for (const auto& [look, titles] : outfit.looks) {
                const auto found = std::find_if(all.begin(), all.end(), [&wanted = look](const auto& one) { return one.first == wanted; });
                if (found == all.end()) throw ProjectError(outfit.file, outfit.line, "There is no [look " + look + "]");
                for (const auto& title : titles) {
                    if (std::find(found->second.begin(), found->second.end(), title) == found->second.end()) throw ProjectError(outfit.file, outfit.line, "'" + look + "' has no choice named '" + title + "'");
                }
            }
        }
    }
    void enter(Project& project, const RunningScene& scene) override {
        project_ = &project;
        scene_ = scene.name;
        dressed_.clear();
    }
    void leave() override {
        project_ = nullptr;
        dressed_.clear();
    }
    void tick(double /*seconds*/) override {
        if (!project_ || outfits_.empty()) return;
        std::set<ObjectId> there;
        for (const auto& one : project_->objects()) {
            if (!one.data) continue;
            const auto found = outfits_.find({scene_, one.data->name});
            if (found == outfits_.end()) continue;
            there.insert(one.id);
            if (!dressed_.contains(one.id)) looks_->dress(one.id, chosen(found->second, one.name));
        }
        dressed_ = std::move(there);
    }

private:
    // By the name that it has at the host, so that everybody sees the same.
    [[nodiscard]] std::string chosen(const Outfit& outfit, const std::string& name) const {
        std::uint32_t luck = 2166136261u;
        for (const char c : network_->role() == NetworkRole::guest ? network_->nameThere(name) : name) luck = (luck ^ static_cast<unsigned char>(c)) * 16777619u;
        const auto next = [&](std::size_t count) {
            luck = (luck ^ (luck >> 15)) * 2246822519u + 2654435769u;
            return static_cast<std::size_t>(luck ^ (luck >> 13)) % count;
        };
        const auto all = looks_->choices();
        std::string line;
        for (const auto& [look, titles] : outfit.looks) {
            const auto found = std::find_if(all.begin(), all.end(), [&wanted = look](const auto& one) { return one.first == wanted; });
            if (found == all.end() || found->second.empty()) continue;
            const auto& from = titles.empty() ? found->second : titles;
            line += (line.empty() ? "" : ";") + look + "=" + from[next(from.size())];
        }
        return line;
    }

    std::map<std::pair<std::string, std::string>, Outfit> outfits_; // by scene and object
    std::set<ObjectId> dressed_;
    std::string scene_;
    Looks* looks_ = nullptr;
    Network* network_ = nullptr;
    GameParts* parts_ = nullptr;
    Project* project_ = nullptr;
};

} // namespace

std::unique_ptr<Module> makeOutfits() { return std::make_unique<OutfitsModule>(); }

} // namespace accursed
