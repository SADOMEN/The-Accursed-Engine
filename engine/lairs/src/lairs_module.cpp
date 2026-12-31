// Made by AI
#include "accursed/lairs/lairs.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <optional>
#include <random>
#include <set>
#include <sstream>

#include "accursed/blocks/blocks.hpp"
#include "accursed/building/building.hpp"
#include "accursed/commands/commands.hpp"
#include "accursed/creatures/creatures.hpp"
#include "accursed/effects/effects.hpp"
#include "accursed/gameplay/gameplay.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/network/network.hpp"
#include "accursed/physics/physics.hpp"
#include "accursed/project/game_part.hpp"
#include "accursed/project/project.hpp"
#include "accursed/project/text_file.hpp"
#include "accursed/world/geometry.hpp"
#include "accursed/world/world_module.hpp"

namespace accursed {

namespace {

using geometry::minus;
using geometry::plus;
using geometry::times;

// ---- Numbers worth changing ----
constexpr double looksEvery = 1.5;     // seconds between two looks for lairs around the players
constexpr double thinksEvery = 0.1;    // seconds between two thoughts of those who are awake
constexpr double informsEvery = 1;     // seconds between two times that guests are told who is awake
constexpr double circles = 9;          // blocks around whoever it flies around
constexpr double circlesBy = 0.7;      // how fast it goes around, in radians each second
constexpr double divesFor = 2.2;       // seconds
constexpr double givesUpAfter = 9;     // seconds without anybody there, until it flies home
constexpr double cannotReach = 4;      // seconds on foot without getting to somebody, until it flies
constexpr double nearby = 1.5;         // blocks between the two of them, at which it stands still
constexpr double breathTakes = 1.2;    // seconds
constexpr int breathHits = 3;          // times meanwhile that it hurts
constexpr double breathWide = 1.7;     // blocks from its middle
constexpr double breathStep = 1.1;     // blocks from one puff to the next
constexpr double breathComes = 0.25;   // seconds until it reaches the end
constexpr double never = 1e12;         // seconds
constexpr double toldWithin = 60;      // blocks to players who hear of it
constexpr const char* channel = "lairs";

std::vector<std::string> parts(const std::string& text, char between) {
    std::vector<std::string> all;
    std::istringstream words(text);
    for (std::string one; std::getline(words, one, between);) {
        if (one = trimmed(one); !one.empty()) all.push_back(one);
    }
    return all;
}

struct LairKind { // [lair]
    std::string name, file, object;
    std::vector<std::string> in;
    int line = 0;
    Vec3 at{0, 1, 0};
    double wakes = 14, guards = 55, there = 80, returns = 3600;
    double flies = 9, flySpeed = 2, inAir = 14, onGround = 9;
    std::string breath, breathEffect, breathEnds;
    double breathEvery = 3, breathReach = 24, breathHurts = 0;
    std::string whenWakes, whenSlain;
    std::map<std::string, std::string> clips; // sleeps, stands, walks and flies
};

struct Mind { // what one of them has on its mind
    double left = 0, alone = 0, tries = 0, breathes = 2, angle = 0, way = 1;
    int breaths = 0;
    double full = 0; // its life when nothing is wrong
};

struct Breath {
    std::string kind, by;
    Vec3 from, to;
    double since = 0, puffed = 0;
    int hits = 0;
};

class LairsModule final : public Module, public Lairs, public GamePart {
public:
    ModuleInfo info() const override {
        return {"AI_accursed-lairs", {0, 1}, {{"lairs", {1, 0}}},
                {{"world", {1, 0}}, {"physics", {1, 0}}, {"blocks", {1, 1}}, {"world building", {2, 14}}, {"commands", {1, 0}}, {"effects", {1, 0}}, {"gameplay", {1, 0}}, {"creatures", {1, 2}}, {"network", {1, 3}}, {"game parts", {1, 2}}}};
    }

