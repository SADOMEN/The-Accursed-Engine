// Made by AI
#include "accursed/weather/weather.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <optional>
#include <random>
#include <set>
#include <sstream>
#include <utility>
#include <vector>

#include "accursed/building/building.hpp"
#include "accursed/commands/commands.hpp"
#include "accursed/day/day.hpp"
#include "accursed/effects/effects.hpp"
#include "accursed/growing/growing.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/network/network.hpp"
#include "accursed/project/project.hpp"
#include "accursed/rendering/rendering.hpp"
#include "accursed/world/geometry.hpp"
#include "accursed/world/world_module.hpp"

namespace accursed {

namespace {

// ---- Numbers worth changing ----
constexpr double comes = 12;             // seconds until a weather is there completely, and until it is gone
constexpr int roofsUpTo = 40;            // blocks above the ground where something can be in the way of the sky
constexpr double windTurns = 0.01;       // how fast the wind turns, in whole turns each second
constexpr double strikeNear = 12, strikeFar = 60; // meters from a player
constexpr int strikeLooks = 5;           // places that lightning looks at, before it takes the highest
constexpr double strikeHits = 2.5;       // meters
constexpr double boltStays = 0.22, flashStays = 0.45; // seconds
constexpr double boltHigh = 70, boltWide = 0.35;
constexpr int boltParts = 16;
constexpr int coverReach = 28;           // meters around a player where blocks such as snow come to lie
constexpr std::size_t mostCovers = 500;
constexpr double growsEvery = 4;         // seconds
constexpr int growsReach = 40;           // meters around a player
constexpr double tellsEvery = 10;        // seconds between two messages to guests
const std::string channel = "weather";

struct WeatherKind {
    std::string name, title;
    std::string scene;                   // or empty for all
    int turns = 1;                       // in each round through all of them. 0 never comes by itself
    double lasts = 300;
    std::vector<std::string> where;      // climates, biomes and groups, or empty for everywhere
    std::vector<std::string> always;     // the same, where it never ends
    std::optional<double> above, below;  // degrees
    std::vector<std::string> otherwise;  // where it does not fit, the first of these that does
    std::string effect;
    Clouds clouds;
    double wind = 0, warmer = 0, grows = 1;
    double lightning = 0;                // seconds between two, or 0 for none
    std::string strikeEffect, whenStruck, hits, hitsPlayer;
    std::string covers;
    double coverEvery = 0.5, coverStays = 240;
    std::string starts, ends;            // commands
    std::string file;
    int line = 0;
};

struct Cover {
    std::string block;
    double left = 0; // seconds
};

std::vector<std::string> namesIn(const std::string& text) {
    std::vector<std::string> all;
    std::istringstream words(text);
    for (std::string name; std::getline(words, name, ',');) {
        if (!trimmed(name).empty()) all.push_back(trimmed(name));
    }
    return all;
}

class WeatherModule final : public Module, public Weather, public GamePart {
public:
    ModuleInfo info() const override {
        return {"AI_accursed-weather", {0, 1}, {{"weather", {1, 0}}},
                {{"world", {1, 0}}, {"rendering", {1, 7}}, {"blocks", {1, 3}}, {"world building", {2, 10}}, {"day", {1, 1}}, {"effects", {1, 1}}, {"growing", {1, 0}}, {"network", {1, 3}}, {"commands", {1, 0}}, {"game parts", {1, 2}}}};
    }

