// Made by AI
#include "accursed/senses/senses.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>
#include <optional>
#include <set>
#include <sstream>
#include <vector>

#include "accursed/blocks/blocks.hpp"
#include "accursed/commands/commands.hpp"
#include "accursed/day/day.hpp"
#include "accursed/gameplay/gameplay.hpp"
#include "accursed/input/input.hpp"
#include "accursed/interface/interface.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/network/network.hpp"
#include "accursed/physics/physics.hpp"
#include "accursed/project/project.hpp"
#include "accursed/project/text_file.hpp"
#include "accursed/rigging/rigging.hpp"
#include "accursed/weather/weather.hpp"
#include "accursed/world/geometry.hpp"
#include "accursed/world/world_module.hpp"

namespace accursed {

namespace {

// ---- Numbers worth changing ----
constexpr double looksEvery = 0.2;       // seconds between two looks of one NPC
constexpr double cowardReach = 6;        // meters, for animals that run away and do not say more
constexpr double alertReach = 1.5;       // times as far, for one that knows already
constexpr double touching = 1.2;         // meters at which nobody can miss anybody who does not sneak
constexpr double throughWalls = 0.6;     // of how far one hears
constexpr double eyes = 0.375;           // above the middle, as a part of the height
constexpr double indoors = 0.3;          // of the daylight, under a roof
constexpr double usualHeight = 1.8;      // meters
constexpr int lampReach = 4;             // blocks from a light to somebody who is well lit
constexpr double loudFor = 1.5;          // seconds that one hears a blow
constexpr double blowNoise = 1.6, digNoise = 1.4; // times the noise of walking
constexpr double tellsEvery = 0.25;      // seconds between two messages to another computer
constexpr std::size_t longestMessage = 800;
constexpr const char* channel = "senses";

std::vector<std::string> piecesOf(const std::string& text, char sign) {
    std::vector<std::string> all;
    std::istringstream pieces(text);
    for (std::string piece; std::getline(pieces, piece, sign);) all.push_back(trimmed(piece));
    return all;
}

struct Reach { // in meters
    double sight = 0, hearing = 0, smell = 0;
};
struct SensesKind { // [senses]
    Reach usual{1, 0.7, 0}; // times 'chases'
    double angle = 160;     // that one sees, in degrees
    double dark = 0.4;      // of how far one sees, without any light
    double sneakPace = 0.5, sneakSeen = 0.5, sneakNoise = 0.35;
    double notices = 0.5, forgets = 7; // seconds
    double rain = 0.5;      // of how far one smells
    std::string seen, noise, scent;   // sums, in percent
    std::string life;                 // the value that tells whether somebody was hurt
    std::string whenUnnoticed, whenNoticed;
    double every = 4;
    std::string file;
    int line = 0;
};
struct OwnSenses { // of an [object]
    std::optional<Reach> reach;
    std::optional<double> angle;
    bool dark = false; // sees in the dark
};

// How much there is to notice about a player.
struct Trace {
    bool sneaking = false;
    double seen = 1, noise = 1, scent = 1; // as a part of the usual
    double loud = 0;                       // the least noise it makes now
    bool operator==(const Trace&) const = default;
};
struct Seeker { // what one NPC knows about one player
    double level = 0, strength = 0, untilLook = 0;
    Vec3 place;
    bool hunts = false; // it would come
    double away = 0, reach = 0;
};
struct Walker {
    Vec3 at;
    double speed = 0;
    bool known = false;
};

class SensesModule final : public Module, public Senses, public GamePart, public Noticer {
public:
    ModuleInfo info() const override {
        return {"AI_accursed-senses", {0, 1}, {{"senses", {1, 1}}},
                {{"world", {1, 0}}, {"physics", {1, 0}}, {"blocks", {1, 0}}, {"rigging", {1, 0}}, {"commands", {1, 0}}, {"interface", {1, 0}}, {"input", {1, 0}}, {"gameplay", {1, 7}}, {"day", {1, 0}}, {"weather", {1, 0}}, {"network", {1, 3}}, {"game parts", {1, 2}}}};
    }