    void start(Kernel& kernel) override {
        world_ = &kernel.get<World>();
        physics_ = &kernel.get<Physics>();
        blocks_ = &kernel.get<Blocks>();
        building_ = &kernel.get<WorldBuilding>();
        commands_ = &kernel.get<Commands>();
        effects_ = &kernel.get<Effects>();
        gameplay_ = &kernel.get<Gameplay>();
        network_ = &kernel.get<Network>();
        messages_ = &kernel.messages();
        parts_ = &kernel.get<GameParts>();
        parts_->add(*this);
        heard_ = messages_->subscribe<ChannelHeard>([this](const ChannelHeard& message) {
            if (message.channel == channel && project_ && scene() && guest()) fromHost(message.text);
        });
        commands_->addReader([this](const std::string& name, const Doer& doer) -> std::optional<std::string> {
            if (kinds_.empty() || name != "lair awake") return std::nullopt;
            return awake(doer.object) ? "yes" : "no";
        });
        kernel.provide<Lairs>(*this);
    }
    void stop() noexcept override {
        heard_.reset();
        parts_->remove(*this);
        project_ = nullptr;
        forget();
    }

    const std::vector<Lair>& all() const override { return lairs_; }
    bool awake(ObjectId object) const override {
        if (!project_ || object == 0) return false;
        for (const auto& name : awake_) {
            if (const PlacedObject* one = project_->find(name); one && one->id == object) return true;
        }
        return false;
    }

    // ---- As a part of the game ----

    std::vector<std::string> sections() const override { return {"lair"}; }
    void load(const GameData& game) override {
        std::vector<LairKind> kinds;
        std::set<std::string> effects;
        for (const auto& [scene, section] : game.others) {
            if (section.kind == "effect") effects.insert(section.name);
        }
        for (const auto& [scene, section] : game.others) {
            if (section.kind != "lair") continue;
            const auto wrong = [&section = section](const std::string& what) { throw ProjectError(section.file, section.line, what); };
            if (section.name.empty() || section.name.find(';') != std::string::npos) wrong("This needs a name without a ;, such as [lair dragon]");
            if (std::any_of(kinds.begin(), kinds.end(), [&, &here = section](const LairKind& one) { return one.name == here.name; })) wrong("There are two of these named '" + section.name + "'");
            Fields fields(section);
            const auto number = [&](const std::string& key, double usual, double low, double high) {
                const double value = fields.number(key, usual);
                if (!(value >= low && value <= high)) wrong("'" + key + "' is out of range");
                return value;
            };
            LairKind made{.name = section.name, .file = section.file, .object = fields.text("object", section.name), .in = parts(fields.text("in", ""), ','), .line = section.line};
            made.at = fields.vector("sleeps at", made.at);
            made.wakes = number("wakes", made.wakes, 0, 200);
            made.guards = number("guards", made.guards, 4, 400);
            made.there = number("there", std::max(made.there, made.guards + 10), made.wakes + 1, 500);
            made.returns = number("returns after", made.returns, 0, 1e7);
            made.flies = number("flies", made.flies, 0, 60);
            made.flySpeed = number("fly speed", made.flySpeed, 0.1, 10);
            made.inAir = number("in the air", made.inAir, 0, 1000);
            made.onGround = number("on foot", made.onGround, 1, 1000);
            made.breath = fields.text("breath", "");
            made.breathEffect = fields.text("breath effect", "");
            made.breathEnds = fields.text("breath ends", "");
            made.breathEvery = number("breath every", made.breathEvery, breathTakes, 1000);
            made.breathReach = number("breath reach", made.breathReach, 2, 100);
            made.breathHurts = number("breath hurts", made.breathHurts, 0, 1e6);
            made.whenWakes = fields.text("when it wakes", "");
            made.whenSlain = fields.text("when slain", "");
            for (const char* does : {"sleeps", "stands", "walks", "flies"}) made.clips[does] = fields.text(std::string(does) + " like", "");
            fields.finish();
            if (made.in.empty()) wrong("Say where it lives, such as: in = dragon cave");
            for (const auto& one : made.in) {
                if (!building_->isStructure(one)) wrong("There is no structure named '" + one + "'");
            }
            if (!made.breathEffect.empty() && !effects.contains(made.breathEffect)) wrong("There is no [effect " + made.breathEffect + "]");
            const bool known = std::any_of(game.scenes.begin(), game.scenes.end(), [&](const auto& one) {
                return std::any_of(one.second.objects.begin(), one.second.objects.end(), [&](const ObjectData& object) { return object.name == made.object && object.npc && object.body; });
            });
            if (!known) wrong("There is no [object " + made.object + "] with 'controls = npc'");
            kinds.push_back(std::move(made));
        }
        kinds_ = std::move(kinds);
        forget();
    }
    void check(const GameData&) override {
        for (const auto& kind : kinds_) {
            for (const auto* line : {&kind.breath, &kind.breathEnds, &kind.whenWakes, &kind.whenSlain}) {
                try {
                    if (!line->empty()) commands_->check(*line);
                } catch (const std::exception& problem) {
                    throw ProjectError(kind.file, kind.line, problem.what());
                }
            }
        }
    }
    void enter(Project& project, const RunningScene& scene) override {
        project_ = &project;
        scene_ = scene.name;
        forget();
    }
    void leave() override {
        project_ = nullptr;
        scene_.clear();
        forget();
    }
    void save(SaveData& to) const override {
        for (const auto& one : lairs_) {
            std::ostringstream text;
            text << one.kind << ';' << (one.object.empty() ? "-" : one.object) << ';' << one.returns << ';' << one.home.x << ';' << one.home.y << ';' << one.home.z;
            to["lairs"][keyOf(one)] = text.str();
        }
    }
    void restore(const SaveData& from) override {
        forget();
        const auto found = from.find("lairs");
        if (found == from.end()) return;
        for (const auto& [key, text] : found->second) {
            const auto all = parts(text, ';');
            if (all.size() != 6 || !kindOf(all[0])) continue;
            Lair one{.kind = all[0], .object = all[1] == "-" ? "" : all[1], .home = {numberIn(all[3]).value_or(0), numberIn(all[4]).value_or(0), numberIn(all[5]).value_or(0)}, .returns = numberIn(all[2]).value_or(0)};
            one.is = one.object.empty() ? Lair::Is::empty : Lair::Is::asleep;
            lairs_.push_back(std::move(one));
            minds_.push_back({});
        }
    }