    void start(Kernel& kernel) override {
        world_ = &kernel.get<World>();
        rendering_ = &kernel.get<Rendering>();
        blocks_ = &kernel.get<Blocks>();
        building_ = &kernel.get<WorldBuilding>();
        day_ = &kernel.get<Day>();
        effects_ = &kernel.get<Effects>();
        growing_ = &kernel.get<Growing>();
        network_ = &kernel.get<Network>();
        commands_ = &kernel.get<Commands>();
        messages_ = &kernel.messages();
        parts_ = &kernel.get<GameParts>();
        parts_->add(*this);
        heard_ = messages_->subscribe<ChannelHeard>([this](const ChannelHeard& message) {
            if (message.channel == channel && project_ && guest()) fromHost(message.text);
        });
        arrived_ = messages_->subscribe<GuestArrived>([this](const GuestArrived& one) {
            if (!kinds_.empty()) network_->send(channel, words(), one.number);
        });
        const auto wanted = [this](const std::string& rest) {
            const auto space = rest.find_last_of(' ');
            const auto seconds = space == std::string::npos ? std::nullopt : numberIn(rest.substr(space + 1));
            const std::string name = seconds ? trimmed(rest.substr(0, space)) : rest;
            if (!kinds_.contains(name)) throw CommandError("There is no [weather " + name + "]");
            if (seconds && *seconds <= 0) throw CommandError("A weather needs more than 0 seconds");
            return std::pair{name, seconds.value_or(0)};
        };
        commands_->add({"weather", "weather <name> <seconds>: starts a [weather] now. Without the seconds it lasts as long as usual", [this, wanted](const std::string& rest, const Doer&) {
            const auto [name, seconds] = wanted(rest);
            change(name, seconds);
        }, [wanted](const std::string& rest) { (void)wanted(rest); }});
        commands_->add({"lightning", "lightning: strikes near the place where the command is done", [this](const std::string&, const Doer& doer) {
            const Scene* scene = scene_.empty() ? nullptr : world_->findScene(scene_);
            for (const ObjectId id : {ObjectId{0}, doer.object, doer.player}) {
                if (id == 0 ? !doer.at : !scene || !scene->has(id)) continue;
                const BlockPlace at = blockAt(id == 0 ? *doer.at : scene->placement(id).position);
                return strike(at.x, at.z);
            }
        }, [](const std::string& rest) {
            if (!rest.empty()) throw CommandError("'" + rest + "' does not belong here");
        }});
        commands_->addReader([this](const std::string& name, const Doer& doer) -> std::optional<std::string> {
            if (kinds_.empty()) return std::nullopt;
            if (name == "weather") return here_;
            if (name == "weather title") return here_.empty() ? "" : kinds_.at(here_).title;
            if (name == "wind") return std::to_string(std::lround(speedOf(wind())));
            if (name == "outside" && blocks_->find(scene_)) {
                const Scene* scene = world_->findScene(scene_);
                for (const ObjectId id : {doer.object, doer.player, project_ ? project_->player() : 0}) {
                    if (id != 0 && scene && scene->has(id)) return outside(blockAt(scene->placement(id).position)) ? "yes" : "no";
                }
            }
            return std::nullopt;
        });
        kernel.provide<Weather>(*this);
    }

    void stop() noexcept override {
        parts_->remove(*this);
        kinds_.clear();
        scene_.clear();
        project_ = nullptr;
    }

    const std::string& front() const override { return front_; }
    const std::string& here() const override { return here_; }
    double strength() const override { return strength_; }

    std::string at(const BlockPlace& place) const override {
        // Other dimensions have no weather.
        if (project_ && project_->areaAt({static_cast<double>(place.x), 0, static_cast<double>(place.z)}).region != 0) return "";
        for (const auto& [name, own] : kinds_) {
            if (!own.always.empty() && blocks_->find(scene_) && std::any_of(own.always.begin(), own.always.end(), [&](const std::string& in) { return building_->isIn(scene_, ground(place), in); })) return name;
        }
        if (front_.empty()) return "";
        const WeatherKind& kind = kinds_.at(front_);
        if (fits(kind, place)) return front_;
        for (const auto& name : kind.otherwise) {
            if (fits(kinds_.at(name), place)) return name;
        }
        return "";
    }

    void change(const std::string& weather, double seconds) override {
        const auto found = kinds_.find(weather);
        if (found == kinds_.end()) throw BlocksError("There is no [weather " + weather + "]");
        if (guest() || scene_.empty()) return;
        front_ = weather;
        left_ = seconds > 0 ? seconds : found->second.lasts * between(0.6, 1.4);
        tell();
    }

