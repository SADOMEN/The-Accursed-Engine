// Made by AI
#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <vector>

#include "accursed/commands/commands.hpp"
#include "accursed/creatures/creatures.hpp"
#include "accursed/factions/factions.hpp"
#include "accursed/gameplay/gameplay.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/network/network.hpp"
#include "accursed/people/people.hpp"
#include "accursed/physics/physics.hpp"
#include "accursed/project/game_part.hpp"
#include "accursed/project/project.hpp"
#include "accursed/project/text_file.hpp"
#include "accursed/senses/senses.hpp"
#include "accursed/world/geometry.hpp"
#include "accursed/world/world_module.hpp"

namespace accursed {

namespace {

// ---- Numbers worth changing ----
constexpr double looksEvery = 0.5; // seconds between two looks for somebody to fight
constexpr double givesUp = 1.4;    // times how far they see, before they let somebody go
constexpr double stands = 0.05;    // of the usual speed, while they hit: slowly enough to stay there, and to look at the other
constexpr const char* channel = "factions";

std::vector<std::string> namesIn(const std::string& text) {
    std::vector<std::string> all;
    std::istringstream words(text);
    for (std::string name; std::getline(words, name, ',');) {
        if (name = trimmed(name); !name.empty()) all.push_back(name);
    }
    return all;
}
bool isIn(const std::string& name, const std::vector<std::string>& all) { return std::find(all.begin(), all.end(), name) != all.end(); }

struct FactionKind { // [faction]
    std::string title, file;
    std::vector<std::string> members, attacks; // objects, and other factions
    std::vector<std::string> races;            // of people in villages
    bool people = false;                       // all others of villages belong to it
    double hits = 5, every = 1, reach = 1.2, sees = 16;
    int line = 0;
};
struct FactionsKind { // [factions]
    std::string life = "life", whenHit, whenBeaten = "disappear", file;
    double angryFor = 60;
    bool hitsPeople = true;
    int line = 0;
    bool there = false;
};
struct Own { // what an [object] says itself
    std::optional<double> hits, every, reach;
};

class FactionsModule final : public Module, public Factions, public GamePart {
public:
    ModuleInfo info() const override {
        return {"AI_accursed-factions", {0, 1}, {{"factions", {1, 1}}},
                {{"world", {1, 0}}, {"physics", {1, 0}}, {"commands", {1, 0}}, {"gameplay", {1, 0}}, {"creatures", {1, 2}}, {"network", {1, 3}}, {"people", {1, 6}}, {"senses", {1, 0}}, {"game parts", {1, 2}}}};
    }

    void start(Kernel& kernel) override {
        world_ = &kernel.get<World>();
        physics_ = &kernel.get<Physics>();
        commands_ = &kernel.get<Commands>();
        gameplay_ = &kernel.get<Gameplay>();
        network_ = &kernel.get<Network>();
        people_ = &kernel.get<People>();
        senses_ = &kernel.get<Senses>();
        messages_ = &kernel.messages();
        parts_ = &kernel.get<GameParts>();
        parts_->add(*this);
        people_->useEnemies([this](const Person& person, ObjectId object) -> std::optional<bool> {
            const std::string own = sideOf(person), other = of(object);
            if (other.empty() || own.empty()) return std::nullopt;
            return attacks(own, other);
        });
        // A guest tells the host whom they hurt.
        heard_ = messages_->subscribe<ChannelHeard>([this](const ChannelHeard& message) {
            if (message.channel != channel || network_->role() != NetworkRole::host || !factions_.contains(message.text)) return;
            for (const auto& player : network_->players()) {
                if (player.number == message.from) provokedBy(message.text, player.name);
            }
        });
        commands_->add({"provoke", "provoke: for 'when hit' of an object with a [faction]. All of it is angry with the player for a while", [this](const std::string&, const Doer& doer) {
            const std::string faction = of(doer.object);
            if (faction.empty()) return;
            provokedBy(faction, "");
            if (network_->role() == NetworkRole::guest) network_->send(channel, faction);
        }, [](const std::string& rest) {
            if (!rest.empty()) throw CommandError("'" + rest + "' does not belong here");
        }});
        commands_->addReader([this](const std::string& name, const Doer& doer) -> std::optional<std::string> {
            if (!kind_.there || (name != "faction" && name != "provoked")) return std::nullopt;
            const std::string faction = of(doer.object);
            if (name == "faction") return faction.empty() ? "none" : factions_.at(faction).title;
            const auto angry = players_.find(faction);
            // The host moves those of everybody, and they come for whoever is near.
            return angry != players_.end() && std::any_of(angry->second.begin(), angry->second.end(), [&](const auto& one) { return one.second > time_; }) ? "yes" : "no";
        });
        kernel.provide<Factions>(*this);
    }
    void stop() noexcept override {
        heard_.reset();
        people_->useEnemies({});
        parts_->remove(*this);
        project_ = nullptr;
        forget();
    }

