// Made by AI
#include "accursed/bands/bands.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <optional>
#include <random>
#include <sstream>

#include "accursed/blocks/blocks.hpp"
#include "accursed/blocks/ground.hpp"
#include "accursed/commands/commands.hpp"
#include "accursed/creatures/creatures.hpp"
#include "accursed/factions/factions.hpp"
#include "accursed/gameplay/gameplay.hpp"
#include "accursed/interface/interface.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/network/network.hpp"
#include "accursed/physics/physics.hpp"
#include "accursed/project/game_part.hpp"
#include "accursed/project/project.hpp"
#include "accursed/project/text_file.hpp"
#include "accursed/world/world_module.hpp"

namespace accursed {

namespace {

// ---- Numbers worth changing ----
constexpr double looksEvery = 0.25;   // seconds between two looks at everything
constexpr double informsEvery = 1;    // seconds between two times that guests are told
constexpr double strides = 22;        // blocks to the next place that a band walks to
constexpr double together = 5;        // blocks to the first one, from which on the others catch up
constexpr double follows = 4;         // the same to the player who hired them
constexpr double strays = 18;         // blocks to the first one, and to every player, from which on somebody is lost
constexpr double lostAt = 45;         // blocks from that player where they appear next to them again
constexpr double talksWithin = 8;     // blocks between a player and whoever they talk to
constexpr double asksWithin = 4.5;    // blocks to a player from whom they want something
constexpr double waitsFor = 25;       // seconds that they wait for an answer
constexpr double runsAway = 18;       // blocks. Whoever is further away does not want to pay
constexpr double defends = 14;        // blocks around the player who hired them
constexpr double healsBy = 1;         // life each second while nobody attacks those who are hired
constexpr double trackedWithin = 70;  // blocks to a creature that they can find
constexpr double sharedWithin = 30;   // blocks from it, for players who get a part of the reward
constexpr double leavesFor = 40;      // seconds, and then they are gone when nobody is close
constexpr const char* channel = "bands";

std::vector<std::string> parts(const std::string& text, char between, bool empty = false) {
    std::vector<std::string> all;
    std::istringstream words(text);
    for (std::string one; std::getline(words, one, between);) {
        if (one = trimmed(one); empty || !one.empty()) all.push_back(one);
    }
    return all;
}

struct BandKind { // [band]
    std::string name, file, title, when;
    std::vector<std::string> members, hunts, says, saysHunting;
    int line = 0, fewest = 1, many = 3, most = 1;
    double every = 200, nearest = 28, furthest = 45, leaves = 110, huntChance = 1;
    double hits = 5, hitsEvery = 1.2, reach = 1.4;
    std::string hireTitle, hireNeeds, hirePays;
    double hireLasts = 1200;
    std::string demandSays, demandTitle, demandNeeds, demandPays; // with the last one they want something from players
    std::string whenDone; // for each player who was there when the creature died
    double left = 0;      // until the next one
};

struct Now {
    int number = 0;
    double angle = 0, waited = 0;
    std::optional<Vec3> goal;
    std::map<std::string, double> lives; // the most of each that was seen
    std::map<std::string, double> rests; // of each member, until the next blow
};

class BandsModule final : public Module, public Bands, public GamePart {
public:
    ModuleInfo info() const override {
        return {"AI_accursed-bands", {0, 1}, {{"bands", {1, 0}}},
                {{"world", {1, 0}}, {"physics", {1, 0}}, {"blocks", {1, 1}}, {"commands", {1, 0}}, {"interface", {1, 0}}, {"gameplay", {1, 0}}, {"creatures", {1, 2}}, {"network", {1, 3}}, {"factions", {1, 1}}, {"game parts", {1, 2}}}};
    }