    void strike(int x, int z) override {
        if (guest() || !blocks_->find(scene_)) return;
        BlockPlace best{x, top(x, z), z};
        const bool flat = blocks_->find(scene_)->flat();
        for (int i = 0; i < strikeLooks; ++i) {
            const int ax = x + static_cast<int>(between(-5, 6)), az = flat ? 0 : z + static_cast<int>(between(-5, 6));
            if (const int high = top(ax, az); high > best.y) best = {ax, high, az};
        }
        std::ostringstream line;
        line << "strike;" << best.x << ";" << best.y << ";" << best.z;
        if (network_->role() == NetworkRole::host) network_->send(channel, line.str());
        struck(best);
    }

    int top(int x, int z) const override {
        const BlockGrid& grid = *blocks_->find(scene_);
        const int ground = grid.landscape().top(x, z);
        int y = ground + roofsUpTo;
        while (y > ground - roofsUpTo && grid.at({x, y, z}) == air) --y;
        return y + 1;
    }
    bool outside(const BlockPlace& place) const override {
        const BlockGrid* grid = blocks_->find(scene_);
        if (!grid) return true;
        const int high = std::max(grid->landscape().top(place.x, place.z) + roofsUpTo, place.y);
        // What one stands in, such as grass, is no roof.
        for (int y = place.y + 1; y <= high; ++y) {
            if (grid->at({place.x, y, place.z}) != air) return false;
        }
        return true;
    }

    // ---- As a part of the game ----

    std::vector<std::string> sections() const override { return {"weather"}; }

    void load(const GameData& game) override {
        std::map<std::string, WeatherKind> kinds;
        std::set<std::string> effects;
        for (const auto& [scene, section] : game.others) {
            if (section.kind == "effect") effects.insert(section.name);
        }
        for (const auto& [scene, section] : game.others) {
            if (section.kind != "weather") continue;
            const auto wrong = [&section = section](const std::string& what) { throw ProjectError(section.file, section.line, what); };
            if (section.name.empty()) wrong("This needs a name, such as [weather rain]");
            Fields fields(section);
            const auto within = [&](const std::string& key, double usual, double low, double high) {
                const double number = fields.number(key, usual);
                if (!(number >= low && number <= high)) wrong("'" + key + "' should be from " + textOf(low) + " to " + textOf(high));
                return number;
            };
            WeatherKind made{.name = section.name, .title = fields.text("title", section.name), .scene = scene, .file = section.file, .line = section.line};
            made.turns = static_cast<int>(within("turns", made.turns, 0, 100));
            made.lasts = within("lasts", made.lasts, 1, 86400);
            made.where = namesIn(fields.text("where", ""));
            made.always = namesIn(fields.text("always in", ""));
            made.above = numberIn(fields.text("above", ""));
            made.below = numberIn(fields.text("below", ""));
            made.otherwise = namesIn(fields.text("otherwise", ""));
            made.effect = fields.text("effect", "");
            made.clouds.color = fields.color("clouds", {0.55f, 0.6f, 0.66f});
            made.clouds.cover = within("cloudy", 0, 0, 1);
            made.clouds.dark = within("dark", 0, 0, 1);
            made.wind = within("wind", 0, 0, 100);
            made.warmer = within("warmer", 0, -100, 100);
            made.grows = within("plants grow", 1, 0.0, 100);
            made.lightning = within("lightning every", 0, 0, 3600);
            made.strikeEffect = fields.text("strike", "");
            made.whenStruck = fields.text("when struck", "");
            made.hits = fields.text("strike hits", "");
            made.hitsPlayer = fields.text("strike hits player", "");
            made.covers = fields.text("covers", "");
            made.coverEvery = within("cover every", made.coverEvery, 0.05, 3600);
            made.coverStays = within("cover stays", made.coverStays, 1, 86400);
            made.starts = fields.text("when it starts", "");
            made.ends = fields.text("when it ends", "");
            fields.finish();
            for (const auto* effect : {&made.effect, &made.strikeEffect}) {
                if (!effect->empty() && !effects.contains(*effect)) wrong("There is no [effect " + *effect + "]");
            }
            if (made.grows < 1) wrong("'plants grow' should be 1 or more, such as 1.5 for half as fast again");
            if (!kinds.emplace(section.name, made).second) wrong("There is already a [weather " + section.name + "]");
        }
        for (const auto& [name, kind] : kinds) {
            for (const auto& other : kind.otherwise) {
                if (!kinds.contains(other)) throw ProjectError(kind.file, kind.line, "There is no [weather " + other + "]");
            }
            for (const auto& [scene, data] : game.scenes) {
                if (data.landscape && !kind.covers.empty() && (kind.scene.empty() || kind.scene == scene) && !data.landscape->kinds->find(kind.covers)) throw ProjectError(kind.file, kind.line, "There is no block named '" + kind.covers + "'");
            }
        }
        kinds_ = std::move(kinds);
        bag_.clear();
        if (!kinds_.contains(front_)) front_.clear();
        if (!kinds_.contains(here_)) here_.clear();
    }
    void check(const GameData&) override {
        for (const auto& [name, kind] : kinds_) {
            for (const auto* line : {&kind.whenStruck, &kind.hits, &kind.hitsPlayer, &kind.starts, &kind.ends}) {
                try {
                    if (!line->empty()) commands_->check(*line);
                } catch (const std::exception& error) {
                    throw ProjectError(kind.file, kind.line, error.what());
                }
            }
        }
    }