    void start(Kernel& kernel) override {
        world_ = &kernel.get<World>();
        physics_ = &kernel.get<Physics>();
        blocks_ = &kernel.get<Blocks>();
        rigging_ = &kernel.get<Rigging>();
        commands_ = &kernel.get<Commands>();
        interface_ = &kernel.get<Interface>();
        input_ = &kernel.get<Input>();
        gameplay_ = &kernel.get<Gameplay>();
        day_ = &kernel.get<Day>();
        weather_ = &kernel.get<Weather>();
        network_ = &kernel.get<Network>();
        parts_ = &kernel.get<GameParts>();
        parts_->add(*this);
        heard_ = kernel.messages().subscribe<ChannelHeard>([this](const ChannelHeard& message) {
            if (message.channel == channel) hear(message);
        });
        commands_->add({"sneak", "sneak: the player goes quietly, or as usual again", [this](const std::string&, const Doer&) {
            if (!kind_) throw CommandError("This game has no [senses]");
            sneak(!sneaking_);
        }, {}});
        commands_->add({"noise", "noise <number>: whoever is near hears the player for a moment. 1 is as loud as walking", [this](const std::string& rest, const Doer&) {
            loud_ = std::max(loud_, numberIn(rest).value_or(1));
            loudLeft_ = loudFor;
        }, [](const std::string& rest) {
            if (const auto number = numberIn(rest); !number || *number < 0 || *number > 20) throw CommandError("'" + rest + "' should be a number from 0 to 20");
        }});
        commands_->addReader([this](const std::string& name, const Doer& doer) { return read(name, doer); });
        kernel.provide<Senses>(*this);
    }
    void stop() noexcept override {
        heard_.reset();
        parts_->remove(*this);
        project_ = nullptr;
        kind_.reset();
        forget();
    }

    // ---- The contract ----

    bool here() const override { return kind_.has_value(); }
    bool perceives(ObjectId npc, ObjectId other, double reach) const override {
        const PlacedObject* one = objectOf(npc);
        if (!one || !kind_ || !scene() || !scene()->has(npc) || !scene()->has(other)) return false;
        const auto moves = walkers_.find(other);
        return strengthOf(*one, other, Trace{}, moves == walkers_.end() ? 1 : std::max(moves->second.speed > 0.3 ? 1.0 : 0.0, 0.3), reach, false).first > 0;
    }
    double sure(ObjectId npc, ObjectId player) const override {
        if (guest() && project_ && player == project_->player()) {
            const PlacedObject* object = objectOf(npc);
            return object && aware_.contains(object->name) ? 1 : 0;
        }
        const auto found = seekers_.find({npc, player});
        return found == seekers_.end() ? 0 : found->second.level;
    }
    double light(const Vec3& at) const override { return lightAt(at); }
    void hurtByOther(ObjectId npc) override { excused_.insert(npc); }
    bool sneaking() const override { return sneaking_; }
    void sneak(bool on) override {
        if (!kind_ || !project_ || project_->player() == 0 || on == sneaking_) return;
        sneaking_ = on;
        unnoticed_ = 0;
        project_->setGait(project_->player(), on ? std::optional(Gait{kind_->sneakPace, "crouch", "sneak"}) : std::nullopt);
    }

    // ---- For the project, which asks what each NPC knows about ----

    std::optional<Noticed> notices(ObjectId npc, ObjectId player, double chases, double seconds) override {
        const PlacedObject* object = objectOf(npc);
        const Vec3 there = scene()->placement(player).position;
        const Noticed plain{there, distanceOf(npc, there)};
        if (!object || object->data->mind == "follower") return plain;
        const bool coward = object->data->mind == "coward";
        Seeker& seeker = seekers_[{npc, player}];
        seeker.hunts = chases > 0 && !coward;
        if (chases <= 0 && !coward) {
            seeker.level = 0;
            return plain;
        }
        if ((seeker.untilLook -= seconds) <= 0) {
            seeker.untilLook = looksEvery;
            const auto walker = walkers_.find(player);
            const double usual = std::max(object->data->chases, 0.0) > 0 ? object->data->chases : cowardReach;
            std::tie(seeker.strength, seeker.reach) = strengthOf(*object, player, traceOf(player), noiseOf(player, walker == walkers_.end() ? 0 : walker->second.speed), usual, seeker.level >= 1);
        }
        seeker.away = plain.distance;
        // The nearer, the sooner it is sure.
        if (seeker.strength > 0) {
            seeker.place = there;
            seeker.level = std::min(seeker.level + seconds * (0.4 + 2 * seeker.strength) * (traceOf(player).sneaking ? 0.6 : 1) / kind_->notices, 1.0);
        } else if (seeker.level > 0) {
            // It still goes to where it noticed something last.
            seeker.level = std::max(seeker.level - seconds / kind_->forgets, 0.0);
        }
        std::set<ObjectId>& those = knows_[player];
        if (seeker.level >= 1) those.insert(npc);
        else if (seeker.level <= goesAt) those.erase(npc);
        if (!those.contains(npc)) return std::nullopt;
        return Noticed{seeker.place, std::min(plain.distance, near(*object, chases))};
    }

