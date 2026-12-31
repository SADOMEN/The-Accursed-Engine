// Made by AI
#include "accursed/fishing/fishing.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <random>
#include <sstream>
#include <utility>
#include <vector>

#include "accursed/blocks/blocks.hpp"
#include "accursed/commands/commands.hpp"
#include "accursed/gameplay/gameplay.hpp"
#include "accursed/input/input.hpp"
#include "accursed/interface/interface.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/project/game_part.hpp"
#include "accursed/project/project.hpp"
#include "accursed/project/text_file.hpp"
#include "accursed/rendering/rendering.hpp"
#include "accursed/world/geometry.hpp"
#include "accursed/world/world_module.hpp"

namespace accursed {

namespace {

using geometry::minus;
using geometry::plus;
using geometry::times;

// ---- Numbers worth changing ----
constexpr double floatSize = 0.16, lineWide = 0.025; // meters
constexpr double fromHand = 1.5;                     // how high above the feet of the player the line begins, in meters
constexpr double tears = 1.5;                        // times the reach, until the line comes back by itself
constexpr double dips = 0.14;                        // meters that a bite pulls the float down
constexpr int around = 2;                            // blocks to each side that are counted as one piece of water
constexpr int highest = 64;                          // blocks up to the surface

struct RodKind { // [rod]
    std::string item;
    int level = 1;
    double faster = 0; // percent
    double lasts = 0;  // catches, or 0 for ever
};
struct CatchKind { // [catch]
    std::string name, item, when, whenCaught, file;
    int amount = 1, level = 0, line = 0;
    double share = 1;
    bool rare = false;
    std::vector<std::string> fluids;
};
struct FishingKind { // [fishing]
    bool there = false;
    double reach = 12, shortest = 5, longest = 15, bite = 1.2, baitHelps = 100;
    int smallest = 6;
    std::string luck, faster, steady;
    std::string whenThrown, whenBites, whenCaught, whenMissed, whenBroken;
    std::vector<std::string> bait;
};

std::vector<std::string> namesIn(const std::string& text) {
    std::vector<std::string> all;
    std::istringstream pieces(text);
    for (std::string piece; std::getline(pieces, piece, ',');) {
        if (const std::string name = trimmed(piece); !name.empty()) all.push_back(name);
    }
    return all;
}

class FishingModule final : public Module, public Fishing, public GamePart {
public:
    ModuleInfo info() const override {
        return {"AI_accursed-fishing", {0, 1}, {{"fishing", {1, 1}}},
                {{"world", {1, 0}}, {"blocks", {1, 1}}, {"input", {1, 0}}, {"rendering", {1, 0}}, {"commands", {1, 0}}, {"interface", {1, 0}}, {"gameplay", {1, 4}}, {"game parts", {1, 0}}}};
    }

    void start(Kernel& kernel) override {
        world_ = &kernel.get<World>();
        blocks_ = &kernel.get<Blocks>();
        input_ = &kernel.get<Input>();
        rendering_ = &kernel.get<Rendering>();
        commands_ = &kernel.get<Commands>();
        interface_ = &kernel.get<Interface>();
        gameplay_ = &kernel.get<Gameplay>();
        parts_ = &kernel.get<GameParts>();
        parts_->add(*this);
        commands_->add({"fish", "fish: throws a line to where the player points, or pulls it in", [this](const std::string&, const Doer& who) {
            if (project_ && who.player == project_->player()) use();
        }, [](const std::string& rest) {
            if (!rest.empty()) throw CommandError("'" + rest + "' does not belong here");
        }});
        commands_->addReader([this](const std::string& name, const Doer&) -> std::optional<std::string> {
            if (!kind_.there) return std::nullopt;
            if (name == "fishing") return line_ == Line::none ? "no" : line_ == Line::bite ? "bite" : "waiting";
            if (name == "fishing rod") return rod_;
            return std::nullopt;
        });
        kernel.provide<Fishing>(*this);
    }
    void stop() noexcept override {
        parts_->remove(*this);
        project_ = nullptr;
        forget();
        kind_ = {};
        rods_.clear();
        catches_.clear();
        used_.clear();
    }

    // ---- The contract ----

    Line line() const override { return line_; }
    std::string rod() const override { return rod_; }
    int left(const std::string& item) const override {
        const auto kind = rods_.find(item);
        if (kind == rods_.end() || kind->second.lasts <= 0) return 0;
        const auto used = used_.find(item);
        return std::max(static_cast<int>(std::ceil(kind->second.lasts - (used == used_.end() ? 0 : used->second))), 1);
    }
    void use() override {
        if (!kind_.there || !project_ || !here()) return;
        if (line_ == Line::none) cast();
        else if (line_ == Line::bite) pull();
        else reelIn();
    }