    void enter(Project& project, const RunningScene& scene) override {
        project_ = &project;
        scene_ = scene.name;
        front_.clear();
        here_.clear();
        strength_ = 0;
        left_ = 0;
        covers_.clear();
        bolts_.clear();
    }
    void leave() override {
        scene_.clear();
        covers_.clear();
        bolts_.clear();
        flash_ = 0;
        building_->setWarmer(0);
    }

    void tick(double seconds) override {
        if (!project_ || scene_.empty() || kinds_.empty()) return;
        Scene& scene = *world_->findScene(scene_);
        const ObjectId player = project_->player();
        if (!scene.has(player)) return;
        if (project_->paused()) return;
        if (!guest()) {
            if ((left_ -= seconds) <= 0) next();
            if (network_->role() == NetworkRole::host && (sinceTold_ += seconds) >= tellsEvery) tell();
        }
        const Vec3 feet = scene.placement(player).position;
        const BlockPlace at_ = blockAt(feet);
        turned_ += seconds * windTurns;

        const std::string fitting = at(at_);
        if (fitting != here_) {
            strength_ = std::max(strength_ - seconds / comes, 0.0);
            if (strength_ == 0 || here_.empty()) {
                const std::string ends = here_.empty() ? "" : kinds_.at(here_).ends, starts = fitting.empty() ? "" : kinds_.at(fitting).starts;
                here_ = fitting;
                strength_ = 0;
                for (const auto& line : {ends, starts}) {
                    if (!line.empty()) (void)commands_->run(line, {scene_, player, 0});
                }
                if (scene_.empty() || kinds_.empty()) return;
            }
        } else if (!here_.empty()) strength_ = std::min(strength_ + seconds / comes, 1.0);

        static const WeatherKind none;
        const WeatherKind& now = here_.empty() ? none : kinds_.at(here_);
        flash_ = std::max(flash_ - seconds / flashStays, 0.0);
        Clouds clouds = now.clouds;
        clouds.cover *= strength_;
        clouds.dark *= strength_;
        clouds.flash = flash_;
        day_->setClouds(clouds);
        building_->setWarmer(now.warmer * strength_);
        effects_->setWind(wind());
        if (!now.effect.empty()) effects_->around(now.effect, feet, seconds * strength_);
        for (auto& bolt : bolts_) {
            if ((bolt.second -= seconds) <= 0 && scene.has(bolt.first)) scene.remove(bolt.first);
        }
        std::erase_if(bolts_, [](const auto& bolt) { return bolt.second <= 0; });
        if (!guest() && blocks_->find(scene_)) work(seconds);
    }