    void tick(double seconds) override {
        if (kinds_.empty() || !project_ || project_->paused() || !scene()) return;
        breathe(seconds);
        if (!project_ || !scene() || guest() || network_->role() == NetworkRole::joining) return;
        if ((untilLook_ -= seconds) <= 0) {
            look(looksEvery);
            untilLook_ = looksEvery;
        }
        if ((sinceThought_ += seconds) < thinksEvery) return;
        const double passed = std::min(sinceThought_, 0.5);
        sinceThought_ = 0;
        std::vector<std::function<void()>> after; // commands can change anything, so they come last
        const std::set<std::string> before = awake_;
        awake_.clear();
        for (std::size_t i = 0; i < lairs_.size(); ++i) {
            if (lairs_[i].is != Lair::Is::empty) think(lairs_[i], minds_[i], passed, after);
            if (lairs_[i].is > Lair::Is::asleep) awake_.insert(lairs_[i].object);
        }
        if (network_->role() == NetworkRole::host && ((untilInform_ -= passed) <= 0 || before != awake_)) {
            untilInform_ = informsEvery;
            std::string text = "awake";
            for (const auto& one : awake_) text += ";" + one;
            network_->send(channel, text);
        }
        for (const auto& one : after) {
            if (project_ && scene()) one();
        }
    }

private:
    [[nodiscard]] bool guest() const { return network_->role() == NetworkRole::guest; }
    [[nodiscard]] Scene* scene() const { return world_->findScene(scene_); }
    [[nodiscard]] static double long_(const Vec3& way) { return std::sqrt(geometry::dot(way, way)); }
    [[nodiscard]] double between(double from, double to) { return std::uniform_real_distribution<double>(from, to)(random_); }
    [[nodiscard]] const LairKind* kindOf(const std::string& name) const {
        const auto found = std::find_if(kinds_.begin(), kinds_.end(), [&](const LairKind& one) { return one.name == name; });
        return found == kinds_.end() ? nullptr : &*found;
    }
    [[nodiscard]] static std::string keyOf(const Lair& one) { return std::to_string(std::lround(one.home.x)) + " " + std::to_string(std::lround(one.home.y)) + " " + std::to_string(std::lround(one.home.z)); }
    void forget() {
        lairs_.clear();
        minds_.clear();
        awake_.clear();
        breaths_.clear();
        untilLook_ = 0;
    }
    [[nodiscard]] const PlacedObject* thereIs(const std::string& name) const {
        const PlacedObject* object = name.empty() ? nullptr : project_->find(name);
        return object && object->data && scene()->has(object->id) ? object : nullptr;
    }
    [[nodiscard]] std::vector<ObjectId> players() const {
        std::vector<ObjectId> all;
        for (const ObjectId one : project_->everyone()) {
            if (scene()->has(one)) all.push_back(one);
        }
        return all;
    }
    [[nodiscard]] Vec3 at(ObjectId object) const { return scene()->placement(object).position; }

