// Made by AI
#include <algorithm>
#include <cmath>
#include <map>
#include <random>
#include <set>

#include "accursed/commands/commands.hpp"
#include "accursed/families/families.hpp"
#include "accursed/gameplay/gameplay.hpp"
#include "accursed/graves/graves.hpp"
#include "accursed/interface/interface.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/looks/looks.hpp"
#include "accursed/network/network.hpp"
#include "accursed/people/people.hpp"
#include "accursed/project/game_part.hpp"
#include "accursed/project/project.hpp"
#include "accursed/project/text_file.hpp"
#include "accursed/world/world_module.hpp"
#include "grave_files.hpp"

namespace accursed {

namespace {

// ---- Numbers worth changing ----
constexpr double looksEvery = 1;      // seconds between two looks at who is gone, sick or turned
constexpr double turnedWithin = 60;   // blocks around a player where those who turned are there
constexpr double hearsWithin = 120;   // blocks at which players hear of it
constexpr double fleesFor = 4;        // seconds after the last monster was near
constexpr double fleePace = 1.5;
constexpr double killerHearts = 25;   // that everybody in the village takes from a player who kills one of them
constexpr int firstTraveler = 100000; // the numbers of those who only visit. Nobody mourns for them
constexpr const char* channel = "graves";

std::vector<std::string> split(const std::string& text, char between, std::size_t most = 1000) {
    std::vector<std::string> all;
    std::size_t from = 0;
    while (all.size() + 1 < most) {
        const auto at = text.find(between, from);
        if (at == std::string::npos) break;
        all.push_back(text.substr(from, at - from));
        from = at + 1;
    }
    all.push_back(text.substr(from));
    return all;
}
std::string partOf(const std::vector<std::string>& all, std::size_t i) { return i < all.size() ? all[i] : ""; }
std::string villageOf(const std::string& person) { return person.substr(0, person.rfind(' ')); }
int numberOf(const std::string& person) { return static_cast<int>(numberIn(person.substr(person.rfind(' ') + 1)).value_or(0)); }
std::string placeText(const BlockPlace& at) { return std::to_string(at.x) + " " + std::to_string(at.y) + " " + std::to_string(at.z); }
std::optional<BlockPlace> placeIn(const std::string& text) {
    const auto at = split(text, ' ');
    if (at.size() != 3) return std::nullopt;
    BlockPlace made;
    int* const to[] = {&made.x, &made.y, &made.z};
    for (std::size_t i = 0; i < 3; ++i) {
        const auto number = numberIn(at[i]);
        if (!number || std::abs(*number) > 1e6) return std::nullopt;
        *to[i] = static_cast<int>(*number);
    }
    return made;
}
double away(const Vec3& a, const Vec3& b) { return std::hypot(a.x - b.x, a.y - b.y, a.z - b.z); }
bool isIn(const std::string& one, const std::vector<std::string>& all) { return std::find(all.begin(), all.end(), one) != all.end(); }

struct Lost {
    Settler who;
    bool turned = false;
    std::optional<BlockPlace> grave;
    std::string object; // the creature that they are now
    std::string lovedBy;
};
struct Mourning {
    double left = 0;
    std::string dead;
};

class GravesModule final : public Module, public Graves, public GamePart, public TalkPart {
public:
    ModuleInfo info() const override {
        return {"AI_accursed-graves", {0, 1}, {{"graves", {1, 0}}},
                {{"world", {1, 0}}, {"blocks", {1, 1}}, {"commands", {1, 0}}, {"interface", {1, 0}}, {"gameplay", {1, 0}}, {"looks", {1, 1}}, {"network", {1, 3}}, {"people", {1, 2}}, {"families", {1, 1}}, {"game parts", {1, 2}}}};
    }