    void save(SaveData& to) const override {
        if (kinds_.empty() || front_.empty()) return;
        auto& group = to["weather"];
        group["front"] = front_;
        group["left"] = textOf(left_);
        for (const auto& [at_, cover] : covers_) group["at " + std::to_string(at_.x) + " " + std::to_string(at_.y) + " " + std::to_string(at_.z)] = cover.block + "|" + textOf(cover.left);
    }
    void restore(const SaveData& from) override {
        const auto group = from.find("weather");
        front_.clear();
        covers_.clear();
        left_ = 0;
        if (group == from.end()) return;
        for (const auto& [key, text] : group->second) {
            if (key == "front" && kinds_.contains(text)) front_ = text;
            if (key == "left") left_ = numberIn(text).value_or(0);
            const auto line = text.find('|');
            BlockPlace at_;
            std::istringstream numbers(key.starts_with("at ") ? key.substr(3) : "");
            if (line != std::string::npos && numbers >> at_.x >> at_.y >> at_.z) covers_[at_] = {text.substr(0, line), numberIn(text.substr(line + 1)).value_or(0)};
        }
        // It was like that already, so it does not start again.
        if (!front_.empty() && project_) {
            const Scene* scene = world_->findScene(scene_);
            if (scene && scene->has(project_->player())) here_ = at(blockAt(scene->placement(project_->player()).position));
            strength_ = here_.empty() ? 0 : 1;
        }
    }

private:
    [[nodiscard]] bool guest() const { return network_->role() == NetworkRole::guest; }
    double between(double low, double high) { return std::uniform_real_distribution<double>(low, high)(random_); }
    [[nodiscard]] static double speedOf(const Vec3& way) { return std::sqrt(geometry::dot(way, way)); }
    // It turns slowly, and comes in gusts.
    [[nodiscard]] Vec3 wind() const {
        const double speed = here_.empty() ? 0 : kinds_.at(here_).wind * strength_ * (0.8 + 0.2 * std::sin(turned_ * 90));
        const double angle = turned_ * 2 * 3.14159265358979;
        const BlockGrid* grid = blocks_->find(scene_);
        return {std::cos(angle) * speed, 0, grid && grid->flat() ? 0 : std::sin(angle) * speed};
    }

    [[nodiscard]] bool fits(const WeatherKind& kind, const BlockPlace& place) const {
        if (!kind.scene.empty() && kind.scene != scene_) return false;
        if (!blocks_->find(scene_)) return true;
        if (!kind.where.empty() && std::none_of(kind.where.begin(), kind.where.end(), [&](const std::string& name) { return building_->isIn(scene_, ground(place), name); })) return false;
        if (!kind.above && !kind.below) return true;
        try {
            const double degrees = building_->temperature(scene_, ground(place));
            return !(kind.above && degrees <= *kind.above) && !(kind.below && degrees > *kind.below);
        } catch (const BlocksError&) {
            return true; // no climate in this scene
        }
    }
    // Under the ground it is the weather of what is above.
    [[nodiscard]] BlockPlace ground(BlockPlace place) const {
        place.y = std::max(place.y, blocks_->find(scene_)->landscape().top(place.x, place.z));
        return place;
    }

    void next() {
        if (bag_.empty()) {
            for (const auto& [name, kind] : kinds_) {
                if (kind.scene.empty() || kind.scene == scene_) bag_.insert(bag_.end(), static_cast<std::size_t>(kind.turns), name);
            }
            std::shuffle(bag_.begin(), bag_.end(), random_);
            // Not the same one twice in a row, when there is another one.
            const auto other = std::find_if(bag_.begin(), bag_.end(), [this](const std::string& name) { return name != front_; });
            if (!bag_.empty() && bag_.back() == front_ && other != bag_.end()) std::swap(*other, bag_.back());
        }
        if (bag_.empty()) {
            front_.clear();
            left_ = 60;
            return tell();
        }
        const std::string name = bag_.back();
        bag_.pop_back();
        change(name, 0);
    }

    // ---- For guests ----