    // Finds lairs around the players, puts somebody into them, and takes away those who sleep far from everybody.
    void look(double seconds) {
        const auto around = players();
        if (!blocks_->find(scene_)) return;
        for (const auto& kind : kinds_) {
            for (const ObjectId player : around) {
                for (const auto& one : building_->settlements(scene_, blockAt(at(player)), static_cast<int>(kind.there), kind.in)) {
                    const Vec3 home{one.middle.x + kind.at.x, one.low + kind.at.y, one.middle.z + kind.at.z};
                    if (std::any_of(lairs_.begin(), lairs_.end(), [&](const Lair& known) { return long_(minus(known.home, home)) < 1; })) continue;
                    lairs_.push_back({.kind = kind.name, .home = home});
                    minds_.push_back({});
                }
            }
        }
        for (std::size_t i = 0; i < lairs_.size(); ++i) {
            Lair& one = lairs_[i];
            const LairKind& kind = *kindOf(one.kind);
            double nearest = 1e9;
            for (const ObjectId player : around) nearest = std::min(nearest, long_(minus(at(player), one.home)));
            if (one.object.empty()) {
                const bool waited = one.returns <= 0;
                one.returns = std::max(one.returns - seconds, 0.0);
                if (!waited || nearest > kind.there) continue;
                Vec3 place = one.home;
                for (const auto& object : project_->game().scenes.at(scene_).objects) {
                    if (object.name == kind.object && object.body) place.y += object.body->size.y / 2 + 0.05;
                }
                const ObjectId made = project_->make(kind.object, &place);
                for (const auto& object : project_->objects()) {
                    if (object.id == made) one.object = object.name;
                }
                one.is = one.object.empty() ? Lair::Is::empty : Lair::Is::asleep;
                minds_[i] = {.angle = between(0, 6.28)};
            } else if (nearest > kind.there * 1.4 && one.is == Lair::Is::asleep) {
                if (const PlacedObject* object = thereIs(one.object)) (void)commands_->run("disappear", {scene_, project_->player(), object->id});
                one.object.clear();
                one.is = Lair::Is::empty;
                if (!project_ || !scene()) return;
            }
        }
    }

    [[nodiscard]] Vec3 mouthOf(const PlacedObject& one, const Vec3& to) const {
        const Vec3 here = at(one.id), size = physics_->body(scene_, one.id).size;
        const double along = std::max(std::hypot(to.x - here.x, to.z - here.z), 0.01), far_ = std::min(size.x / 2 + 0.6, along);
        return {here.x + (to.x - here.x) / along * far_, here.y + size.y * 0.3, here.z + (to.z - here.z) / along * far_};
    }
    [[nodiscard]] bool open(const Vec3& from, const Vec3& to, ObjectId skip) const {
        const Vec3 way = minus(to, from);
        const double distance = long_(way);
        if (distance < 0.01) return true;
        const auto hit = physics_->firstHit(scene_, from, way, distance, skip);
        return !hit || hit->object != 0;
    }
    // The room above a place, up to so many blocks.
    [[nodiscard]] double roomAbove(const Vec3& from, double most) const {
        const auto hit = physics_->firstHit(scene_, from, {0, 1, 0}, most);
        return hit && hit->object == 0 ? hit->distance : most;
    }