    void start(Kernel& kernel) override {
        world_ = &kernel.get<World>();
        blocks_ = &kernel.get<Blocks>();
        commands_ = &kernel.get<Commands>();
        interface_ = &kernel.get<Interface>();
        gameplay_ = &kernel.get<Gameplay>();
        looks_ = &kernel.get<Looks>();
        network_ = &kernel.get<Network>();
        people_ = &kernel.get<People>();
        families_ = &kernel.get<Families>();
        parts_ = &kernel.get<GameParts>();
        parts_->add(*this);
        people_->addPart(*this);
        heard_ = kernel.messages().subscribe<ChannelHeard>([this](const ChannelHeard& message) {
            if (message.channel == channel && project_ && files_.there) guest() ? fromHost(message.text) : fromGuest(message.from, message.text);
        });
        arrived_ = kernel.messages().subscribe<GuestArrived>([this](const GuestArrived& guest) {
            for (const auto& [key, value] : lines()) network_->send(channel, "set;" + key + ";" + value, guest.number);
        });
        changed_ = kernel.messages().subscribe<BlockChanged>([this](const BlockChanged& change) {
            if (guest() || change.scene != scene_) return;
            for (auto& [id, one] : lost_) {
                if (!one.grave || !(*one.grave == change.place) || isGrave(change.block)) continue;
                one.grave.reset();
                tell("lost/" + id);
            }
        });
        const auto alone = [](const std::string& rest) {
            if (!rest.empty()) throw CommandError("'" + rest + "' does not belong here");
        };
        commands_->add({"perish", "perish: a villager without life dies for good and gets a grave. For 'when least'. Does nothing for others", [this](const std::string&, const Doer& doer) {
            if (ready()) perish(doer);
        }, alone});
        commands_->add({"infect", "infect: the villager who is used or hurt gets the [sickness]", [this](const std::string&, const Doer& doer) {
            const auto person = ready() ? people_->who(doer.object) : std::nullopt;
            if (person) infect(person->id);
        }, alone});
        commands_->add({"read grave", "read grave: for 'when used' of a gravestone. Shows who rests there", [this](const std::string&, const Doer& doer) {
            if (files_.there && project_ && doer.at) readGrave(blockAt(*doer.at));
        }, alone});
        commands_->add({"heal turned", "heal turned: for 'when used' of a creature that was a villager, with the items of 'turned needs'", [this](const std::string&, const Doer& doer) {
            if (files_.there && project_) healTurned(doer.object);
        }, alone});
        commands_->addReader([this](const std::string& name, const Doer& doer) -> std::optional<std::string> {
            if (!files_.there || name != "sick") return std::nullopt;
            const auto person = people_->who(doer.object);
            return person && sick_.contains(person->id) ? "yes" : "no";
        });
        kernel.provide<Graves>(*this);
    }
    void stop() noexcept override {
        heard_.reset();
        arrived_.reset();
        changed_.reset();
        people_->removePart(*this);
        parts_->remove(*this);
        files_ = {};
        project_ = nullptr;
        forget();
    }

    // ---- The contract ----

    std::optional<Departed> departed(const std::string& person) const override {
        const auto found = lost_.find(person);
        if (found == lost_.end()) return std::nullopt;
        const Lost& one = found->second;
        return Departed{person, fullName(one), one.who.age, one.turned, one.grave};
    }
    bool isSick(const std::string& person) const override { return sick_.contains(person); }

    void infect(const std::string& id) override {
        const auto person = people_->person(id);
        // Children stay healthy.
        if (!ready() || !files_.sickness.there || !person || person->age < 18 || sick_.contains(id)) return;
        sick_[id] = files_.sickness.lasts;
        tell("sick/" + id);
        announce(person->first + " " + interface_->translate("is sick"), Vec3{static_cast<double>(person->home.x), 0, static_cast<double>(person->home.z)});
    }
    void cure(const std::string& id) override {
        if (guest() || sick_.erase(id) == 0) return;
        tell("sick/" + id);
    }
    void die(const std::string& id) override {
        const auto person = people_->person(id);
        if (!ready() || !person) return;
        const ObjectId object = objectOf(id);
        leave(*person, object != 0 ? scene()->placement(object).position : middle(person->home), false);
    }
    bool bringBack(const std::string& id, bool sick) override {
        const auto found = lost_.find(id);
        if (!ready() || found == lost_.end() || !people_->village(villageOf(id))) return false;
        const Lost one = found->second;
        lost_.erase(found);
        tell("lost/" + id);
        std::optional<Vec3> from; // where they are among the living again
        if (one.grave) from = Vec3{static_cast<double>(one.grave->x), static_cast<double>(one.grave->y), static_cast<double>(one.grave->z)};
        if (const PlacedObject* placed = one.object.empty() ? nullptr : project_->find(one.object)) {
            from = scene()->placement(placed->id).position;
            from->y -= placed->data->body ? placed->data->body->size.y / 2 : 0;
            (void)commands_->run("disappear", {scene_, project_->player(), placed->id});
        }
        if (one.grave && isGrave(blocks_->find(scene_)->at(*one.grave))) blocks_->setBlock(scene_, *one.grave, air);
        welcome(id, one);
        if (from) people_->appear(id, *from);
        for (const auto& [mourner, mourning] : std::map(mourning_)) {
            if (mourning.dead == one.who.first) mourning_.erase(mourner);
        }
        if (sick && files_.sickness.there) {
            sick_[id] = files_.sickness.lasts;
            tell("sick/" + id);
        }
        announce(fullName(one) + " " + interface_->translate("is back among the living"), from.value_or(middle(one.who.bed)));
        return true;
    }