    [[nodiscard]] std::string words() const { return "front;" + front_ + ";" + textOf(turned_); }
    void tell() {
        sinceTold_ = 0;
        if (network_->role() == NetworkRole::host) network_->send(channel, words());
    }
    void fromHost(const std::string& text) {
        std::vector<std::string> part;
        std::istringstream all(text);
        for (std::string one; std::getline(all, one, ';');) part.push_back(one);
        if (part.size() >= 3 && part[0] == "front") {
            front_ = kinds_.contains(part[1]) ? part[1] : "";
            if (const auto turned = numberIn(part[2]); turned && std::abs(*turned) < 1e9) turned_ = *turned;
        }
        if (part.size() == 4 && part[0] == "strike" && !scene_.empty()) {
            const auto x = numberIn(part[1]), y = numberIn(part[2]), z = numberIn(part[3]);
            if (x && y && z && std::abs(*x) < 1e8 && std::abs(*y) < 1e5 && std::abs(*z) < 1e8) struck({static_cast<int>(*x), static_cast<int>(*y), static_cast<int>(*z)});
        }
    }

    // ---- What it does to the world ----

    void work(double seconds) {
        std::vector<BlockPlace> players;
        const Scene& scene = *world_->findScene(scene_);
        for (const ObjectId id : project_->everyone()) {
            if (scene.has(id)) players.push_back(blockAt(scene.placement(id).position));
        }
        growsLeft_ -= seconds;
        const bool grow = growsLeft_ <= 0;
        if (grow) growsLeft_ = growsEvery;
        for (const auto& near_ : players) {
            const std::string name = at(near_);
            if (name.empty()) continue;
            const WeatherKind& kind = kinds_.at(name);
            if (grow && kind.grows > 1) (void)growing_->hurry(near_, growsReach, (kind.grows - 1) * growsEvery);
            if (!kind.covers.empty() && between(0, 1) < seconds / kind.coverEvery) lay(kind, near_);
            if (kind.lightning > 0 && between(0, 1) < seconds / kind.lightning) {
                const double angle = between(0, 2 * 3.14159265358979), away = between(strikeNear, strikeFar);
                strike(near_.x + static_cast<int>(std::cos(angle) * away), near_.z + static_cast<int>(std::sin(angle) * away));
                if (scene_.empty()) return; // it can end the scene
            }
        }
        std::vector<BlockPlace> gone;
        for (auto& [at_, cover] : covers_) {
            if ((cover.left -= seconds) <= 0) gone.push_back(at_);
        }
        for (const auto& at_ : gone) {
            const Cover cover = covers_.at(at_);
            covers_.erase(at_);
            const BlockGrid& grid = *blocks_->find(scene_);
            // Somebody may have dug it away, or built there.
            if (const auto id = grid.kinds().find(cover.block); id && grid.at(at_) == *id) blocks_->setBlock(scene_, at_, air);
        }
    }

    // Snow and the like only lies on the ground as the world made it, for a while.
    void lay(const WeatherKind& kind, const BlockPlace& near_) {
        const BlockGrid& grid = *blocks_->find(scene_);
        if (covers_.size() >= mostCovers) return;
        BlockPlace at_{near_.x + static_cast<int>(between(-coverReach, coverReach + 1)), 0, grid.flat() ? 0 : near_.z + static_cast<int>(between(-coverReach, coverReach + 1))};
        at_.y = top(at_.x, at_.z);
        const BlockId below = grid.at({at_.x, at_.y - 1, at_.z});
        constexpr int upwards = 3; // side
        if (below == air || !grid.kinds().kind(below).solid || !grid.kinds().covers(below, upwards, grid.turnAt({at_.x, at_.y - 1, at_.z})) || building_->isBuilt(scene_, at_, 0)) return;
        blocks_->setBlock(scene_, at_, *grid.kinds().find(kind.covers));
        covers_[at_] = {kind.covers, kind.coverStays * between(0.7, 1.3)};
    }