    void think(Lair& lair, Mind& mind, double seconds, std::vector<std::function<void()>>& after) {
        const LairKind& kind = *kindOf(lair.kind);
        const PlacedObject* self = thereIs(lair.object);
        if (!self) { // slain
            lair.object.clear();
            lair.is = Lair::Is::empty;
            lair.returns = kind.returns > 0 ? kind.returns : never;
            tellNear(lair.home, kind.guards + toldWithin, "slain;" + kind.name, after);
            return;
        }
        const Vec3 here = at(self->id), size = physics_->body(scene_, self->id).size;
        const double life = gameplay_->values().contains("life") ? gameplay_->value("life", self->name) : 1;
        ObjectId whom = 0;
        double nearest = 1e9;
        for (const ObjectId player : players()) {
            const Vec3 there = at(player);
            const double far_ = long_(minus(there, here));
            if (far_ < nearest && (lair.is == Lair::Is::asleep || long_(minus(there, lair.home)) <= kind.guards)) {
                nearest = far_;
                whom = player;
            }
        }
        const auto clip = [&](const char* does) { return kind.clips.at(does); };

        if (lair.is == Lair::Is::asleep) {
            const bool hurt = life < mind.full;
            mind.full = std::max(mind.full, life);
            project_->direct(self->id, Errand{.clip = clip("sleeps")});
            if (!hurt && (nearest > kind.wakes || !open(plus(here, {0, size.y / 2, 0}), at(whom), self->id))) return;
            lair.is = Lair::Is::walking;
            mind.left = kind.onGround;
            mind.alone = mind.tries = 0;
            mind.breathes = 1.5;
            tellNear(here, toldWithin, "woke;" + kind.name, after);
            return;
        }
        if (lair.is == Lair::Is::returning) {
            const Vec3 bed = plus(lair.home, {0, size.y / 2 + 0.05, 0});
            const bool over = std::hypot(bed.x - here.x, bed.z - here.z) < 1.5;
            if (whom != 0 && nearest < kind.wakes) lair.is = Lair::Is::flying, mind.left = kind.inAir;
            else if ((over && here.y - bed.y < 1.2) || (mind.tries += seconds) > 25) {
                Placement place = scene()->placement(self->id);
                place.position = bed;
                scene()->place(self->id, place);
                lair.is = Lair::Is::asleep;
                if (gameplay_->values().contains("life")) gameplay_->setValue("life", mind.full, self->name);
                project_->direct(self->id, Errand{.clip = clip("sleeps")});
                return;
            }
            const Vec3 goal = over ? bed : plus(bed, {0, std::min(roomAbove(plus(bed, {0, size.y / 2, 0}), kind.flies), kind.flies) * 0.6, 0});
            project_->direct(self->id, Errand{.goal = goal, .speed = kind.flySpeed * 0.7, .flies = true, .clip = clip("flies")});
            return;
        }
        if (whom == 0) {
            project_->direct(self->id, lair.is == Lair::Is::walking ? Errand{.clip = clip("stands")} : Errand{.flies = true, .clip = clip("flies")});
            if ((mind.alone += seconds) > givesUpAfter) lair.is = Lair::Is::returning, mind.tries = 0;
            return;
        }
        mind.alone = 0;
        const Vec3 there = at(whom);
        const bool seen = open(mouthOf(*self, there), there, self->id);
        mind.left -= seconds;

        // Its breath, whatever else it does.
        if ((mind.breathes -= seconds) <= 0 && !kind.breath.empty() && seen && nearest <= kind.breathReach) {
            mind.breathes = kind.breathEvery * between(0.8, 1.3);
            ++mind.breaths;
            const Vec3 from = mouthOf(*self, there), way = minus(there, from);
            const Vec3 to = plus(there, times(way, 2.5 / std::max(long_(way), 0.5))); // a bit further than whom it is for
            std::ostringstream text;
            text << "breath;" << kind.name << ';' << self->name << ';' << from.x << ';' << from.y << ';' << from.z << ';' << to.x << ';' << to.y << ';' << to.z;
            if (network_->role() == NetworkRole::host) network_->send(channel, text.str());
            breaths_.push_back({kind.name, self->name, from, to});
            if (lair.is == Lair::Is::flying && mind.breaths % 2 == 0) lair.is = Lair::Is::diving, mind.tries = 0;
        }

        if (lair.is == Lair::Is::walking) {
            const double gap = std::hypot(there.x - here.x, there.z - here.z) - size.x / 2;
            const bool close = gap < nearby;
            mind.tries = close || (seen && nearest < 6) ? 0 : mind.tries + seconds;
            project_->direct(self->id, Errand{.goal = close ? std::nullopt : std::optional(there), .determined = true, .clip = clip(close ? "stands" : "walks"), .looks = there});
            if (kind.flies > 0 && kind.inAir > 0 && (mind.left <= 0 || mind.tries > cannotReach) && roomAbove(plus(here, {0, size.y / 2, 0}), 4) >= 2.5) {
                lair.is = Lair::Is::flying;
                mind.left = kind.inAir;
                mind.tries = 0;
                mind.angle = std::atan2(here.z - there.z, here.x - there.x);
                mind.way = between(-1, 1) < 0 ? -1 : 1;
            }
            return;
        }
        if (lair.is == Lair::Is::diving) {
            if ((mind.tries += seconds) > divesFor || nearest < size.x / 2 + 0.8) {
                lair.is = mind.left <= 0 ? Lair::Is::walking : Lair::Is::flying;
                if (mind.left <= 0) mind.left = kind.onGround;
                mind.tries = 0;
            }
            project_->direct(self->id, Errand{.goal = there, .speed = kind.flySpeed * 1.4, .flies = true, .clip = clip("flies")});
            return;
        }
        // Around them, as high as there is room, and the other way around when something is there.
        const double high = std::max(std::min(kind.flies, roomAbove(plus(there, {0, 1, 0}), kind.flies + size.y) - size.y / 2 - 0.5), 1.0);
        if ((mind.tries += seconds) > 1.6) {
            if (long_(minus(here, last_[lair.object])) < 1) mind.way = -mind.way, mind.angle += mind.way * 0.8;
            last_[lair.object] = here;
            mind.tries = 0;
        }
        mind.angle += mind.way * circlesBy * seconds;
        double wide = circles;
        const auto goal = [&] { return plus(there, {std::cos(mind.angle) * wide, high, std::sin(mind.angle) * wide}); };
        while (wide > 2 && !open(plus(there, {0, high, 0}), goal(), self->id)) wide -= 1.5;
        project_->direct(self->id, Errand{.goal = goal(), .speed = kind.flySpeed, .flies = true, .clip = clip("flies"), .looks = mind.breathes > kind.breathEvery * 0.8 - breathTakes ? std::optional(there) : std::nullopt});
        if (mind.left <= 0) lair.is = Lair::Is::diving, mind.tries = 0; // it lands where they are
    }