    std::optional<std::pair<std::string, int>> bites(const BlockPlace& water, int level) override {
        const std::string fluid = kind_.there && project_ && !scene_.empty() ? fluidAt(water) : "";
        if (fluid.empty()) return std::nullopt;
        const CatchKind* got = any(fluid, level, 1, {scene_, project_->player(), 0, Vec3{static_cast<double>(water.x), water.y + 0.5, static_cast<double>(water.z)}});
        return got ? std::optional(std::pair{got->item, got->amount}) : std::nullopt;
    }
    void showLine(ObjectId from, const std::optional<Vec3>& place) override {
        if (place) others_[from].place = *place;
        else if (const auto found = others_.find(from); found != others_.end()) {
            wipe(found->second);
            others_.erase(found);
        }
    }

    // ---- As a part of the game ----

    std::vector<std::string> sections() const override { return {"fishing", "rod", "catch"}; }

    void load(const GameData& game) override {
        FishingKind kind;
        std::map<std::string, RodKind> rods;
        std::vector<CatchKind> catches;
        for (const auto& [scene, section] : game.others) {
            if (section.kind != "fishing" && section.kind != "rod" && section.kind != "catch") continue;
            const auto wrong = [&section = section](const std::string& what) { throw ProjectError(section.file, section.line, what); };
            Fields fields(section);
            const auto number = [&](const std::string& key, double usual, double least, double most) {
                const double value = fields.number(key, usual);
                if (!(value >= least && value <= most)) wrong("'" + key + "' should be from " + textOf(least) + " to " + textOf(most));
                return value;
            };
            const auto item = [&](const std::string& name) {
                if (!gameplay_->items().contains(name)) wrong("There is no [item " + name + "]");
                return name;
            };
            if (section.kind == "fishing") {
                if (std::exchange(kind.there, true)) wrong("There can only be one [fishing]");
                kind.reach = number("reach", kind.reach, 1, 60);
                kind.shortest = number("shortest wait", kind.shortest, 0, 3600);
                kind.longest = number("longest wait", std::max(kind.longest, kind.shortest), 0, 3600);
                if (kind.longest < kind.shortest) wrong("'longest wait' should not be less than 'shortest wait'");
                kind.bite = number("bite", kind.bite, 0.1, 60);
                kind.smallest = static_cast<int>(number("smallest water", kind.smallest, 1, (2 * around + 1) * (2 * around + 1)));
                for (const auto& [key, to] : {std::pair{"luck", &kind.luck}, {"faster", &kind.faster}, {"longer bites", &kind.steady}}) {
                    *to = fields.text(key, "");
                    if (!to->empty() && !gameplay_->values().contains(*to)) wrong("There is no [value " + *to + "]");
                }
                for (const auto& name : namesIn(fields.text("bait", ""))) kind.bait.push_back(item(name));
                kind.baitHelps = number("bait helps", kind.baitHelps, 0, 10000);
                kind.whenThrown = fields.text("when thrown", "");
                kind.whenBites = fields.text("when bites", "");
                kind.whenCaught = fields.text("when caught", "");
                kind.whenMissed = fields.text("when missed", "");
                kind.whenBroken = fields.text("when broken", "");
            } else if (section.kind == "rod") {
                RodKind made{.item = item(section.name)};
                made.level = static_cast<int>(number("level", made.level, 0, 1000));
                made.faster = number("faster", made.faster, -90, 10000);
                made.lasts = number("lasts", made.lasts, 0, 1e9);
                if (!rods.emplace(section.name, made).second) wrong("There are two of these named '" + section.name + "'");
            } else {
                CatchKind made{.name = section.name, .file = section.file, .line = section.line};
                made.item = item(fields.text("item", section.name));
                made.amount = static_cast<int>(number("amount", made.amount, 1, 1000));
                made.share = number("share", made.share, 0, 1e6);
                made.level = static_cast<int>(number("rod level", made.level, 0, 1000));
                made.rare = fields.yes("rare", false);
                made.fluids = namesIn(fields.text("fluids", ""));
                made.when = fields.text("when", "");
                made.whenCaught = fields.text("when caught", "");
                catches.push_back(std::move(made));
            }
            fields.finish();
        }
        if (!kind.there && (!rods.empty() || !catches.empty())) throw ProjectError("game.txt", 1, "A game with a [rod] or a [catch] also needs [fishing]");
        kind_ = std::move(kind);
        rods_ = std::move(rods);
        catches_ = std::move(catches);
    }
    void check(const GameData& game) override {
        for (const auto& line : {kind_.whenThrown, kind_.whenBites, kind_.whenCaught, kind_.whenMissed, kind_.whenBroken}) {
            if (!line.empty()) commands_->check(line);
        }
        for (const auto& one : catches_) {
            try {
                if (!one.when.empty()) commands_->check("if " + one.when + ": pause");
                if (!one.whenCaught.empty()) commands_->check(one.whenCaught);
            } catch (const std::exception& error) {
                throw ProjectError(one.file, one.line, error.what());
            }
            for (const auto& fluid : one.fluids) {
                if (std::none_of(game.others.begin(), game.others.end(), [&](const auto& other) { return other.section.kind == "fluid" && other.section.name == fluid; })) throw ProjectError(one.file, one.line, "There is no [fluid " + fluid + "]");
            }
        }
    }