    // ---- As a part of the game ----

    std::vector<std::string> sections() const override { return {"senses"}; }
    std::vector<std::string> objectSettings() const override { return {"senses", "sight angle", "sees in the dark"}; }

    void load(const GameData& game) override {
        std::optional<SensesKind> kind;
        std::map<std::pair<std::string, std::string>, OwnSenses> own;
        for (const auto& [scene, section] : game.others) {
            if (section.kind != "senses") continue;
            const auto wrong = [&section = section](const std::string& problem) { throw ProjectError(section.file, section.line, problem); };
            if (kind) wrong("There can only be one [senses]");
            Fields fields(section);
            const auto number = [&](const std::string& key, double usual, double least, double most) {
                const double value = fields.number(key, usual);
                if (!(value >= least && value <= most)) wrong("'" + key + "' should be from " + textOf(least) + " to " + textOf(most));
                return value;
            };
            SensesKind made;
            if (fields.find("usual")) made.usual = reachIn(fields.text("usual", ""), section, "usual");
            made.angle = number("sight angle", made.angle, 1, 360);
            made.dark = number("dark", made.dark, 0, 1);
            made.sneakPace = number("sneak pace", made.sneakPace, 0.05, 5);
            made.sneakSeen = number("sneak seen", made.sneakSeen, 0, 1);
            made.sneakNoise = number("sneak noise", made.sneakNoise, 0, 1);
            made.notices = number("notices after", made.notices, 0.01, 100);
            made.forgets = number("forgets after", made.forgets, 0.1, 1000);
            made.rain = number("rain", made.rain, 0, 10);
            made.seen = fields.text("seen", "");
            made.noise = fields.text("noise", "");
            made.scent = fields.text("scent", "");
            made.life = fields.text("life", "");
            made.whenUnnoticed = fields.text("when unnoticed", "");
            made.whenNoticed = fields.text("when noticed", "");
            made.every = number("every", made.every, 0.1, 1000);
            made.file = section.file;
            made.line = section.line;
            fields.finish();
            kind = std::move(made);
        }
        for (const auto& [name, scene] : game.scenes) {
            for (const auto& object : scene.objects) {
                const Section section = othersOf(object);
                Fields fields(section);
                OwnSenses one;
                if (fields.find("senses")) one.reach = reachIn(fields.text("senses", ""), section, "senses");
                if (fields.find("sight angle")) {
                    one.angle = fields.number("sight angle", 0);
                    if (*one.angle < 1 || *one.angle > 360) throw ProjectError(section.file, section.line, "'sight angle' should be from 1 to 360");
                }
                one.dark = fields.yes("sees in the dark", false);
                if (one.reach || one.angle || one.dark) own[{name, object.name}] = one;
            }
        }
        kind_ = std::move(kind);
        own_ = std::move(own);
        objects_.clear();
        if (project_) project_->useNoticer(kind_ ? this : nullptr);
        if (!kind_) forget();
    }
    void check(const GameData&) override {
        if (!kind_) return;
        const auto wrong = [&](const std::string& problem) { throw ProjectError(kind_->file, kind_->line, problem); };
        for (const auto* sum : {&kind_->seen, &kind_->noise, &kind_->scent}) {
            if (!sum->empty() && !gameplay_->sum(*sum)) wrong("'" + *sum + "' should be a sum of numbers, values and skills, such as 100-stealth/2");
        }
        if (!kind_->life.empty() && !gameplay_->values().contains(kind_->life)) wrong("There is no [value " + kind_->life + "]");
        for (const auto* line : {&kind_->whenUnnoticed, &kind_->whenNoticed}) {
            if (line->empty()) continue;
            try {
                commands_->check(*line);
            } catch (const std::exception& error) {
                wrong(error.what());
            }
        }
    }

    void enter(Project& project, const RunningScene& scene) override {
        forget();
        project_ = &project;
        scene_ = scene.name;
        project.useNoticer(kind_ ? this : nullptr);
    }
    void leave() override {
        if (project_) project_->useNoticer(nullptr);
        project_ = nullptr;
        forget();
    }
    void removed(const PlacedObject&) override { objects_.clear(); }