    void start(Kernel& kernel) override {
        world_ = &kernel.get<World>();
        physics_ = &kernel.get<Physics>();
        blocks_ = &kernel.get<Blocks>();
        commands_ = &kernel.get<Commands>();
        interface_ = &kernel.get<Interface>();
        gameplay_ = &kernel.get<Gameplay>();
        network_ = &kernel.get<Network>();
        factions_ = &kernel.get<Factions>();
        messages_ = &kernel.messages();
        parts_ = &kernel.get<GameParts>();
        parts_->add(*this);
        heard_ = messages_->subscribe<ChannelHeard>([this](const ChannelHeard& message) {
            if (message.channel == channel && project_ && scene()) guest() ? fromHost(message.text) : fromGuest(message.from, message.text);
        });
        commands_->add({"talk to band", "talk to band: opens the menu of the [band] that this one belongs to", [this](const std::string&, const Doer& doer) { talk(doer.object); }, none});
        commands_->add({"anger band", "anger band: for 'when hit' of an object in a [band]. They fight the player from now on, unless they were hired", [this](const std::string&, const Doer& doer) {
            const Band* band = bandOf(doer.object);
            if (!band || band->is == Band::Is::hostile || (band->is == Band::Is::hired && band->whom == own())) return;
            for (const auto& name : band->members) {
                const PlacedObject* one = project_->find(name);
                if (one && one->id == doer.object) return guest() ? network_->send(channel, "anger;" + network_->nameThere(name)) : decided(std::string(name), "anger", "");
            }
        }, none});
        commands_->add({"band", "band <band>: one comes now, whatever its 'when' says", [this](const std::string& rest, const Doer&) { (void)come(rest); }, [this](const std::string& rest) {
            if (!kindOf(rest)) throw CommandError("There is no [band " + rest + "]");
        }});
        commands_->addReader([this](const std::string& name, const Doer& doer) -> std::optional<std::string> {
            if (kinds_.empty() || !name.starts_with("band ")) return std::nullopt;
            if (name == "band followers") {
                std::size_t count = 0;
                for (const auto& one : bands_) count += one.is == Band::Is::hired && one.whom == own() ? one.members.size() : 0;
                return std::to_string(count);
            }
            const Band* band = bandOf(doer.object);
            if (name == "band hostile") return band && band->is == Band::Is::hostile ? "yes" : "no";
            if (name == "band target") return band && !band->target.empty() ? titleOf(band->target) : "none";
            return std::nullopt;
        });
        kernel.provide<Bands>(*this);
    }
    void stop() noexcept override {
        heard_.reset();
        parts_->remove(*this);
        project_ = nullptr;
        forget();
    }

    const std::vector<Band>& all() const override { return bands_; }
    bool come(const std::string& name) override {
        const BandKind* kind = kindOf(name);
        if (!kind || guest() || !project_ || !scene()) return false;
        const auto all = players();
        if (all.empty()) return false;
        const auto& [whom, at] = all[turn_++ % all.size()];
        const BlockGrid* grid = blocks_->find(scene_);
        std::optional<Vec3> from;
        for (int i = 0; i < 24 && grid && !from; ++i) {
            const double angle = between(0, 6.28318), far = between(kind->nearest, kind->furthest);
            from = openGround(*grid, at.x + std::cos(angle) * far, at.z + std::sin(angle) * far, static_cast<int>(at.y));
        }
        if (!from) return false;
        Band made{.kind = name};
        Now now{.number = ++number_, .angle = std::atan2(at.z - from->z, at.x - from->x) + between(-0.9, 0.9)};
        std::vector<std::string> bag;
        const int many = static_cast<int>(std::floor(between(kind->fewest, kind->many + 0.999)));
        for (int i = 0; i < many; ++i) {
            if (bag.empty()) {
                bag = kind->members;
                std::shuffle(bag.begin(), bag.end(), random_);
            }
            if (const std::string one = make(bag.back(), *from); !one.empty()) made.members.push_back(one);
            bag.pop_back();
        }
        if (made.members.empty()) return false;
        if (!kind->demandPays.empty()) {
            made.is = Band::Is::demanding;
            made.whom = whom;
        } else if (!kind->hunts.empty() && between(0, 1) < kind->huntChance) {
            made.target = findTarget(*kind, *from);
            if (!made.target.empty()) made.is = Band::Is::hunting;
        }
        bands_.push_back(std::move(made));
        now_.push_back(std::move(now));
        untilInform_ = 0;
        return true;
    }

    // ---- As a part of the game ----