    void enter(Project& project, const RunningScene&) override {
        project_ = &project;
        scene_ = project.currentScene();
        others_.clear();
        forget();
    }
    void leave() override {
        others_.clear();
        forget();
        scene_.clear();
    }
    void save(SaveData& to) const override {
        for (const auto& [item, used] : used_) to["rods"][item] = textOf(used);
    }
    void restore(const SaveData& from) override {
        reelIn();
        used_.clear();
        const auto all = from.find("rods");
        if (all == from.end()) return;
        for (const auto& [item, used] : all->second) {
            if (rods_.contains(item)) used_[item] = numberIn(used).value_or(0);
        }
    }

    void tick(double seconds) override {
        if (!project_ || project_->paused()) return;
        showOthers(seconds);
        if (line_ == Line::none) return;
        const Scene* now = here();
        if (!now || geometry::dot(way(*now), way(*now)) > kind_.reach * kind_.reach * tears * tears || fluidAt(water_) != fluid_ || gameplay_->carriedOf(rod_).empty()) {
            reelIn();
            return;
        }
        clock_ += seconds;
        until_ -= seconds;
        if (until_ <= 0) {
            if (line_ == Line::waiting) {
                line_ = Line::bite;
                until_ = kind_.bite * (1 + std::max(valueOf(kind_.steady), 0.0) / 100);
                // Whatever bites eats the bait.
                if (!bait_.empty() && gameplay_->count(bait_) > 0) gameplay_->give(bait_, -1);
                bait_.clear();
                run(kind_.whenBites);
            } else {
                line_ = Line::waiting;
                wait();
                run(kind_.whenMissed);
            }
            if (line_ == Line::none || !here()) return; // the commands can end it
        }
        show();
    }

private:
    [[nodiscard]] Scene* here() const {
        Scene* now = project_ && !scene_.empty() ? world_->findScene(scene_) : nullptr;
        return now && now->has(project_->player()) ? now : nullptr;
    }
    [[nodiscard]] Vec3 way(const Scene& now) const { return minus(float_, now.placement(project_->player()).position); }
    [[nodiscard]] double valueOf(const std::string& name) const { return name.empty() ? 0 : gameplay_->value(name); }
    [[nodiscard]] std::string fluidAt(const BlockPlace& at) const {
        const BlockGrid* grid = blocks_->find(scene_);
        const BlockId id = grid ? grid->at(at) : air;
        return id == air ? "" : grid->kinds().kind(id).fluid;
    }
    [[nodiscard]] Doer doer() const { return {scene_, project_->player(), 0, float_}; }
    void run(const std::string& line) {
        if (line.empty()) return;
        const std::string copy = line; // because commands can change everything
        (void)commands_->run(copy, doer());
    }
    void say(const std::string& text) const { interface_->say(interface_->translate(text)); }

    [[nodiscard]] const RodKind* best() const {
        const RodKind* found = nullptr;
        for (const auto& [item, kind] : rods_) {
            if (!gameplay_->carriedOf(item).empty() && (!found || std::pair{kind.level, kind.faster} > std::pair{found->level, found->faster})) found = &kind;
        }
        return found;
    }