    void tick(double seconds) override {
        if (!project_ || !kind_ || project_->paused() || seconds <= 0 || !scene()) return;
        // Nobody can run on tiptoe.
        if (sneaking_ && input_->held("sprint")) sneak(false);
        if (sneaking_ && project_->player() == 0) sneaking_ = false;
        measure(seconds);
        loudLeft_ -= seconds;
        if (loudLeft_ <= 0) loud_ = 0;
        trace_ = ownTrace();
        if (!guest()) {
            wounds();
            std::erase_if(seekers_, [&](const auto& one) { return !scene()->has(one.first.first) || !scene()->has(one.first.second); });
            for (auto& [player, those] : knows_) std::erase_if(those, [&](ObjectId npc) { return !seekers_.contains({npc, player}); });
            std::tie(level_, near_) = stateOf(project_->player());
        }
        tell(seconds);
        const bool now = level_ >= 1;
        if (now && !noticed_) run(sneaking_ ? kind_->whenNoticed : "");
        noticed_ = now;
        if (!project_ || !kind_) return;
        // Whoever sneaks past somebody gets better at it.
        if (sneaking_ && near_ && !now && speedOf(project_->player()) > 0.3 && (unnoticed_ += seconds) >= kind_->every) {
            unnoticed_ = 0;
            run(kind_->whenUnnoticed);
        }
    }

private:
    static constexpr double goesAt = 0.02; // so sure one still has to be to look for somebody

    [[nodiscard]] Scene* scene() const { return project_ ? world_->findScene(scene_) : nullptr; }
    [[nodiscard]] bool guest() const { return network_->role() == NetworkRole::guest; }
    [[nodiscard]] bool known(ObjectId npc, ObjectId player) const {
        const auto found = knows_.find(player);
        return found != knows_.end() && found->second.contains(npc);
    }
    // Minds only come for those who are nearer than this.
    [[nodiscard]] static double near(const PlacedObject& object, double chases) { return (chases > 0 ? chases : object.data->mind == "coward" ? cowardReach : 8) * 0.95; }
    void run(const std::string& line) const {
        if (!line.empty() && project_) (void)commands_->run(std::string(line), {scene_, project_->player(), 0});
    }
    void forget() {
        sneaking_ = noticed_ = near_ = false;
        level_ = loud_ = unnoticed_ = 0;
        seekers_.clear();
        knows_.clear();
        walkers_.clear();
        traces_.clear();
        lives_.clear();
        excused_.clear();
        aware_.clear();
        told_.clear();
        objects_.clear();
    }

    static Reach reachIn(const std::string& text, const Section& section, const std::string& key) {
        Reach reach;
        for (const auto& piece : piecesOf(text, ',')) {
            const auto [name, rest] = firstWord(piece);
            const auto meters = numberIn(rest);
            double* to = name == "sight" ? &reach.sight : name == "hearing" ? &reach.hearing : name == "smell" ? &reach.smell : nullptr;
            if (!to || !meters || *meters < 0 || *meters > 200) throw ProjectError(section.file, section.line, "'" + key + "' should be sight, hearing and smell with how far they go, such as: sight 16, hearing 8");
            *to = *meters;
        }
        return reach;
    }

    [[nodiscard]] const PlacedObject* objectOf(ObjectId id) const {
        const auto& all = project_->objects();
        // Their places in the list change, so this looks whether it is still the same one.
        if (const auto found = objects_.find(id); found != objects_.end() && found->second < all.size() && all[found->second].id == id) return all[found->second].data ? &all[found->second] : nullptr;
        objects_.clear();
        for (std::size_t i = 0; i < all.size(); ++i) objects_[all[i].id] = i;
        const auto found = objects_.find(id);
        return found == objects_.end() || !all[found->second].data ? nullptr : &all[found->second];
    }
    [[nodiscard]] double distanceOf(ObjectId npc, const Vec3& there) const {
        const Vec3 way = geometry::minus(there, scene()->placement(npc).position);
        return std::sqrt(geometry::dot(way, way));
    }
    [[nodiscard]] double speedOf(ObjectId id) const {
        const auto found = walkers_.find(id);
        return found == walkers_.end() ? 0 : found->second.speed;
    }
    // How fast everybody goes, also those whom another computer moves.
    void measure(double seconds) {
        untilMeasure_ += seconds;
        if (untilMeasure_ < looksEvery) return;
        const double passed = std::exchange(untilMeasure_, 0.0);
        std::map<ObjectId, Walker> now;
        const auto look = [&](ObjectId id) {
            if (!scene()->has(id)) return;
            Walker one = walkers_.contains(id) ? walkers_.at(id) : Walker{};
            const Vec3 at = scene()->placement(id).position, way = geometry::minus(at, one.known ? one.at : at);
            one.speed = std::hypot(way.x, way.z) / passed;
            one.at = at;
            one.known = true;
            now[id] = one;
        };
        for (const ObjectId id : project_->everyone()) look(id);
        for (const auto& one : project_->objects()) {
            if (one.data && one.data->npc) look(one.id);
        }
        walkers_ = std::move(now);
    }