    std::vector<std::string> sections() const override { return {"band"}; }
    void load(const GameData& game) override {
        std::vector<BandKind> kinds;
        for (const auto& [scene, section] : game.others) {
            if (section.kind != "band") continue;
            const auto wrong = [&section = section](const std::string& what) { throw ProjectError(section.file, section.line, what); };
            if (section.name.empty() || section.name.find(';') != std::string::npos) wrong("This needs a name without a ;, such as [band mercenaries]");
            if (std::any_of(kinds.begin(), kinds.end(), [&, &here = section](const BandKind& one) { return one.name == here.name; })) wrong("There are two of these named '" + section.name + "'");
            Fields fields(section);
            const auto number = [&](const std::string& key, double usual, double low, double high) {
                const double value = fields.number(key, usual);
                if (!(value >= low && value <= high)) wrong("'" + key + "' is out of range");
                return value;
            };
            BandKind made{.name = section.name, .file = section.file, .title = fields.text("title", section.name), .when = fields.text("when", ""), .members = parts(fields.text("members", ""), ','), .hunts = parts(fields.text("hunts", ""), ','), .says = parts(fields.text("says", ""), '|'), .saysHunting = parts(fields.text("says hunting", ""), '|'), .line = section.line};
            made.fewest = static_cast<int>(number("fewest", made.fewest, 1, 20));
            made.many = static_cast<int>(number("many", std::max(made.many, made.fewest), made.fewest, 20));
            made.most = static_cast<int>(number("most", made.most, 0, 20));
            made.every = number("every", made.every, 1, 1e6);
            made.nearest = number("nearest", made.nearest, 1, 100);
            made.furthest = number("furthest", std::max(made.furthest, made.nearest), made.nearest, 120);
            made.leaves = number("leaves", made.leaves, made.furthest, 500);
            made.huntChance = number("hunts chance", made.huntChance, 0, 1);
            made.hits = number("hits", made.hits, 0, 1e6);
            made.hitsEvery = number("hits every", made.hitsEvery, 0.1, 1000);
            made.reach = number("reach", made.reach, 0.1, 100);
            made.hireTitle = fields.text("hire title", "Hire them");
            made.hireNeeds = fields.text("hire needs", "");
            made.hirePays = fields.text("hire pays", "");
            made.hireLasts = number("hire lasts", made.hireLasts, 1, 1e6);
            made.demandSays = fields.text("demand says", "");
            made.demandTitle = fields.text("demand title", "Pay");
            made.demandNeeds = fields.text("demand needs", "");
            made.demandPays = fields.text("demand pays", "");
            made.whenDone = fields.text("when done", "");
            fields.finish();
            if (made.members.empty()) wrong("Say who is in it, such as: members = mercenary, archer");
            for (const auto* names : {&made.members, &made.hunts}) {
                for (const auto& name : *names) {
                    const bool known = std::any_of(game.scenes.begin(), game.scenes.end(), [&](const auto& one) {
                        return std::any_of(one.second.objects.begin(), one.second.objects.end(), [&](const ObjectData& object) { return object.name == name; });
                    });
                    if (!known) wrong("There is no [object " + name + "]");
                }
            }
            made.left = made.every * between(0.3, 1);
            kinds.push_back(std::move(made));
        }
        kinds_ = std::move(kinds);
        forget();
    }
    void check(const GameData&) override {
        for (const auto& kind : kinds_) {
            const auto checked = [&](const std::string& line) {
                try {
                    if (!line.empty()) commands_->check(line);
                } catch (const std::exception& problem) {
                    throw ProjectError(kind.file, kind.line, problem.what());
                }
            };
            for (const auto* line : {&kind.hirePays, &kind.demandPays, &kind.whenDone}) checked(*line);
            for (const auto* line : {&kind.when, &kind.hireNeeds, &kind.demandNeeds}) checked(line->empty() ? "" : "if " + *line + ": pause");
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
        for (std::size_t i = 0; i < bands_.size() && !guest(); ++i) {
            const Band& one = bands_[i];
            std::ostringstream text;
            text << one.kind << ';' << static_cast<int>(one.is) << ';' << one.target << ';' << one.whom << ';' << one.left << ';';
            for (const auto& name : one.members) text << name << '/';
            to["bands"][std::to_string(i)] = text.str();
        }
    }
    void restore(const SaveData& from) override {
        forget();
        const auto found = from.find("bands");
        if (found == from.end()) return;
        for (const auto& [number, text] : found->second) {
            const auto all = parts(text, ';', true);
            if (all.size() < 6) continue;
            if (auto one = bandIn(all, 0, all[5])) {
                bands_.push_back(std::move(*one));
                now_.push_back({.number = ++number_, .angle = between(0, 6.28318)});
            }
        }
    }

    void tick(double seconds) override {
        if (kinds_.empty() || !project_ || project_->paused() || !scene() || guest() || network_->role() == NetworkRole::joining) return;
        if ((sinceLook_ += seconds) < looksEvery) return;
        const double passed = std::min(sinceLook_, 1.0);
        sinceLook_ = 0;
        const auto around = players();
        if (around.empty()) return;
        for (auto& kind : kinds_) {
            if (kind.most == 0 || (kind.left -= passed) > 0) continue;
            kind.left = kind.every * between(0.7, 1.3);
            const auto there = std::count_if(bands_.begin(), bands_.end(), [&](const Band& one) { return one.kind == kind.name; });
            if (there < kind.most && (kind.when.empty() || isSo(kind.when, 0))) (void)come(kind.name);
        }
        std::vector<std::function<void()>> after; // commands can change anything, so they come last
        for (std::size_t i = 0; i < bands_.size();) {
            if (live(bands_[i], now_[i], passed, around, after)) ++i;
            else {
                bands_.erase(bands_.begin() + static_cast<std::ptrdiff_t>(i));
                now_.erase(now_.begin() + static_cast<std::ptrdiff_t>(i));
            }
        }
        inform(passed);
        for (const auto& one : after) {
            if (project_ && scene()) one();
        }
    }

private:
    static void none(const std::string& rest) {
        if (!rest.empty()) throw CommandError("'" + rest + "' does not belong here");
    }
    [[nodiscard]] bool guest() const { return network_->role() == NetworkRole::guest; }
    [[nodiscard]] Scene* scene() const { return world_->findScene(scene_); }
    [[nodiscard]] static double away(const Vec3& a, const Vec3& b) { return std::hypot(a.x - b.x, a.y - b.y, a.z - b.z); }
    [[nodiscard]] double between(double from, double to) { return std::uniform_real_distribution<double>(from, to)(random_); }
    [[nodiscard]] const BandKind* kindOf(const std::string& name) const {
        const auto found = std::find_if(kinds_.begin(), kinds_.end(), [&](const BandKind& one) { return one.name == name; });
        return found == kinds_.end() ? nullptr : &*found;
    }
    // The name of the player on this computer, as in Band::whom.
    [[nodiscard]] std::string own() const {
        if (!guest()) return "";
        for (const auto& one : network_->players()) {
            if (one.number == network_->number()) return one.name;
        }
        return "";
    }
    [[nodiscard]] bool isSo(const std::string& condition, ObjectId object) const {
        try {
            return condition.empty() || commands_->isSo(condition, {scene_, project_->player(), object});
        } catch (const std::exception&) {
            return false;
        }
    }
    void forget() {
        bands_.clear();
        now_.clear();
        last_.clear();
    }
    [[nodiscard]] const PlacedObject* thereIs(const std::string& name) const {
        const PlacedObject* object = name.empty() ? nullptr : project_->find(name);
        return object && object->data && scene()->has(object->id) ? object : nullptr;
    }
    [[nodiscard]] Vec3 at(const PlacedObject& object) const { return scene()->placement(object.id).position; }
    [[nodiscard]] std::string titleOf(const std::string& name) const {
        const PlacedObject* object = project_ ? project_->find(name) : nullptr;
        if (!object || !object->data) return name;
        const Section section = othersOf(*object->data);
        return interface_->translate(Fields(section).text("title", object->data->name));
    }
    [[nodiscard]] const Band* bandOf(ObjectId object) const {
        if (!project_ || object == 0) return nullptr;
        for (const auto& band : bands_) {
            for (const auto& name : band.members) {
                if (const PlacedObject* one = project_->find(name); one && one->id == object) return &band;
            }
        }
        return nullptr;
    }
    [[nodiscard]] std::vector<std::pair<std::string, Vec3>> players() const {
        std::vector<std::pair<std::string, Vec3>> all;
        if (scene()->has(project_->player())) all.push_back({"", scene()->placement(project_->player()).position});
        if (network_->role() != NetworkRole::host) return all;
        for (const auto& one : network_->players()) {
            const ObjectId figure = one.number == network_->number() ? 0 : network_->figure(one.number);
            if (figure != 0 && scene()->has(figure)) all.push_back({one.name, scene()->placement(figure).position});
        }
        return all;
    }
    std::string make(const std::string& name, const Vec3& near_) {
        const BlockGrid* grid = blocks_->find(scene_);
        std::optional<Vec3> feet;
        for (int tries = 0; tries < 8 && !feet; ++tries) feet = openGround(*grid, near_.x + between(-3, 3), near_.z + between(-3, 3), static_cast<int>(near_.y));
        Vec3 place = feet.value_or(near_);
        double tall = 2;
        for (const auto& object : project_->game().scenes.at(scene_).objects) {
            if (object.name == name && object.body) tall = object.body->size.y;
        }
        place.y += tall / 2 + 0.05;
        const ObjectId made = project_->make(name, &place);
        for (const auto& object : project_->objects()) {
            if (object.id == made) return object.name;
        }
        return "";
    }
    // The nearest creature that they are paid for, or one that begins to live there now.
    std::string findTarget(const BandKind& kind, const Vec3& from) {
        std::string found;
        double least = trackedWithin;
        for (const auto& one : project_->objects()) {
            if (!one.data || !scene()->has(one.id) || std::find(kind.hunts.begin(), kind.hunts.end(), one.data->name) == kind.hunts.end()) continue;
            if (const double far = away(at(one), from); far < least) {
                least = far;
                found = one.name;
            }
        }
        const BlockGrid* grid = blocks_->find(scene_);
        for (int i = 0; i < 16 && found.empty(); ++i) {
            const double angle = between(0, 6.28318), far = between(0.5, 0.9) * strides * 1.6;
            const auto place = openGround(*grid, from.x + std::cos(angle) * far, from.z + std::sin(angle) * far, static_cast<int>(from.y));
            if (place) found = make(kind.hunts[static_cast<std::size_t>(between(0, static_cast<double>(kind.hunts.size()) - 0.001))], *place);
        }
        return found;
    }

    void go(const PlacedObject& object, const Vec3& goal, double near_) {
        const Vec3 here = at(object);
        project_->direct(object.id, std::hypot(goal.x - here.x, goal.z - here.z) <= near_ ? Errand{} : Errand{.goal = goal, .determined = true});
    }
    // One more blow at somebody, when they are close enough. Otherwise they go there.
    void attack(const BandKind& kind, Now& now, const PlacedObject& by, const PlacedObject& to, bool forPlayer, std::vector<std::function<void()>>& after) {
        const Vec3 way{at(to).x - at(by).x, at(to).y - at(by).y, at(to).z - at(by).z};
        const Vec3 mine = physics_->body(scene_, by.id).size, theirs = physics_->body(scene_, to.id).size;
        const double gap = std::hypot(std::max(std::abs(way.x) - (mine.x + theirs.x) / 2, 0.0), std::max(std::abs(way.y) - (mine.y + theirs.y) / 2, 0.0), std::max(std::abs(way.z) - (mine.z + theirs.z) / 2, 0.0));
        const bool close = gap <= kind.reach;
        project_->direct(by.id, Errand{.goal = at(to), .speed = close ? 0.05 : 1.0, .determined = true}); // slowly enough to stay there, and to look at the other
        double& rests = now.rests[by.name];
        if (!close || rests > 0) return;
        rests = kind.hitsEvery;
        after.push_back([this, one = by.name, other = to.name, hits = kind.hits, forPlayer, ray = kind.reach > 4] {
            const PlacedObject *mineNow = thereIs(one), *theirsNow = thereIs(other);
            if (!mineNow || !theirsNow) return;
            messages_->publish(ObjectAttacks{one, ray});
            if (const std::string side = factions_->of(theirsNow->id), ours = factions_->of(mineNow->id); !side.empty() && !ours.empty()) factions_->provoke(side, ours);
            const double life = gameplay_->value("life", other) - hits;
            // What it leaves behind is for whoever pays them.
            if (life > 0 || forPlayer) gameplay_->setValue("life", life, other);
            else (void)commands_->run("disappear", {scene_, project_->player(), theirsNow->id});
        });
    }
    // Who comes after a player.
    [[nodiscard]] const PlacedObject* threatTo(const Vec3& player, const Band& band) const {
        const PlacedObject* found = nullptr;
        double least = defends;
        for (const auto& one : project_->objects()) {
            if (!one.data || !one.data->npc || one.data->chases <= 0 || !scene()->has(one.id) || std::find(band.members.begin(), band.members.end(), one.name) != band.members.end()) continue;
            if (!gameplay_->values().contains("life") || gameplay_->value("life", one.name) <= 0 || !isSo(one.data->chasesWhen.text, one.id)) continue;
            if (const Band* other = bandOf(one.id); other && other->is != Band::Is::hostile) continue;
            if (const double far = away(at(one), player); far <= least) {
                least = far;
                found = &one;
            }
        }
        return found;
    }

    // False when they are gone.
    bool live(Band& band, Now& now, double seconds, const std::vector<std::pair<std::string, Vec3>>& around, std::vector<std::function<void()>>& after) {
        std::erase_if(band.members, [&](const std::string& name) { return !thereIs(name); });
        const BandKind* kind = kindOf(band.kind);
        if (band.members.empty() || !kind) return false;
        for (auto& [name, rests] : now.rests) rests -= seconds;
        const PlacedObject& first = *thereIs(band.members.front());
        const Vec3 here = at(first);
        double nearest = 1e9;
        for (const auto& [name, place] : around) nearest = std::min(nearest, away(place, here));
        const auto whom = std::find_if(around.begin(), around.end(), [&](const auto& one) { return one.first == band.whom; });

        const bool gone = band.is != Band::Is::hired && (nearest > kind->leaves || (band.is == Band::Is::leaving && (now.waited += seconds) > leavesFor && nearest > 20));
        if (gone) {
            for (const auto& name : band.members) {
                after.push_back([this, name] {
                    if (const PlacedObject* one = thereIs(name)) (void)commands_->run("disappear", {scene_, project_->player(), one->id});
                });
            }
            return false;
        }

        // Those of a [faction] fight on their own when they see an enemy.
        std::vector<const PlacedObject*> free;
        for (const auto& name : band.members) {
            if (const PlacedObject* one = thereIs(name); !factions_->fighting(one->id)) free.push_back(one);
        }
        switch (band.is) {
        case Band::Is::hired: {
            if ((band.left -= seconds) <= 0) {
                band.is = Band::Is::roaming;
                band.whom.clear();
                break;
            }
            if (whom == around.end()) break;
            const PlacedObject* threat = threatTo(whom->second, band);
            for (const PlacedObject* one : free) { // they rest between two fights
                const double life = gameplay_->value("life", one->name);
                double& most = now.lives.try_emplace(one->name, life).first->second;
                most = std::max(most, life);
                if (!threat && life < most) gameplay_->setValue("life", std::min(most, life + seconds * healsBy), one->name);
            }
            for (std::size_t i = 0; i < free.size(); ++i) {
                if (away(at(*free[i]), whom->second) > lostAt) bring(*free[i], whom->second);
                else if (threat) attack(*kind, now, *free[i], *threat, true, after);
                else go(*free[i], whom->second, follows + static_cast<double>(i));
            }
            return true;
        }
        case Band::Is::hunting: {
            const PlacedObject* target = thereIs(band.target);
            if (!target) {
                band.is = Band::Is::roaming;
                band.target.clear();
                if (!kind->whenDone.empty()) {
                    for (const auto& [name, place] : around) {
                        if (away(place, here) <= sharedWithin) tell(name, "done;" + band.kind, after);
                    }
                }
                break;
            }
            for (const PlacedObject* one : free) attack(*kind, now, *one, *target, false, after);
            return true;
        }
        case Band::Is::demanding: {
            if (whom == around.end()) {
                band.is = Band::Is::leaving;
                break;
            }
            const double far = away(whom->second, here);
            if (far > asksWithin && now.waited <= 0) {
                for (const PlacedObject* one : free) go(*one, whom->second, 2.5);
                return true;
            }
            if (now.waited <= 0) tell(band.whom, "demand;" + first.name, after);
            if ((now.waited += seconds) > waitsFor || far > runsAway) turnOn(band, after);
            for (const PlacedObject* one : free) project_->direct(one->id, Errand{});
            return true;
        }
        case Band::Is::hostile:
            // Their own mind chases the player, as 'chases when = band hostile = yes' of the object says.
            for (const PlacedObject* one : free) project_->direct(one->id, std::nullopt);
            return true;
        case Band::Is::roaming:
        case Band::Is::leaving: break;
        }

        // From one place to the next, about the same way, and all together.
        const bool arrived = now.goal && std::hypot(now.goal->x - here.x, now.goal->z - here.z) < 3;
        if (!now.goal || arrived || (now.waited += band.is == Band::Is::roaming ? seconds : 0) > 30) {
            if (band.is == Band::Is::roaming) now.waited = 0;
            now.angle += arrived || !now.goal ? between(-0.4, 0.4) : between(1, 2.5);
            now.goal.reset();
            const BlockGrid* grid = blocks_->find(scene_);
            for (int i = 0; i < 10 && !now.goal; ++i, now.angle += 0.6) now.goal = openGround(*grid, here.x + std::cos(now.angle) * strides, here.z + std::sin(now.angle) * strides, static_cast<int>(here.y));
        }
        // Whoever talks to them wants them to stand still.
        const bool stands = nearest < 3.5 && band.is == Band::Is::roaming;
        for (const PlacedObject* one : free) {
            if (stands || !now.goal) project_->direct(one->id, Errand{});
            else if (one->id == first.id) project_->direct(one->id, Errand{.goal = now.goal, .speed = 0.6, .determined = true});
            else if (away(at(*one), here) > strays && nearest > strays) bring(*one, here); // they lost their way
            else go(*one, here, together * 0.6);
        }
        return true;
    }
    void bring(const PlacedObject& object, const Vec3& to) {
        const BlockGrid* grid = blocks_->find(scene_);
        const auto feet = openGround(*grid, to.x + between(-4, 4), to.z + between(-4, 4), static_cast<int>(to.y), 6);
        if (!feet) return;
        Placement place = scene()->placement(object.id);
        place.position = {feet->x, feet->y + physics_->body(scene_, object.id).size.y / 2 + 0.05, feet->z};
        scene()->place(object.id, place);
    }
    void turnOn(Band& band, std::vector<std::function<void()>>& after) {
        if (band.is == Band::Is::hostile) return;
        band.is = Band::Is::hostile;
        untilInform_ = 0;
        tell(band.whom, "hostile;" + band.kind, after);
    }

    // ---- Talking to them ----

    void talk(ObjectId object) {
        const Band* band = bandOf(object);
        const BandKind* kind = band ? kindOf(band->kind) : nullptr;
        if (!kind || band->is == Band::Is::hostile) return;
        const std::string member = [&] {
            for (const auto& one : project_->objects()) {
                if (one.id == object) return one.name;
            }
            return std::string();
        }();
        const Doer doer{scene_, project_->player(), object};
        const auto line = [&](const std::vector<std::string>& lines) { return lines.empty() ? std::string() : commands_->fill(interface_->translate(lines[static_cast<std::size_t>(between(0, static_cast<double>(lines.size()) - 0.001))]), doer); };
        const bool mine = band->is == Band::Is::hired && band->whom == own(), asks = band->is == Band::Is::demanding && band->whom == own();
        MenuData menu{.title = interface_->translate(kind->title), .text = asks ? commands_->fill(interface_->translate(kind->demandSays), doer) : band->is == Band::Is::hunting && !kind->saysHunting.empty() ? line(kind->saysHunting) : line(kind->says), .pauses = false, .atBottom = true};
        if (asks) {
            const bool can = isSo(kind->demandNeeds, object);
            menu.choices.push_back({.text = interface_->translate(kind->demandTitle), .chosen = [this, member, pays = kind->demandPays, doer] { ask(member, "paid", pays, doer); }, .dim = !can});
            menu.choices.push_back({.text = interface_->translate("Fight them"), .chosen = [this, member, doer] { ask(member, "fight", "", doer); }});
            menu.canClose = false;
        } else if (mine) {
            menu.text = interface_->translate("They stay with you for") + " " + std::to_string(static_cast<int>(std::ceil(band->left / 60))) + " " + interface_->translate("more minutes");
            menu.choices.push_back({.text = interface_->translate("You can go now"), .chosen = [this, member, doer] { ask(member, "dismiss", "", doer); }});
        } else if (!kind->hirePays.empty() && band->is != Band::Is::hired) {
            menu.choices.push_back({.text = interface_->translate(kind->hireTitle), .chosen = [this, member, pays = kind->hirePays, doer] { ask(member, "hire", pays, doer); }, .dim = !isSo(kind->hireNeeds, object)});
        }
        if (!asks) menu.choices.push_back({.text = interface_->translate("Goodbye"), .chosen = [] {}});
        interface_->open(std::move(menu));
    }
    // The player pays here, and the host does the rest.
    void ask(const std::string& member, const std::string& what, const std::string& pays, const Doer& doer) {
        if (!project_ || !scene()) return;
        const Band* band = bandOf(doer.object);
        if (!band || band->is == Band::Is::hostile || (what == "hire" && band->is == Band::Is::hired)) return;
        if (!pays.empty()) (void)commands_->run(pays, doer);
        if (guest()) network_->send(channel, what + ";" + network_->nameThere(member));
        else decided(member, what, "");
    }
    void decided(const std::string& member, const std::string& what, const std::string& player) {
        const PlacedObject* object = project_->find(member);
        const Band* found = object ? bandOf(object->id) : nullptr;
        if (!found) return;
        const auto index = static_cast<std::size_t>(found - bands_.data());
        Band& band = bands_[index];
        const BandKind* kind = kindOf(band.kind);
        if (!kind) return;
        untilInform_ = 0;
        if (what == "hire" && band.is != Band::Is::hostile && band.is != Band::Is::hired && !kind->hirePays.empty()) {
            band.is = Band::Is::hired;
            band.whom = player;
            band.target.clear();
            band.left = kind->hireLasts;
        } else if (what == "dismiss" && band.is == Band::Is::hired && band.whom == player) {
            band.is = Band::Is::roaming;
            band.whom.clear();
            band.left = 0;
            now_[index].waited = 0;
        } else if (what == "paid" && band.is == Band::Is::demanding) {
            band.is = Band::Is::leaving;
            now_[index].waited = 0;
        } else if (what == "anger" && band.is != Band::Is::hostile && !(band.is == Band::Is::hired && band.whom == player)) {
            band.is = Band::Is::hostile;
            band.whom = player;
        } else if (what == "fight" && band.is == Band::Is::demanding) {
            band.is = Band::Is::hostile;
        }
    }

    // ---- With others ----

    // What somebody gets to know: "demand;object", "hostile;band" and "done;band".
    void tell(const std::string& player, const std::string& text, std::vector<std::function<void()>>& after) {
        after.push_back([this, player, text] {
            if (player.empty()) return hear(text);
            for (const auto& one : network_->players()) {
                if (one.name == player && one.number != network_->number()) network_->send(channel, text, one.number);
            }
        });
    }
    void hear(const std::string& text) {
        const auto all = parts(text, ';');
        if (all.size() != 2) return;
        if (all[0] == "demand") {
            if (const PlacedObject* object = project_->find(guest() ? network_->nameHere(all[1]) : all[1]); object && !interface_->menu()) talk(object->id);
            return;
        }
        const BandKind* kind = kindOf(all[1]);
        if (!kind) return;
        if (all[0] == "hostile") interface_->say(interface_->translate(kind->title) + ": " + interface_->translate("Then we do it the other way"));
        if (all[0] == "done") (void)commands_->run(kind->whenDone, {scene_, project_->player(), 0});
    }
    void inform(double seconds) {
        if ((untilInform_ -= seconds) > 0 || network_->role() != NetworkRole::host || network_->players().size() < 2) return;
        untilInform_ = informsEvery;
        std::string numbers = "bands";
        for (std::size_t i = 0; i < bands_.size(); ++i) {
            const Band& one = bands_[i];
            numbers += ";" + std::to_string(now_[i].number);
            std::ostringstream text;
            text << "is;" << now_[i].number << ';' << one.kind << ';' << static_cast<int>(one.is) << ';' << one.target << ';' << one.whom << ';' << std::lround(one.left / 10) * 10 << ';';
            for (const auto& name : one.members) text << name << '/';
            std::string& last = last_[now_[i].number];
            // Now and then also when nothing changed, for those who came later.
            if (last == text.str() && between(0, 1) > 0.2) continue;
            last = text.str();
            network_->send(channel, last);
        }
        if (numbers != told_ || between(0, 1) < 0.2) network_->send(channel, told_ = numbers);
    }
    [[nodiscard]] std::optional<Band> bandIn(const std::vector<std::string>& all, std::size_t from, const std::string& members) const {
        const auto is = numberIn(all[from + 1]);
        if (!kindOf(all[from]) || !is || *is < 0 || *is > static_cast<int>(Band::Is::leaving)) return std::nullopt;
        return Band{.kind = all[from], .is = static_cast<Band::Is>(static_cast<int>(*is)), .members = parts(members, '/'), .target = all[from + 2], .whom = all[from + 3], .left = numberIn(all[from + 4]).value_or(0)};
    }
    void fromHost(const std::string& text) {
        const auto all = parts(text, ';', true);
        if (all[0] == "is" && all.size() == 8) {
            const int number = static_cast<int>(numberIn(all[1]).value_or(0));
            auto band = bandIn(all, 2, all[7]);
            if (!band) return;
            for (auto& name : band->members) name = network_->nameHere(name);
            if (!band->target.empty()) band->target = network_->nameHere(band->target);
            for (std::size_t i = 0; i < now_.size(); ++i) {
                if (now_[i].number == number) {
                    bands_[i] = std::move(*band);
                    return;
                }
            }
            bands_.push_back(std::move(*band));
            now_.push_back({.number = number});
        } else if (all[0] == "bands") {
            for (std::size_t i = 0; i < now_.size();) {
                if (std::find(all.begin() + 1, all.end(), std::to_string(now_[i].number)) != all.end()) ++i;
                else {
                    bands_.erase(bands_.begin() + static_cast<std::ptrdiff_t>(i));
                    now_.erase(now_.begin() + static_cast<std::ptrdiff_t>(i));
                }
            }
        } else hear(text);
    }
    void fromGuest(int number, const std::string& text) {
        const auto all = parts(text, ';');
        const ObjectId figure = network_->figure(number);
        const PlacedObject* object = all.size() == 2 ? thereIs(all[1]) : nullptr;
        if (!object || figure == 0 || !scene()->has(figure) || away(scene()->placement(figure).position, at(*object)) > talksWithin * 2) return;
        for (const auto& one : network_->players()) {
            if (one.number == number) decided(all[1], all[0], one.name);
        }
    }

    World* world_ = nullptr;
    Physics* physics_ = nullptr;
    Blocks* blocks_ = nullptr;
    Commands* commands_ = nullptr;
    Interface* interface_ = nullptr;
    Gameplay* gameplay_ = nullptr;
    Network* network_ = nullptr;
    Factions* factions_ = nullptr;
    MessageBus* messages_ = nullptr;
    GameParts* parts_ = nullptr;
    Project* project_ = nullptr;
    Subscription heard_;
    std::string scene_;
    std::vector<BandKind> kinds_;
    std::vector<Band> bands_;
    std::vector<Now> now_; // one for each of those. A guest only knows their numbers
    std::map<int, std::string> last_;
    std::string told_;
    std::size_t turn_ = 0;
    int number_ = 0;
    double sinceLook_ = 0, untilInform_ = 0;
    std::mt19937 random_{std::random_device{}()};
};

} // namespace

std::unique_ptr<Module> makeBands() { return std::make_unique<BandsModule>(); }

} // namespace accursed