    // ---- Taking part in talking ----

    std::optional<Answer> given(const Person& person, const std::string&, const std::string& item) override {
        if (!files_.there || !sick_.contains(person.id) || !isOneOf(item, files_.sickness.cures)) return std::nullopt;
        cure(person.id);
        return Answer{pick(files_.sickness.thanks), true};
    }
    std::optional<Answer> asked(const Person&, const std::string&, const std::string&) override { return std::nullopt; }
    std::vector<std::string> greets(const Person& person, const std::string&) override {
        if (!files_.there) return {};
        if (sick_.contains(person.id)) return files_.sickness.says;
        const auto mourns = mourning_.find(person.id);
        if (mourns == mourning_.end()) return {};
        std::vector<std::string> all = files_.graves.mourns;
        for (auto& one : all) {
            for (auto at = one.find("<dead>"); at != std::string::npos; at = one.find("<dead>")) one.replace(at, 6, mourns->second.dead);
        }
        return all;
    }
    std::vector<Choice> choices(const Person&) override { return {}; }
    std::string about(const Person& person) override { return sick_.contains(person.id) ? interface_->translate("Sick") : ""; }

    // ---- As a part of the game ----

    std::vector<std::string> sections() const override { return {"graves", "sickness"}; }
    void load(const GameData& game) override { files_ = readGraves(game); }
    void check(const GameData& game) override {
        if (!files_.there) return;
        const GraveKind& graves = files_.graves;
        const SicknessKind& sickness = files_.sickness;
        const auto item = [&](const std::vector<std::string>& names, const std::string& file, int line) {
            for (const auto& name : names) {
                if (!gameplay_->items().contains(name)) throw ProjectError(file, line, "There is no [item " + name + "]");
            }
        };
        const auto object = [&](const std::string& name, const std::string& file, int line) {
            const bool known = std::any_of(game.scenes.begin(), game.scenes.end(), [&](const auto& scene) {
                return std::any_of(scene.second.objects.begin(), scene.second.objects.end(), [&](const ObjectData& one) { return one.name == name; });
            });
            if (!known) throw ProjectError(file, line, "There is no [object " + name + "]");
        };
        if (!graves.monstersDo.empty()) {
            try {
                commands_->check(graves.monstersDo);
            } catch (const std::exception& problem) {
                throw ProjectError(graves.file, graves.line, problem.what());
            }
        }
        if (!gameplay_->values().contains(graves.life)) throw ProjectError(graves.file, graves.line, "There is no [value " + graves.life + "]");
        for (const auto& name : graves.monsters) object(name, graves.file, graves.line);
        item(graves.revives, graves.file, graves.line);
        item(graves.revivesSick, graves.file, graves.line);
        if (!sickness.there) return;
        for (const auto& name : sickness.from) object(name, sickness.file, sickness.line);
        if (!sickness.turnsInto.empty()) object(sickness.turnsInto, sickness.file, sickness.line);
        item(sickness.cures, sickness.file, sickness.line);
        item(sickness.curesTurned, sickness.file, sickness.line);
        const auto all = looks_->choices();
        for (const auto& [look, title] : sickness.looks) {
            const auto found = std::find_if(all.begin(), all.end(), [&wanted = look](const auto& one) { return one.first == wanted; });
            if (found == all.end()) throw ProjectError(sickness.file, sickness.line, "There is no [look " + look + "]");
            if (!isIn(title, found->second)) throw ProjectError(sickness.file, sickness.line, "'" + look + "' has no choice named '" + title + "'");
        }
    }
    void enter(Project& project, const RunningScene& scene) override {
        project_ = &project;
        scene_ = scene.name;
        forget();
    }
    void leave() override {
        forget();
        project_ = nullptr;
        scene_.clear();
    }
    void save(SaveData& to) const override {
        if (guest()) return;
        for (const auto& [key, value] : lines()) to["graves"][key] = value;
    }
    void restore(const SaveData& from) override {
        forget();
        const auto found = from.find("graves");
        if (found == from.end()) return;
        for (const auto& [key, value] : found->second) read(key, value);
    }