    // ---- What there is to notice about players ----

    [[nodiscard]] double part(const std::string& sum) const { return sum.empty() ? 1 : std::clamp(gameplay_->sum(sum).value_or(100) / 100, 0.0, 10.0); }
    [[nodiscard]] Trace ownTrace() const {
        const auto rounded = [](double number) { return std::round(number * 50) / 50; };
        return {sneaking_, rounded(part(kind_->seen)), rounded(part(kind_->noise)), rounded(part(kind_->scent)), std::max(loud_, project_->diggingUp().empty() ? 0.0 : digNoise)};
    }
    [[nodiscard]] Trace traceOf(ObjectId player) const {
        if (player == project_->player()) return trace_;
        const auto found = traces_.find(player);
        return found == traces_.end() ? Trace{} : found->second;
    }
    // Compared with somebody who walks.
    [[nodiscard]] double noiseOf(ObjectId player, double speed) const {
        const Trace trace = traceOf(player);
        const PlacedObject* object = objectOf(project_->player());
        const double walking = object && object->data->speed > 0 ? object->data->speed : 4;
        double noise = std::min(speed / walking, 2.5);
        if (trace.sneaking) noise *= kind_->sneakNoise / std::max(kind_->sneakPace, 0.05); // so it is that part at the usual sneaking pace
        return std::max(noise * trace.noise, trace.loud);
    }

    // 1 in the sun or next to a lamp.
    [[nodiscard]] double lightAt(const Vec3& at) const {
        const BlockPlace place{static_cast<int>(std::lround(at.x)), static_cast<int>(std::floor(at.y)), static_cast<int>(std::lround(at.z))};
        const BlockGrid* grid = blocks_->find(scene_);
        if (!grid) return day_->light();
        const double sun = day_->light() * (weather_->outside(place) ? 1 : indoors);
        if (sun > 0.95 || !grid->kinds().anyLight()) return sun;
        for (int x = -lampReach; x <= lampReach; ++x) {
            for (int y = -lampReach / 2; y <= lampReach; ++y) {
                for (int z = -lampReach; z <= lampReach; ++z) {
                    if (const BlockId id = grid->at({place.x + x, place.y + y, place.z + z}); id != air && grid->kinds().kind(id).light) return 1;
                }
            }
        }
        return sun;
    }

    // ---- What an NPC notices now ----