    std::string of(ObjectId object) const override {
        if (!project_ || object == 0) return "";
        if (const auto person = hasPeople_ ? people_->who(object) : std::nullopt) return sideOf(*person);
        for (const auto& one : project_->objects()) {
            if (one.id != object) continue;
            const auto found = belongs_.find(one.data->name);
            return found == belongs_.end() ? "" : found->second;
        }
        return "";
    }
    std::string ofPerson(const Person& person) const override { return sideOf(person); }
    std::string title(const std::string& faction) const override {
        const auto found = factions_.find(faction);
        return found == factions_.end() ? faction : found->second.title;
    }
    bool fighting(ObjectId object) const override {
        const auto found = fighters_.find(object);
        return found != fighters_.end() && found->second.enemy != 0;
    }
    bool attacks(const std::string& faction, const std::string& other) const override {
        const auto found = factions_.find(faction);
        if (found == factions_.end() || faction == other || !factions_.contains(other)) return false;
        if (isIn(other, found->second.attacks)) return true;
        const auto grudge = grudges_.find({faction, other});
        return grudge != grudges_.end() && grudge->second > time_;
    }
    void provoke(const std::string& faction, const std::string& by) override {
        if (faction != by && factions_.contains(faction) && factions_.contains(by)) grudges_[{faction, by}] = time_ + kind_.angryFor;
    }
    void provokedBy(const std::string& faction, const std::string& player) override {
        if (factions_.contains(faction)) players_[faction][player] = time_ + kind_.angryFor;
    }

    // ---- As a part of the game ----

    std::vector<std::string> sections() const override { return {"factions", "faction"}; }
    std::vector<std::string> objectSettings() const override { return {"faction hits", "faction every", "faction reach"}; }