    void tick(double seconds) override {
        if (!files_.there || !project_ || scene_.empty() || !scene() || !blocks_->find(scene_)) return;
        showSick();
        if (project_->paused()) return;
        if (!guest()) {
            for (auto& [id, left] : sick_) left -= seconds;
            for (auto& [id, one] : mourning_) one.left -= seconds;
            std::erase_if(mourning_, [](const auto& one) { return one.second.left <= 0; });
            danger(seconds);
        }
        if ((untilLook_ -= seconds) > 0) return;
        untilLook_ = looksEvery;
        for (const auto& [id, one] : lost_) {
            people_->setGone(id, true);
            families_->setGone(id, true);
        }
        if (guest()) return;
        for (const auto& [id, left] : std::map(sick_)) {
            if (left <= 0) turn(id);
        }
        showTurned();
        heal();
    }

private:
    [[nodiscard]] bool guest() const { return network_->role() == NetworkRole::guest; }
    [[nodiscard]] bool ready() const { return files_.there && project_ && !guest() && scene(); }
    [[nodiscard]] const Scene* scene() const { return world_->findScene(scene_); }
    [[nodiscard]] static Vec3 middle(const BlockPlace& at) { return {static_cast<double>(at.x), at.y + 0.5, static_cast<double>(at.z)}; }
    [[nodiscard]] static std::string fullName(const Lost& one) { return one.who.first + (one.who.family.empty() ? "" : " " + one.who.family); }
    std::string pick(const std::vector<std::string>& all) { return all.empty() ? "" : all[std::uniform_int_distribution<std::size_t>(0, all.size() - 1)(random_)]; }
    double roll() { return std::uniform_real_distribution<double>(0, 1)(random_); }

    void forget() {
        lost_.clear();
        sick_.clear();
        mourning_.clear();
        shown_.clear();
        changedLooks_.clear();
        dangers_.clear();
        untilLook_ = 0;
    }
    [[nodiscard]] bool isGrave(BlockId block) const {
        const BlockGrid* grid = blocks_->find(scene_);
        return grid && block != air && grid->kinds().kind(block).name == files_.graves.block;
    }
    [[nodiscard]] ObjectId objectOf(const std::string& person) const {
        for (const auto& [object, one] : people_->here()) {
            if (one.id == person && scene()->has(object)) return object;
        }
        return 0;
    }
    [[nodiscard]] std::string titleOf(const std::string& item) const {
        const auto kind = gameplay_->items().find(item);
        return kind == gameplay_->items().end() ? item : interface_->translate(kind->second.title);
    }
    [[nodiscard]] bool isOneOf(const std::string& item, const std::vector<std::string>& names) const {
        const auto kind = gameplay_->items().find(item);
        if (kind == gameplay_->items().end()) return false;
        return std::any_of(names.begin(), names.end(), [&](const std::string& name) { return name == item || isIn(name, kind->second.counts); });
    }

    // ---- Dying ----

    void perish(const Doer& doer) {
        const PlacedObject* placed = nullptr;
        for (const auto& one : project_->objects()) {
            if (one.id == doer.object) placed = &one;
        }
        if (!placed || !scene()->has(doer.object)) return;
        const Vec3 at = scene()->placement(doer.object).position;
        // Somebody who had turned finds rest now.
        for (auto& [id, one] : lost_) {
            if (!one.turned || one.object != placed->name) continue;
            one.turned = false;
            one.object.clear();
            one.grave = dig(at);
            tell("lost/" + id);
            announce(fullName(one) + " " + interface_->translate("rests now"), at);
            return;
        }
        const auto person = people_->who(doer.object);
        if (!person) return;
        if (!byMonster_ && doer.player == project_->player()) {
            if (const auto village = people_->village(villageOf(person->id))) {
                for (const auto& one : village->people) people_->addHearts(one.id, -killerHearts);
            }
        }
        leave(*person, at, false);
    }