    [[nodiscard]] bool seesPast(ObjectId one, const Vec3& from, ObjectId other, const Vec3& to) const {
        const Vec3 way = geometry::minus(to, from);
        const double far_ = std::sqrt(geometry::dot(way, way));
        if (far_ < 0.01) return true;
        const auto hit = physics_->firstHit(scene_, from, geometry::times(way, 1 / far_), far_, one);
        if (!hit || hit->object == other) return true;
        const PlacedObject* between = objectOf(hit->object); // somebody else does not hide them, but a wall does
        return between && (between->data->npc || between->data->player);
    }
    // Players on other computers have no body here.
    [[nodiscard]] double heightOf(ObjectId id) const { return physics_->hasBody(scene_, id) ? physics_->body(scene_, id).size.y : usualHeight; }
    // From 0 for nothing to 1 for right in front of it, and how far its best sense goes for somebody who walks in the light.
    [[nodiscard]] std::pair<double, double> strengthOf(const PlacedObject& npc, ObjectId other, const Trace& trace, double noise, double usual, bool alert) const {
        const auto found = own_.find({scene_, npc.data->name});
        const OwnSenses own = found == own_.end() ? OwnSenses{} : found->second;
        const Reach reach = own.reach ? *own.reach : Reach{kind_->usual.sight * usual, kind_->usual.hearing * usual, kind_->usual.smell * usual};
        const double longest = std::max({reach.sight, reach.hearing, reach.smell}), more = alert ? alertReach : 1;
        const Vec3 at = scene()->placement(npc.id).position, there = scene()->placement(other).position, way = geometry::minus(there, at);
        const double far_ = std::sqrt(geometry::dot(way, way));
        if (far_ < touching && !trace.sneaking) return {1, longest};
        const auto part = [&](double reaches) { return reaches <= 0 || far_ >= reaches ? 0.0 : 1 - far_ / reaches; };
        double best = part(reach.smell * trace.scent * more * (reach.smell > 0 && weather_->strength() > 0 && !weather_->here().empty() ? kind_->rain : 1));
        const bool couldSee = far_ < reach.sight * trace.seen * more && inFront(npc.id, way, own.angle.value_or(kind_->angle), alert);
        const bool couldHear = far_ < reach.hearing * noise * more;
        if (!couldSee && !couldHear) return {best, longest};
        const Vec3 up{0, heightOf(npc.id) * eyes, 0}, theirs{0, heightOf(other) * eyes * (trace.sneaking ? 0.3 : 1), 0};
        const bool open = seesPast(npc.id, geometry::plus(at, up), other, geometry::plus(there, theirs));
        if (couldHear) best = std::max(best, part(reach.hearing * noise * more * (open ? 1 : throughWalls)));
        if (couldSee && open) {
            const double light = own.dark ? 1 : kind_->dark + (1 - kind_->dark) * lightAt(there);
            best = std::max(best, part(reach.sight * trace.seen * more * light * (trace.sneaking ? kind_->sneakSeen : 1)));
        }
        return {best, longest};
    }
    [[nodiscard]] bool inFront(ObjectId npc, const Vec3& way, double angle, bool alert) const {
        if (alert || angle >= 360 || !rigging_->rig(scene_, npc)) return true;
        const double along = std::hypot(way.x, way.z), across = rigging_->facing(scene_, npc).across * std::numbers::pi / 180;
        if (along < 0.01) return true;
        return (-std::sin(across) * way.x - std::cos(across) * way.z) / along >= std::cos(angle / 2 * std::numbers::pi / 180);
    }
    // Whoever is hurt knows where the nearest player is.
    void wounds() {
        if (kind_->life.empty()) return;
        std::map<ObjectId, double> now;
        for (auto& [who, seeker] : seekers_) {
            const PlacedObject* object = objectOf(who.first);
            if (!object || !scene()->has(who.first) || !scene()->has(who.second)) continue;
            const auto [life, isNew] = now.try_emplace(who.first, 0);
            if (isNew) life->second = gameplay_->value(kind_->life, object->name);
            const auto before = lives_.find(who.first);
            if (before == lives_.end() || life->second >= before->second || excused_.contains(who.first)) continue;
            const auto next = seekers_.find({who.first, nearest(who.first)});
            if (next == seekers_.end()) continue;
            next->second.level = 1;
            next->second.place = scene()->placement(next->first.second).position;
            knows_[next->first.second].insert(who.first);
        }
        lives_ = std::move(now);
        excused_.clear();
    }
    [[nodiscard]] ObjectId nearest(ObjectId npc) const {
        ObjectId best = 0;
        double least = 1e9;
        for (const ObjectId player : project_->everyone()) {
            if (!scene()->has(player)) continue;
            if (const double far_ = distanceOf(npc, scene()->placement(player).position); far_ < least) {
                least = far_;
                best = player;
            }
        }
        return best;
    }
    // How sure the one who is most sure of a player is, and whether anybody could notice them.
    [[nodiscard]] std::pair<double, bool> stateOf(ObjectId player) const {
        double most = 0;
        bool near = false;
        for (const auto& [who, seeker] : seekers_) {
            if (who.second != player || !seeker.hunts) continue;
            most = std::max(most, known(who.first, player) ? 1 : seeker.level);
            near = near || seeker.away < seeker.reach;
        }
        return {most, near};
    }

    // ---- With others ----