    // ---- Its breath ----

    // Every computer shows it, and finds out for itself whether its own player stands in it.
    void breathe(double seconds) {
        struct Hit {
            std::string commands;
            ObjectId by;
            std::optional<Vec3> place;
        };
        std::vector<Hit> hits;
        for (auto& one : breaths_) {
            const LairKind* kind = kindOf(one.kind);
            const PlacedObject* by = thereIs(one.by);
            if (!kind || !by) {
                one.since = breathTakes;
                continue;
            }
            one.since += seconds;
            const Vec3 way = minus(one.to, one.from);
            const double far_ = long_(way), reaches = far_ * std::min(one.since / breathComes, 1.0);
            if (!kind->breathEffect.empty() && one.since >= one.puffed) {
                one.puffed += 0.12;
                for (double along = between(0, breathStep); along < reaches; along += breathStep) effects_->burst(kind->breathEffect, plus(one.from, times(way, along / far_)));
            }
            if (one.hits >= breathHits || one.since < breathComes + one.hits * (breathTakes - breathComes) / breathHits) continue;
            const bool last = ++one.hits == breathHits;
            const auto inside = [&](ObjectId who) {
                const Vec3 to = minus(at(who), one.from);
                const double along = std::clamp(geometry::dot(to, way) / std::max(far_ * far_, 0.01), 0.0, 1.0);
                return long_(minus(to, times(way, along))) < breathWide && open(one.from, at(who), by->id);
            };
            const ObjectId own = project_->player();
            if (scene()->has(own) && inside(own)) hits.push_back({kind->breath, by->id, std::nullopt});
            if (guest()) continue;
            if (last && !kind->breathEnds.empty()) hits.push_back({kind->breathEnds, by->id, one.to});
            if (kind->breathHurts <= 0 || !gameplay_->values().contains("life")) continue;
            std::vector<std::string> hurt;
            for (const auto& other : project_->objects()) {
                if (other.id != by->id && other.data && other.data->npc && scene()->has(other.id) && physics_->hasBody(scene_, other.id) && gameplay_->value("life", other.name) > 0 && inside(other.id)) hurt.push_back(other.name);
            }
            for (const auto& name : hurt) {
                const PlacedObject* other = thereIs(name);
                if (!other) continue;
                const double life = gameplay_->value("life", name) - kind->breathHurts / breathHits;
                if (life > 0) gameplay_->setValue("life", life, name);
                else (void)commands_->run("disappear", {scene_, own, other->id}); // nobody gets what it had
            }
        }
        std::erase_if(breaths_, [](const Breath& one) { return one.since >= breathTakes; });
        for (const auto& hit : hits) {
            if (project_ && scene()) (void)commands_->run(hit.commands, {scene_, project_->player(), scene()->has(hit.by) ? hit.by : 0, hit.place});
        }
    }