    // A person goes from the village, into a grave or as a creature.
    void leave(const Person& person, const Vec3& at, bool turned) {
        Lost one{.who = {.bed = person.home, .job = person.job, .first = person.first, .family = person.family, .personality = person.personality, .looks = person.looks, .woman = person.woman, .age = person.age, .startAge = person.startAge}, .turned = turned, .grave = {}, .object = {}, .lovedBy = {}};
        const bool visits = numberOf(person.id) >= firstTraveler;
        const Relatives own = families_->of(person.id);
        std::vector<std::string> close = own.parents;
        close.insert(close.end(), own.children.begin(), own.children.end());
        if (!own.partner.empty()) close.push_back(own.partner);
        for (const auto& id : close) {
            const auto who = people_->person(id);
            const std::string name = who ? who->first : id.starts_with("@") ? (id.size() > 1 ? id.substr(1) : interface_->translate("the host")) : "";
            if (!name.empty()) one.lovedBy += (one.lovedBy.empty() ? "" : ", ") + name;
        }
        if (!turned) one.grave = dig(at);
        sick_.erase(person.id);
        tell("sick/" + person.id);
        mourning_.erase(person.id);
        lost_[person.id] = one;
        families_->setGone(person.id, true);
        people_->setGone(person.id, true);
        tell("lost/" + person.id);
        announce(fullName(one) + " " + interface_->translate(turned ? "is not human any more" : "is dead"), at);
        if (visits) return;
        people_->cheer(villageOf(person.id), -files_.graves.villageGrief);
        for (const auto& id : close) {
            if (!people_->person(id)) continue;
            people_->cheerOne(id, -files_.graves.grief);
            mourning_[id] = {files_.graves.mournsFor, person.first};
        }
    }

    // The stone stands on the ground, as close as there is room.
    std::optional<BlockPlace> dig(const Vec3& at) {
        const BlockGrid& grid = *blocks_->find(scene_);
        const auto stone = files_.graves.block.empty() ? std::nullopt : grid.kinds().find(files_.graves.block);
        if (!stone) return std::nullopt;
        const BlockPlace from = blockAt(at);
        for (int reach = 0; reach <= 4; ++reach) {
            for (int dx = -reach; dx <= reach; ++dx) {
                for (int dz = grid.flat() ? 0 : -reach; dz <= (grid.flat() ? 0 : reach); ++dz) {
                    if (std::max(std::abs(dx), std::abs(dz)) != reach) continue;
                    for (int dy = 2; dy >= -6; --dy) {
                        const BlockPlace place{from.x + dx, from.y + dy, from.z + dz};
                        const BlockId below = grid.at({place.x, place.y - 1, place.z});
                        if (grid.at(place) != air || below == air || !grid.kinds().kind(below).solid || isGrave(below)) continue;
                        blocks_->setBlock(scene_, place, *stone);
                        return place;
                    }
                }
            }
        }
        return std::nullopt;
    }

    void welcome(const std::string& id, const Lost& one) {
        people_->setGone(id, false);
        families_->setGone(id, false);
        people_->settleIn(villageOf(id), numberOf(id), one.who);
    }

    // ---- Sickness ----