    void tell(double seconds) {
        if ((untilTell_ -= seconds) > 0) return;
        untilTell_ = tellsEvery;
        if (guest()) {
            const std::string now = std::string("trace;") + (trace_.sneaking ? "1" : "0") + ";" + textOf(trace_.seen) + ";" + textOf(trace_.noise) + ";" + textOf(trace_.scent) + ";" + textOf(trace_.loud);
            if (now != told_[0]) network_->send(channel, told_[0] = now);
            return;
        }
        if (network_->role() != NetworkRole::host) return;
        for (const auto& one : network_->players()) {
            const ObjectId figure = one.number == network_->number() ? 0 : network_->figure(one.number);
            if (figure == 0) continue;
            const auto [level, near] = stateOf(figure);
            std::string now = "level;" + textOf(std::floor(level * 20) / 20) + ";" + (near ? "1" : "0");
            if (const auto those = knows_.find(figure); those != knows_.end()) {
                for (const ObjectId npc : those->second) {
                    if (const PlacedObject* object = objectOf(npc); object && now.size() + object->name.size() < longestMessage) now += ";" + object->name;
                }
            }
            if (now != told_[one.number]) network_->send(channel, told_[one.number] = now, one.number);
        }
    }
    void hear(const ChannelHeard& message) {
        const std::vector<std::string> all = piecesOf(message.text, ';');
        const auto number = [&](std::size_t i, double most) { return std::clamp(numberIn(all[i]).value_or(0), 0.0, most); };
        if (network_->role() == NetworkRole::host && all.size() == 6 && all[0] == "trace") {
            if (const ObjectId figure = network_->figure(message.from); figure != 0) traces_[figure] = {all[1] == "1", number(2, 10), number(3, 10), number(4, 10), number(5, 20)};
        } else if (guest() && all.size() >= 3 && all[0] == "level") {
            level_ = number(1, 1);
            near_ = all[2] == "1";
            aware_.clear();
            for (std::size_t i = 3; i < all.size(); ++i) aware_.insert(network_->nameHere(all[i]));
        }
    }

    // "sneaking", "noticed" from 0 to 100, "noticed by this", and "noticed word" for the screen.
    [[nodiscard]] std::optional<std::string> read(const std::string& name, const Doer& doer) const {
        if (!kind_ || !project_) return std::nullopt;
        if (name == "sneaking") return sneaking_ ? "yes" : "no";
        if (name == "noticed") return textOf(std::round(level_ * 100));
        if (name == "noticed word") return interface_->translate(level_ >= 1 ? "Noticed" : level_ >= 0.3 ? "They notice something" : near_ ? "Hidden, but somebody is near" : "Hidden");
        if (name == "noticed by this") {
            if (doer.object == 0) return "no";
            if (guest()) return sure(doer.object, project_->player()) >= 1 ? "yes" : "no";
            return known(doer.object, project_->player()) ? "yes" : "no";
        }
        return std::nullopt;
    }

    std::optional<SensesKind> kind_;
    std::map<std::pair<std::string, std::string>, OwnSenses> own_; // by scene and object
    bool sneaking_ = false, noticed_ = false, near_ = false;
    double level_ = 0, loud_ = 0, loudLeft_ = 0, unnoticed_ = 0, untilMeasure_ = 0, untilTell_ = 0;
    Trace trace_;
    std::map<std::pair<ObjectId, ObjectId>, Seeker> seekers_; // by NPC and player
    std::map<ObjectId, std::set<ObjectId>> knows_;            // players, and the NPCs that come for them
    std::map<ObjectId, Walker> walkers_;
    std::map<ObjectId, Trace> traces_;       // of players on other computers
    std::map<ObjectId, double> lives_;
    std::set<ObjectId> excused_;
    std::set<std::string> aware_;            // on a guest: the NPCs that know about its player
    std::map<int, std::string> told_;        // what each computer heard last
    mutable std::map<ObjectId, std::size_t> objects_; // where they are in the list
    std::string scene_;
    World* world_ = nullptr;
    Physics* physics_ = nullptr;
    Blocks* blocks_ = nullptr;
    Rigging* rigging_ = nullptr;
    Commands* commands_ = nullptr;
    Interface* interface_ = nullptr;
    Input* input_ = nullptr;
    Gameplay* gameplay_ = nullptr;
    Day* day_ = nullptr;
    Weather* weather_ = nullptr;
    Network* network_ = nullptr;
    GameParts* parts_ = nullptr;
    Project* project_ = nullptr;
    Subscription heard_;
};

} // namespace

std::unique_ptr<Module> makeSenses() { return std::make_unique<SensesModule>(); }

} // namespace accursed