    void cast() {
        const BlockGrid* grid = blocks_->find(scene_);
        const auto pointer = input_->pointer();
        if (!grid || !pointer) return;
        const RodKind* kind = best();
        if (!kind) {
            say("You need a fishing rod");
            return;
        }
        const Sight sight = rendering_->sightAt(pointer->x, pointer->y);
        const auto hit = firstBlock(*grid, sight.from, sight.direction, 100, true);
        if (!hit || fluidAt(hit->block).empty()) {
            say("Point at water to fish");
            return;
        }
        BlockPlace at = hit->block;
        const std::string fluid = fluidAt(at);
        for (int i = 0; i < highest && fluidAt({at.x, at.y + 1, at.z}) == fluid; ++i) ++at.y;
        const int amount = grid->kinds().kind(grid->at(at)).amount;
        const Vec3 place{static_cast<double>(at.x), at.y + static_cast<double>(amount) / mostFluid, static_cast<double>(at.z)};
        const Vec3 far_ = minus(place, here()->placement(project_->player()).position);
        if (geometry::dot(far_, far_) > kind_.reach * kind_.reach) {
            say("That is too far away");
            return;
        }
        int wide = 0;
        for (int x = -around; x <= around; ++x) {
            for (int z = -around; z <= around; ++z) wide += fluidAt({at.x + x, at.y, at.z + z}) == fluid;
        }
        if (wide < kind_.smallest) {
            say("There is too little water here");
            return;
        }
        if (std::none_of(catches_.begin(), catches_.end(), [&](const CatchKind& one) { return lives(one, fluid); })) {
            say("Nothing lives in there");
            return;
        }
        rod_ = kind->item;
        fluid_ = fluid;
        water_ = at;
        float_ = place;
        line_ = Line::waiting;
        clock_ = 0;
        wait();
        run(kind_.whenThrown);
        if (line_ != Line::none && here()) show();
    }
    void wait() {
        bait_.clear();
        for (const auto& item : kind_.bait) {
            if (bait_.empty() && gameplay_->count(item) > 0) bait_ = item;
        }
        const auto rod = rods_.find(rod_);
        const double faster = 1 + std::max((rod == rods_.end() ? 0 : rod->second.faster) + valueOf(kind_.faster) + (bait_.empty() ? 0 : kind_.baitHelps), -90.0) / 100;
        until_ = std::uniform_real_distribution<double>(kind_.shortest, std::max(kind_.longest, kind_.shortest + 1e-6))(random_) / faster;
    }

    [[nodiscard]] static bool lives(const CatchKind& one, const std::string& fluid) {
        return one.fluids.empty() || std::find(one.fluids.begin(), one.fluids.end(), fluid) != one.fluids.end();
    }
    [[nodiscard]] const CatchKind* any(const std::string& fluid, int level, double luck, const Doer& who) {
        std::vector<double> shares;
        double all = 0;
        for (const auto& one : catches_) {
            const bool can = lives(one, fluid) && one.level <= level && (one.when.empty() || commands_->isSo(one.when, who));
            shares.push_back(can ? one.share * (one.rare ? luck : 1) : 0);
            all += shares.back();
        }
        return all <= 0 ? nullptr : &catches_[static_cast<std::size_t>(std::discrete_distribution<int>(shares.begin(), shares.end())(random_))];
    }
    void pull() {
        const auto rod = rods_.find(rod_);
        const CatchKind* bitten = any(fluid_, rod == rods_.end() ? 0 : rod->second.level, 1 + std::max(valueOf(kind_.luck), 0.0) / 100, doer());
        if (!bitten) {
            say("It got away");
            reelIn();
            return;
        }
        const CatchKind got = *bitten; // a copy, because commands can change everything
        gameplay_->give(got.item, got.amount);
        const auto& items = gameplay_->items();
        const auto found = items.find(got.item);
        const std::string title = found == items.end() || found->second.title.empty() ? got.item : found->second.title;
        interface_->say(interface_->translate("You caught") + ": " + interface_->translate(title) + (got.amount > 1 ? " (" + std::to_string(got.amount) + ")" : ""));
        const std::string item = rod_;
        const bool broke = rod != rods_.end() && rod->second.lasts > 0 && ++used_[item] >= rod->second.lasts;
        run(kind_.whenCaught);
        run(got.whenCaught);
        reelIn();
        if (!broke) return;
        used_.erase(item);
        const auto old = gameplay_->items().find(item);
        interface_->say(interface_->translate(old == gameplay_->items().end() || old->second.title.empty() ? item : old->second.title) + " " + interface_->translate("broke"));
        if (const auto all = gameplay_->carriedOf(item); !all.empty()) gameplay_->give(all.back(), -1);
        run(kind_.whenBroken);
    }