    void turn(const std::string& id) {
        const auto person = people_->person(id);
        if (!person) return; // when their village is known again
        if (files_.sickness.turnsInto.empty()) return die(id);
        const ObjectId object = objectOf(id);
        if (object == 0) return; // not while nobody can see it
        const Vec3 at = scene()->placement(object).position;
        leave(*person, at, true);
        appear(lost_.at(id), at);
        tell("lost/" + id);
    }
    void appear(Lost& one, const Vec3& at) {
        const ObjectId made = project_->make(files_.sickness.turnsInto, &at);
        for (const auto& placed : project_->objects()) {
            if (placed.id == made) one.object = placed.name;
        }
    }
    // They wait around the place where they lived.
    void showTurned() {
        const std::vector<ObjectId> players = project_->everyone();
        for (auto& [id, one] : lost_) {
            if (!one.turned || (!one.object.empty() && project_->find(one.object))) continue;
            const Vec3 home = middle(one.who.bed);
            const bool near = std::any_of(players.begin(), players.end(), [&](ObjectId player) { return scene()->has(player) && std::hypot(scene()->placement(player).position.x - home.x, scene()->placement(player).position.z - home.z) < turnedWithin; });
            if (!near) continue;
            BlockPlace out = one.who.bed;
            out.x += 6;
            out.y = blocks_->find(scene_)->landscape().surface(out.x, out.z) + 1;
            appear(one, middle(out));
        }
    }
    // On each computer: those who turned still look like themselves, but sick.
    void showChanged() {
        std::set<ObjectId> now;
        for (const auto& [id, one] : lost_) {
            const PlacedObject* placed = one.turned && !one.object.empty() ? project_->find(guest() ? network_->nameHere(one.object) : one.object) : nullptr;
            if (!placed || !scene()->has(placed->id)) continue;
            now.insert(placed->id);
            if (!changedLooks_.contains(placed->id)) looks_->dress(placed->id, sickLooks(one.who.looks));
        }
        changedLooks_ = std::move(now);
    }
    [[nodiscard]] std::string sickLooks(const std::string& own) const {
        std::map<std::string, std::string> all;
        for (const auto& one : split(own, ';')) {
            if (const auto is = one.find('='); is != std::string::npos) all[one.substr(0, is)] = one.substr(is + 1);
        }
        for (const auto& [look, title] : files_.sickness.looks) all[look] = title;
        std::string line;
        for (const auto& [look, title] : all) line += (line.empty() ? "" : ";") + look + "=" + title;
        return line;
    }
    // On each computer: the skin of the sick, and their own when they are well again.
    void showSick() {
        if (!files_.sickness.there || files_.sickness.looks.empty()) return;
        showChanged();
        std::set<ObjectId> now;
        for (const auto& [object, person] : people_->here()) {
            const bool sick = sick_.contains(person.id);
            if (sick) now.insert(object);
            if (sick == shown_.contains(object)) continue;
            looks_->dress(object, sick ? sickLooks(person.shown) : person.shown);
        }
        shown_ = std::move(now);
    }
    void healTurned(ObjectId object) {
        const PlacedObject* placed = nullptr;
        for (const auto& one : project_->objects()) {
            if (one.id == object) placed = &one;
        }
        const auto& needs = files_.sickness.curesTurned;
        if (!placed || needs.empty()) return;
        for (const auto& item : needs) {
            if (gameplay_->countOf(item) > 0) continue;
            return interface_->say(interface_->translate("This was somebody once. It needs") + " " + titleOf(item));
        }
        if (guest()) return network_->send(channel, "heal;" + network_->nameThere(placed->name));
        if (heals(placed->name)) pay("heal");
    }
    bool heals(const std::string& object) {
        for (const auto& [id, one] : lost_) {
            if (one.turned && one.object == object) return bringBack(std::string(id), false);
        }
        return false;
    }
    // What it took, on the computer of the player who did it.
    void pay(const std::string& what) {
        if (what == "heal") {
            for (const auto& item : files_.sickness.curesTurned) (void)gameplay_->take(item, 1);
        } else if (gameplay_->items().contains(what)) (void)gameplay_->take(what, 1);
    }

    // ---- Monsters ----

    struct Danger {
        double rests = 0, flees = 0;
        Vec3 from;
        bool led = false;
    };
    void danger(double seconds) {
        const GraveKind& kind = files_.graves;
        if (kind.monstersDo.empty()) return;
        struct Monster {
            Vec3 at;
            std::string name;
            ObjectId id;
        };
        std::vector<Monster> monsters;
        for (const auto& one : project_->objects()) {
            if (!one.data || !one.data->npc || !scene()->has(one.id)) continue;
            if (kind.monsters.empty() ? one.data->chases <= 0 : !isIn(one.data->name, kind.monsters)) continue;
            monsters.push_back({scene()->placement(one.id).position, one.data->name, one.id});
        }
        if (monsters.empty() && dangers_.empty()) return;
        std::set<std::string> there;
        for (const auto& [object, person] : people_->here()) {
            if (person.age < 18 || !scene()->has(object)) continue;
            there.insert(person.id);
            const Vec3 at = scene()->placement(object).position;
            const Monster* nearest = nullptr;
            double least = std::max(kind.flees, kind.monstersReach);
            for (const auto& one : monsters) {
                if (const double far = away(at, one.at); far <= least && people_->isEnemy(person, one.id).value_or(true)) {
                    least = far;
                    nearest = &one;
                }
            }
            if (!nearest && !dangers_.contains(person.id)) continue;
            Danger& now = dangers_[person.id];
            now.rests -= seconds;
            now.flees -= seconds;
            if (nearest && least <= kind.flees) {
                now.flees = fleesFor;
                now.from = nearest->at;
            }
            if (!people_->fights(person.id) && person.order != "stay") {
                if (now.flees > 0) {
                    const double x = at.x - now.from.x, z = at.z - now.from.z, far = std::max(std::hypot(x, z), 0.1);
                    project_->direct(object, Errand{.goal = Vec3{at.x + x / far * 6, at.y, at.z + z / far * 6}, .speed = fleePace});
                    now.led = true;
                } else if (now.led) {
                    project_->direct(object, std::nullopt);
                    now.led = false;
                }
            }
            if (!nearest || least > kind.monstersReach || now.rests > 0) continue;
            now.rests = kind.monstersEvery;
            const bool bites = isIn(nearest->name, files_.sickness.from) && roll() < files_.sickness.chance;
            byMonster_ = true;
            (void)commands_->run(kind.monstersDo, {scene_, project_->player(), object});
            byMonster_ = false;
            if (bites) infect(person.id);
        }
        std::erase_if(dangers_, [&](const auto& one) { return !there.contains(one.first) || (one.second.flees <= 0 && one.second.rests <= 0); });
    }
    // Wounds of villagers close with time.
    void heal() {
        const GraveKind& kind = files_.graves;
        if (kind.heals <= 0) return;
        std::map<ObjectId, double> now;
        for (const auto& [object, person] : people_->here()) {
            for (const auto& placed : project_->objects()) {
                if (placed.id != object) continue;
                const double life = gameplay_->value(kind.life, placed.name);
                const auto before = full_.find(object);
                const double most = before == full_.end() ? life : std::max(before->second, life);
                now[object] = most;
                if (life > 0 && life < most) gameplay_->putValue(kind.life, std::min(life + kind.heals * looksEvery, most), placed.name);
            }
        }
        full_ = std::move(now);
    }