    // ---- With others ----

    void tellNear(const Vec3& place, double within, const std::string& text, std::vector<std::function<void()>>& after) {
        for (const ObjectId player : players()) {
            if (long_(minus(at(player), place)) > within) continue;
            if (player == project_->player()) after.push_back([this, text] { hear(text); });
            else {
                for (const auto& one : network_->players()) {
                    if (network_->figure(one.number) == player) network_->send(channel, text, one.number);
                }
            }
        }
    }
    void hear(const std::string& text) {
        const auto all = parts(text, ';');
        const LairKind* kind = all.size() == 2 ? kindOf(all[1]) : nullptr;
        if (!kind) return;
        const std::string line = all[0] == "woke" ? kind->whenWakes : all[0] == "slain" ? kind->whenSlain : "";
        if (!line.empty()) (void)commands_->run(line, {scene_, project_->player(), 0});
    }
    void fromHost(const std::string& text) {
        const auto all = parts(text, ';');
        if (all.empty()) return;
        if (all[0] == "awake") {
            awake_.clear();
            for (std::size_t i = 1; i < all.size(); ++i) awake_.insert(network_->nameHere(all[i]));
        } else if (all[0] == "breath" && all.size() == 9 && kindOf(all[1])) {
            std::array<double, 6> numbers{};
            for (std::size_t i = 0; i < 6; ++i) {
                const auto number = numberIn(all[i + 3]);
                if (!number || !(std::abs(*number) < 1e8)) return;
                numbers[i] = *number;
            }
            breaths_.push_back({all[1], network_->nameHere(all[2]), {numbers[0], numbers[1], numbers[2]}, {numbers[3], numbers[4], numbers[5]}});
        } else hear(text);
    }

    World* world_ = nullptr;
    Physics* physics_ = nullptr;
    Blocks* blocks_ = nullptr;
    WorldBuilding* building_ = nullptr;
    Commands* commands_ = nullptr;
    Effects* effects_ = nullptr;
    Gameplay* gameplay_ = nullptr;
    Network* network_ = nullptr;
    MessageBus* messages_ = nullptr;
    GameParts* parts_ = nullptr;
    Project* project_ = nullptr;
    Subscription heard_;
    std::string scene_;
    std::vector<LairKind> kinds_;
    std::vector<Lair> lairs_;
    std::vector<Mind> minds_; // one for each of those
    std::set<std::string> awake_; // names of objects, on each computer
    std::map<std::string, Vec3> last_; // where each one was a moment ago
    std::vector<Breath> breaths_;
    double untilLook_ = 0, sinceThought_ = 0, untilInform_ = 0;
    std::mt19937 random_{std::random_device{}()};
};

} // namespace

std::unique_ptr<Module> makeLairs() { return std::make_unique<LairsModule>(); }

} // namespace accursed