    void struck(const BlockPlace& place) {
        const std::string name = at(place);
        // The command can also be used in a weather without any.
        const auto usual = std::find_if(kinds_.begin(), kinds_.end(), [](const auto& one) { return one.second.lightning > 0; });
        const WeatherKind kind = !name.empty() && kinds_.at(name).lightning > 0 ? kinds_.at(name) : usual != kinds_.end() ? usual->second : WeatherKind{};
        const Vec3 at_{static_cast<double>(place.x), static_cast<double>(place.y), static_cast<double>(place.z)};
        flash_ = 1;
        bolt(at_);
        if (!kind.strikeEffect.empty()) effects_->burst(kind.strikeEffect, at_);
        messages_->publish(LightningStruck{scene_, place});
        const auto near_ = [&](ObjectId id) {
            const Scene* scene = world_->findScene(scene_);
            return scene && scene->has(id) && speedOf(geometry::minus(scene->placement(id).position, at_)) <= strikeHits;
        };
        const ObjectId player = project_->player();
        const std::string was = scene_;
        if (!guest()) {
            if (!kind.whenStruck.empty()) (void)commands_->run(kind.whenStruck, {scene_, player, 0, at_});
            std::vector<ObjectId> hit;
            for (const auto& object : project_->objects()) {
                if (object.data->npc && near_(object.id)) hit.push_back(object.id);
            }
            for (const ObjectId id : hit) {
                if (scene_ == was && !kind.hits.empty()) (void)commands_->run(kind.hits, {scene_, player, id});
            }
        }
        if (scene_ == was && near_(player) && !kind.hitsPlayer.empty()) (void)commands_->run(kind.hitsPlayer, {scene_, player, 0});
    }

    // A crooked line of boxes from the clouds to the ground.
    void bolt(const Vec3& at_) {
        Scene& scene = *world_->findScene(scene_);
        Look look{.color = {0.88f, 0.93f, 1.0f}, .size = {1, 1, 1}, .parts = {}, .glow = true};
        Vec3 from = at_;
        const bool flat = blocks_->find(scene_) && blocks_->find(scene_)->flat();
        for (int i = 0; i < boltParts; ++i) {
            const double step = boltHigh / boltParts;
            const Vec3 to{from.x + between(-2.6, 2.6), from.y + step, flat ? 0 : from.z + between(-2.6, 2.6)}, middle = geometry::times(geometry::plus(from, to), 0.5);
            // Each piece goes straight up, and a flat one joins it with the next.
            const auto add = [&](const Vec3& where, const Vec3& size) {
                const ObjectId id = scene.add({where, {}});
                look.size = size;
                rendering_->setLook(scene_, id, look);
                bolts_.push_back({id, boltStays});
            };
            const double wide = boltWide * (1 + 0.08 * i);
            add({from.x, middle.y, from.z}, {wide, step, wide});
            add({middle.x, to.y, from.z}, {std::abs(to.x - from.x) + wide, wide, wide});
            add({to.x, to.y, middle.z}, {wide, wide, std::abs(to.z - from.z) + wide});
            from = to;
        }
    }

    World* world_ = nullptr;
    Rendering* rendering_ = nullptr;
    Blocks* blocks_ = nullptr;
    WorldBuilding* building_ = nullptr;
    Day* day_ = nullptr;
    Effects* effects_ = nullptr;
    Growing* growing_ = nullptr;
    Network* network_ = nullptr;
    Commands* commands_ = nullptr;
    MessageBus* messages_ = nullptr;
    GameParts* parts_ = nullptr;
    Project* project_ = nullptr;
    Subscription heard_, arrived_;
    std::string scene_;
    std::map<std::string, WeatherKind> kinds_;
    std::vector<std::string> bag_;             // still to come before all take their turns again
    std::string front_, here_;                 // see Weather
    double left_ = 0, strength_ = 0, turned_ = 0;
    double sinceTold_ = 0, growsLeft_ = 0, flash_ = 0;
    std::map<BlockPlace, Cover> covers_;
    std::vector<std::pair<ObjectId, double>> bolts_; // and the seconds that they are still there
    std::mt19937 random_{std::random_device{}()};
};

} // namespace

std::unique_ptr<Module> makeWeather() { return std::make_unique<WeatherModule>(); }

} // namespace accursed