    // ---- Graves ----

    void readGrave(const BlockPlace& at) {
        for (const auto& [id, one] : lost_) {
            if (!one.grave || !(*one.grave == at)) continue;
            const auto t = [this](const std::string& text) { return interface_->translate(text); };
            MenuData menu{.title = fullName(one), .text = t("Age") + ": " + std::to_string(one.who.age), .choices = {}};
            if (!one.lovedBy.empty()) menu.text += "\n" + t("Loved by") + " " + one.lovedBy;
            for (const auto* items : {&files_.graves.revives, &files_.graves.revivesSick}) {
                for (const auto& item : *items) {
                    if (gameplay_->count(item) <= 0) continue;
                    menu.choices.push_back({t("Bring back with") + " " + titleOf(item), [this, who = id, item] {
                        if (guest()) network_->send(channel, "revive;" + who + ";" + item);
                        else if (revives(who, item)) pay(item);
                    }});
                }
            }
            menu.choices.push_back({t("Leave"), {}});
            return interface_->open(std::move(menu));
        }
        interface_->say(interface_->translate("The writing cannot be read any more"));
    }
    bool revives(const std::string& id, const std::string& item) {
        const auto found = lost_.find(id);
        if (found == lost_.end() || found->second.turned) return false;
        const bool healthy = isIn(item, files_.graves.revives);
        if (!healthy && !isIn(item, files_.graves.revivesSick)) return false;
        return bringBack(id, !healthy);
    }

    // ---- As text, for saved games and other computers ----