    void load(const GameData& game) override {
        FactionsKind kind;
        std::map<std::string, FactionKind> factions;
        std::map<std::string, std::string> belongs;
        std::map<std::pair<std::string, std::string>, Own> own;
        std::map<std::string, std::string> races;
        std::string ofPeople;
        for (const auto& [scene, section] : game.others) {
            if (section.kind != "factions" && section.kind != "faction") continue;
            const auto wrong = [&section = section](const std::string& problem) { throw ProjectError(section.file, section.line, problem); };
            Fields fields(section);
            const auto number = [&](const std::string& key, double usual, double low, double high) {
                const double value = fields.number(key, usual);
                if (value < low || value > high) wrong("'" + key + "' is out of range");
                return value;
            };
            if (section.kind == "factions") {
                if (kind.there) wrong("There can only be one [factions]");
                kind.there = true;
                kind.life = fields.text("life", kind.life);
                kind.whenHit = fields.text("when hit", "");
                kind.whenBeaten = fields.text("when beaten", kind.whenBeaten);
                kind.angryFor = number("angry for", kind.angryFor, 0, 1e6);
                kind.hitsPeople = fields.yes("hits people", true);
                kind.file = section.file;
                kind.line = section.line;
            } else {
                if (section.name.empty()) wrong("This needs a name, such as [faction undead]");
                if (factions.contains(section.name)) wrong("There are two of these named '" + section.name + "'");
                FactionKind made{.title = fields.text("title", section.name), .file = section.file, .members = namesIn(fields.text("members", "")), .attacks = namesIn(fields.text("attacks", ""))};
                made.people = fields.yes("people", false);
                made.hits = number("hits", made.hits, 0, 1e6);
                made.every = number("every", made.every, 0.1, 1000);
                made.reach = number("reach", made.reach, 0.1, 100);
                made.sees = number("sees", made.sees, 1, 100);
                made.line = section.line;
                if (made.people && !ofPeople.empty()) wrong("The people of villages are in '" + ofPeople + "' already");
                if (made.people) ofPeople = section.name;
                for (const auto& member : made.members) {
                    if (!belongs.emplace(member, section.name).second) wrong("'" + member + "' is in '" + belongs.at(member) + "' already");
                }
                made.races = namesIn(fields.text("races", ""));
                for (const auto& race : made.races) {
                    if (!races.emplace(race, section.name).second) wrong("The race '" + race + "' is in '" + races.at(race) + "' already");
                }
                factions.emplace(section.name, std::move(made));
            }
            fields.finish();
        }
        for (const auto& [name, one] : factions) {
            for (const auto& other : one.attacks) {
                if (!factions.contains(other)) throw ProjectError(one.file, one.line, "There is no [faction " + other + "]");
            }
            for (const auto& race : one.races) {
                if (std::none_of(game.others.begin(), game.others.end(), [&](const auto& other) { return other.section.kind == "race" && other.section.name == race; })) throw ProjectError(one.file, one.line, "There is no [race " + race + "]");
            }
            for (const auto& member : one.members) {
                if (std::none_of(game.scenes.begin(), game.scenes.end(), [&](const auto& scene) { return std::any_of(scene.second.objects.begin(), scene.second.objects.end(), [&](const ObjectData& object) { return object.name == member; }); })) throw ProjectError(one.file, one.line, "There is no [object " + member + "]");
            }
        }
        for (const auto& [name, scene] : game.scenes) {
            for (const auto& object : scene.objects) {
                const Section section = othersOf(object);
                Fields fields(section);
                Own one;
                const auto number = [&](const std::string& key, std::optional<double>& to, double low) {
                    if (!fields.find(key)) return;
                    to = fields.number(key, 0);
                    if (*to < low || *to > 1e6) throw ProjectError(section.file, section.line, "'" + key + "' is out of range");
                };
                number("faction hits", one.hits, 0);
                number("faction every", one.every, 0.1);
                number("faction reach", one.reach, 0.1);
                if (one.hits || one.every || one.reach) own[{name, object.name}] = one;
            }
        }
        if (!factions.empty()) kind.there = true;
        kind_ = std::move(kind);
        factions_ = std::move(factions);
        belongs_ = std::move(belongs);
        own_ = std::move(own);
        ofPeople_ = std::move(ofPeople);
        races_ = std::move(races);
        hasPeople_ = !ofPeople_.empty() || !races_.empty();
    }
    void check(const GameData& /*game*/) override {
        if (!kind_.there) return;
        if (!gameplay_->values().contains(kind_.life)) throw ProjectError(kind_.file.empty() ? "game.txt" : kind_.file, std::max(kind_.line, 1), "[factions] needs a [value " + kind_.life + "]");
        for (const auto* line : {&kind_.whenHit, &kind_.whenBeaten}) {
            if (line->empty()) continue;
            try {
                commands_->check(*line);
            } catch (const CommandError& problem) {
                throw ProjectError(kind_.file, kind_.line, problem.what());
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
        forget();
    }

    void update(double seconds) override {
        if (!project_ || !kind_.there || factions_.empty() || project_->paused()) return;
        time_ += seconds;
        // The host moves everybody.
        const NetworkRole role = network_->role();
        if (role == NetworkRole::guest || role == NetworkRole::joining || !scene()) return;
        for (auto& [id, one] : fighters_) one.rests -= seconds;
        if ((untilLook_ -= seconds) <= 0) {
            untilLook_ = looksEvery;
            look();
        }
        fight();
    }

private:
    struct Someone {
        const PlacedObject* object;
        std::string faction;
        Vec3 at;
        bool person;
    };
    struct FighterNow {
        ObjectId enemy = 0;
        double rests = 0;
        bool led = false; // by this module
    };

    [[nodiscard]] Scene* scene() const { return project_ ? world_->findScene(scene_) : nullptr; }
    void forget() {
        fighters_.clear();
        grudges_.clear();
        players_.clear();
        untilLook_ = 0;
    }
    [[nodiscard]] std::string sideOf(const Person& person) const {
        const auto found = races_.find(person.race);
        return found == races_.end() ? ofPeople_ : found->second;
    }
    static double length(const Vec3& way) { return std::sqrt(geometry::dot(way, way)); }

    // Everybody finds the nearest one to fight. A creature that is after a player who is nearer goes on with that.
    void look() {
        const Scene& now = *scene();
        std::map<ObjectId, std::string> people;
        if (hasPeople_) {
            for (const auto& [object, person] : people_->here()) people[object] = sideOf(person);
        }
        std::vector<Someone> all;
        for (const auto& one : project_->objects()) {
            if (!one.data || !now.has(one.id)) continue;
            const auto someone = people.find(one.id);
            const bool person = someone != people.end();
            const auto found = belongs_.find(one.data->name);
            const std::string side = person ? someone->second : found == belongs_.end() ? "" : found->second;
            if (side.empty()) continue;
            all.push_back({&one, side, now.placement(one.id).position, person});
        }
        const std::vector<ObjectId> players = project_->everyone();
        std::set<ObjectId> there;
        for (const auto& one : all) {
            if (one.person || !one.object->data->npc) continue; // people fight as their job says
            there.insert(one.object->id);
            FighterNow& fighter = fighters_[one.object->id];
            const FactionKind& kind = factions_.at(one.faction);
            std::vector<std::pair<double, ObjectId>> enemies;
            for (const auto& other : all) {
                if (!attacks(one.faction, other.faction)) continue;
                const double far = length(geometry::minus(other.at, one.at));
                if (far <= kind.sees * (other.object->id == fighter.enemy ? givesUp : 1)) enemies.push_back({far, other.object->id});
            }
            std::sort(enemies.begin(), enemies.end());
            double playerAt = std::numeric_limits<double>::infinity();
            if (!enemies.empty() && one.object->data->chases > 0 && comesForPlayers(*one.object)) {
                for (const ObjectId player : players) {
                    if (!now.has(player)) continue;
                    if (const double far = length(geometry::minus(now.placement(player).position, one.at)); far <= one.object->data->chases) playerAt = std::min(playerAt, far);
                }
            }
            const ObjectId before = std::exchange(fighter.enemy, 0);
            for (const auto& [far, enemy] : enemies) {
                if (far >= playerAt) break;
                // One that it fights already does not get away by walking behind it.
                if (senses_->here() && far > kind.reach && enemy != before ? !senses_->perceives(one.object->id, enemy, kind.sees) : !sees(one.object->id, one.at, enemy)) continue;
                fighter.enemy = enemy;
                break;
            }
            if (fighter.enemy == 0 && fighter.led) {
                project_->direct(one.object->id, std::nullopt);
                fighter.led = false;
            }
        }
        std::erase_if(fighters_, [&](const auto& one) { return !there.contains(one.first); });
        std::erase_if(grudges_, [&](const auto& one) { return one.second <= time_; });
    }
    [[nodiscard]] bool comesForPlayers(const PlacedObject& one) const {
        const std::string& when = one.data->chasesWhen.text;
        try {
            return when.empty() || commands_->isSo(when, {scene_, project_->player(), one.id});
        } catch (const std::exception&) {
            return false;
        }
    }
    [[nodiscard]] bool sees(ObjectId one, const Vec3& from, ObjectId other) const {
        const Vec3 way = geometry::minus(scene()->placement(other).position, from);
        const double far = length(way);
        if (far < 0.01) return true;
        const auto hit = physics_->firstHit(scene_, from, geometry::times(way, 1 / far), far, one);
        if (!hit || hit->object == other) return true;
        const PlacedObject* between = objectOf(hit->object); // somebody else does not hide them, but a wall does
        return between && (between->data->npc || between->data->player);
    }

    void fight() {
        struct Blow {
            ObjectId by, to;
        };
        std::vector<Blow> blows; // commands can take away anybody
        const Scene& now = *scene();
        for (auto& [id, fighter] : fighters_) {
            if (fighter.enemy == 0 || !now.has(id)) continue;
            if (!now.has(fighter.enemy)) {
                fighter.enemy = 0;
                untilLook_ = 0;
                continue;
            }
            const Vec3 there = now.placement(fighter.enemy).position, way = geometry::minus(there, now.placement(id).position);
            const Vec3 room = geometry::times(geometry::plus(physics_->body(scene_, id).size, physics_->body(scene_, fighter.enemy).size), 0.5);
            const Vec3 gap{std::max(std::abs(way.x) - room.x, 0.0), std::max(std::abs(way.y) - room.y, 0.0), std::max(std::abs(way.z) - room.z, 0.0)};
            const PlacedObject* object = objectOf(id);
            if (!object) continue;
            const FactionKind& kind = factions_.at(belongs_.at(object->data->name));
            const Own own = ownOf(*object);
            const bool close = length(gap) <= own.reach.value_or(kind.reach);
            project_->direct(id, Errand{.goal = there, .speed = close ? stands : 1.0});
            fighter.led = true;
            if (!close || fighter.rests > 0) continue;
            fighter.rests = own.every.value_or(kind.every);
            blows.push_back({id, fighter.enemy});
        }
        for (const auto& blow : blows) hit(blow.by, blow.to);
    }
    void hit(ObjectId by, ObjectId to) {
        const PlacedObject *one = objectOf(by), *other = objectOf(to);
        if (!one || !other || !scene()->has(by) || !scene()->has(to)) return;
        const std::string mine = belongs_.at(one->data->name), theirs = of(to);
        messages_->publish(ObjectAttacks{one->name, false});
        provoke(theirs, mine);
        const Doer doer{scene_, project_->player(), to};
        if (!kind_.hitsPeople && people_->who(to)) return; // another part of the game does that
        senses_->hurtByOther(to);
        const double life = gameplay_->value(kind_.life, other->name) - ownOf(*one).hits.value_or(factions_.at(mine).hits);
        const std::string name = other->name;
        if (!kind_.whenHit.empty()) (void)commands_->run(kind_.whenHit, doer);
        if (!project_ || !scene() || !scene()->has(to)) return;
        // Whoever wins gets nothing for the player, so 'when least' does not happen.
        if (life <= gameplay_->values().at(kind_.life).least.value_or(0)) (void)commands_->run(kind_.whenBeaten, doer);
        else gameplay_->setValue(kind_.life, life, name);
    }
    [[nodiscard]] const PlacedObject* objectOf(ObjectId id) const {
        const auto& all = project_->objects();
        const auto found = std::find_if(all.begin(), all.end(), [&](const PlacedObject& one) { return one.id == id; });
        return found == all.end() || !found->data ? nullptr : &*found;
    }
    [[nodiscard]] Own ownOf(const PlacedObject& object) const {
        const auto found = own_.find({scene_, object.data->name});
        return found == own_.end() ? Own{} : found->second;
    }

    FactionsKind kind_;
    std::map<std::string, FactionKind> factions_;
    std::map<std::string, std::string> belongs_;               // objects, and their faction
    std::map<std::pair<std::string, std::string>, Own> own_;   // by scene and object
    std::string ofPeople_;                                     // the faction of those who live in villages
    std::map<std::string, std::string> races_;                 // of people, and their faction when it is another one
    bool hasPeople_ = false;
    std::map<ObjectId, FighterNow> fighters_;
    std::map<std::pair<std::string, std::string>, double> grudges_;       // who is angry with whom, and until when
    std::map<std::string, std::map<std::string, double>> players_;        // the same with players
    double time_ = 0, untilLook_ = 0;
    std::string scene_;
    World* world_ = nullptr;
    Physics* physics_ = nullptr;
    Commands* commands_ = nullptr;
    Gameplay* gameplay_ = nullptr;
    Network* network_ = nullptr;
    People* people_ = nullptr;
    Senses* senses_ = nullptr;
    MessageBus* messages_ = nullptr;
    GameParts* parts_ = nullptr;
    Project* project_ = nullptr;
    Subscription heard_;
};

} // namespace

std::unique_ptr<Module> makeFactions() { return std::make_unique<FactionsModule>(); }

} // namespace accursed