    // ---- What it looks like: a red and white float, and a thin line to the player ----

    struct Drawn {
        ObjectId floats = 0, string = 0;
        double length = 0;
        Vec3 place; // of the float
    };
    void show() {
        const double down = line_ == Line::bite ? dips * (0.6 + 0.4 * std::sin(clock_ * 25)) : 0.02 * std::sin(clock_ * 2);
        draw(*here(), project_->player(), own_, {float_.x, float_.y - down, float_.z});
    }
    void showOthers(double seconds) {
        Scene* now = others_.empty() || scene_.empty() ? nullptr : world_->findScene(scene_);
        if (!now) return;
        othersClock_ += seconds;
        for (auto one = others_.begin(); one != others_.end();) {
            if (now->has(one->first)) {
                draw(*now, one->first, one->second, plus(one->second.place, {0, -0.02 * std::sin(othersClock_ * 2), 0}));
                ++one;
            } else {
                wipe(one->second);
                one = others_.erase(one);
            }
        }
    }
    void draw(Scene& now, ObjectId holder, Drawn& line, const Vec3& place) {
        if (line.floats == 0 || !now.has(line.floats)) {
            line.floats = now.add({place, {}});
            const double half = floatSize / 2;
            rendering_->setLook(scene_, line.floats, Look{.size = {}, .parts = {{.position = {0, half / 2, 0}, .size = {floatSize, half, floatSize}, .color = {0.85f, 0.12f, 0.10f}},
                                                                             {.position = {0, -half / 2, 0}, .size = {floatSize, half, floatSize}, .color = {0.95f, 0.95f, 0.92f}}}});
        }
        now.place(line.floats, {place, {}});
        // From a little beside whoever holds it, towards the water.
        const Vec3 feet = now.placement(holder).position;
        Vec3 from = plus(feet, {0, fromHand - 1, 0});
        Vec3 flat = minus(place, feet);
        flat.y = 0;
        if (geometry::dot(flat, flat) > 0.01) from = plus(from, times(geometry::unit(flat), 0.5));
        const Vec3 along = minus(place, from);
        const double length = std::sqrt(geometry::dot(along, along));
        if (length < 0.05) return;
        const Vec3 z = times(along, 1 / length), x = geometry::unit(geometry::cross(std::abs(z.y) > 0.99 ? Vec3{1, 0, 0} : Vec3{0, 1, 0}, z));
        const Placement middle{times(plus(from, place), 0.5), geometry::turnOf({x, geometry::cross(z, x), z})};
        if (line.string == 0 || !now.has(line.string)) {
            line.string = now.add(middle);
            line.length = 0;
        }
        now.place(line.string, middle);
        if (std::abs(length - line.length) > 0.01) rendering_->setLook(scene_, line.string, {.color = {0.9f, 0.9f, 0.9f}, .size = {lineWide, lineWide, line.length = length}});
    }
    void wipe(const Drawn& line) {
        Scene* now = scene_.empty() ? nullptr : world_->findScene(scene_);
        for (const ObjectId object : {line.floats, line.string}) {
            if (now && object != 0 && now->has(object)) now->remove(object);
        }
    }
    void reelIn() {
        wipe(own_);
        forget();
    }
    void forget() {
        line_ = Line::none;
        rod_.clear();
        bait_.clear();
        fluid_.clear();
        own_ = {};
    }

    FishingKind kind_;
    std::map<std::string, RodKind> rods_;
    std::vector<CatchKind> catches_;
    std::map<std::string, double> used_; // catches with the rod in use of each kind
    Line line_ = Line::none;
    std::string scene_, rod_, bait_, fluid_;
    BlockPlace water_;
    Vec3 float_;
    double until_ = 0, clock_ = 0, othersClock_ = 0;
    Drawn own_;
    std::map<ObjectId, Drawn> others_; // the lines of NPCs
    std::mt19937 random_{std::random_device{}()};
    World* world_ = nullptr;
    Blocks* blocks_ = nullptr;
    Input* input_ = nullptr;
    Rendering* rendering_ = nullptr;
    Commands* commands_ = nullptr;
    Interface* interface_ = nullptr;
    Gameplay* gameplay_ = nullptr;
    GameParts* parts_ = nullptr;
    Project* project_ = nullptr;
};

} // namespace

std::unique_ptr<Module> makeFishing() { return std::make_unique<FishingModule>(); }

} // namespace accursed