    [[nodiscard]] std::map<std::string, std::string> lines() const {
        std::map<std::string, std::string> all;
        for (const auto& [id, left] : sick_) all["sick/" + id] = std::to_string(static_cast<int>(std::ceil(left)));
        for (const auto& [id, one] : mourning_) all["mourns/" + id] = std::to_string(static_cast<int>(std::ceil(one.left))) + "^" + one.dead;
        for (const auto& [id, one] : lost_) {
            std::string looks = one.who.looks;
            std::replace(looks.begin(), looks.end(), ';', '~');
            all["lost/" + id] = one.who.first + "^" + one.who.family + "^" + one.who.personality + "^" + (one.who.woman ? "woman" : "man") + "^" + std::to_string(one.who.age) + " " + std::to_string(one.who.startAge) + "^" + one.who.job + "^" + placeText(one.who.bed) + "^" + (one.turned ? "turned" : "") + "^" + (one.grave ? placeText(*one.grave) : "") + "^" + one.object + "^" + one.lovedBy + "^" + looks;
        }
        return all;
    }
    void read(const std::string& key, const std::string& value) {
        const auto slash = key.find('/');
        if (slash == std::string::npos) return;
        const std::string what = key.substr(0, slash), id = key.substr(slash + 1);
        const auto parts = split(value, '^');
        if (what == "sick") {
            if (value.empty()) sick_.erase(id);
            else sick_[id] = std::clamp(numberIn(value).value_or(0), 0.0, 1e6);
        } else if (what == "mourns" && parts.size() == 2) {
            mourning_[id] = {std::clamp(numberIn(parts[0]).value_or(0), 0.0, 1e6), parts[1]};
        } else if (what == "lost" && value.empty()) {
            const auto found = lost_.find(id);
            if (found == lost_.end()) return;
            const Lost one = found->second;
            lost_.erase(found);
            welcome(id, one);
        } else if (what == "lost" && parts.size() == 12) {
            const auto bed = placeIn(parts[6]);
            if (!bed) return;
            const auto years = split(parts[4], ' '); // when they died, and at first
            Lost one{.who = {.bed = *bed, .job = people_->isJob(parts[5]) ? parts[5] : "", .first = parts[0], .family = parts[1], .personality = parts[2], .looks = parts[11], .woman = parts[3] == "woman", .age = static_cast<int>(std::clamp(numberIn(years[0]).value_or(30), 0.0, 200.0)), .startAge = static_cast<int>(std::clamp(years.size() > 1 ? numberIn(years[1]).value_or(-1) : -1, -1.0, 200.0))}, .turned = parts[7] == "turned", .grave = placeIn(parts[8]), .object = parts[9], .lovedBy = parts[10]};
            std::replace(one.who.looks.begin(), one.who.looks.end(), '~', ';');
            lost_[id] = std::move(one);
            people_->setGone(id, true);
            families_->setGone(id, true);
        }
    }
    // The host tells: "set;key;value", with an empty value for what is over, "pay;item" and "said;text".
    // Guests ask: "revive;person;item" and "heal;object".
    void tell(const std::string& key) {
        if (network_->role() != NetworkRole::host) return;
        const auto all = lines();
        const auto found = all.find(key);
        network_->send(channel, "set;" + key + ";" + (found == all.end() ? "" : found->second));
    }
    void fromHost(const std::string& text) {
        const auto parts = split(text, ';', 3);
        if (parts.front() == "set" && parts.size() == 3) read(parts[1], parts[2]);
        else if (parts.front() == "said") interface_->say(text.substr(5));
        else if (parts.front() == "pay") pay(partOf(parts, 1));
    }
    void fromGuest(int number, const std::string& text) {
        const auto parts = split(text, ';', 3);
        if (parts.front() == "revive" && parts.size() == 3 && revives(parts[1], parts[2])) network_->send(channel, "pay;" + parts[2], number);
        else if (parts.front() == "heal" && heals(partOf(parts, 1))) network_->send(channel, "pay;heal", number);
    }
    // To everybody who is near enough.
    void announce(const std::string& text, const Vec3& at) {
        const auto near = [&](ObjectId figure) {
            if (figure == 0 || !scene() || !scene()->has(figure)) return false;
            const Vec3 place = scene()->placement(figure).position;
            return std::hypot(place.x - at.x, place.z - at.z) <= hearsWithin;
        };
        if (near(project_->player())) interface_->say(text);
        if (network_->role() != NetworkRole::host) return;
        for (const auto& one : network_->players()) {
            if (one.number != network_->number() && near(network_->figure(one.number))) network_->send(channel, "said;" + text, one.number);
        }
    }

    World* world_ = nullptr;
    Blocks* blocks_ = nullptr;
    Commands* commands_ = nullptr;
    Interface* interface_ = nullptr;
    Gameplay* gameplay_ = nullptr;
    Looks* looks_ = nullptr;
    Network* network_ = nullptr;
    People* people_ = nullptr;
    Families* families_ = nullptr;
    GameParts* parts_ = nullptr;
    Project* project_ = nullptr;
    Subscription heard_, arrived_, changed_;
    GraveFiles files_;
    std::string scene_;
    std::map<std::string, Lost> lost_;
    std::map<std::string, double> sick_; // seconds until they turn
    std::map<std::string, Mourning> mourning_;
    std::map<std::string, Danger> dangers_;
    std::map<ObjectId, double> full_;    // the most life that each of them had
    std::set<ObjectId> shown_;           // who looks sick now
    std::set<ObjectId> changedLooks_;    // the same with those who turned
    double untilLook_ = 0;
    bool byMonster_ = false;
    std::mt19937 random_{std::random_device{}()};
};

} // namespace

std::unique_ptr<Module> makeGraves() { return std::make_unique<GravesModule>(); }

} // namespace accursed
