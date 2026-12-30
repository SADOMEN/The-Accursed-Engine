// Made by AI
#include <algorithm>
#include <cmath>
#include <map>

#include "accursed/building/building.hpp"
#include "accursed/commands/commands.hpp"
#include "accursed/errands/errands.hpp"
#include "accursed/gameplay/gameplay.hpp"
#include "accursed/interface/interface.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/names/names.hpp"
#include "accursed/people/people.hpp"
#include "accursed/project/game_part.hpp"
#include "accursed/project/project.hpp"
#include "accursed/project/text_file.hpp"
#include "accursed/world/world_module.hpp"
#include "errand_files.hpp"

namespace accursed {

namespace {

// ---- Numbers worth changing ----
constexpr double looksEvery = 0.5;   // seconds between two looks at where the player is
constexpr double thereWithin = 30;   // blocks at which a place counts as seen
constexpr double foundWithin = 4;    // the same for something lost
constexpr double appearsWithin = 55; // blocks at which something lost is put there
constexpr double strays = 45;        // blocks that it can have walked
constexpr std::size_t nearestPlaces = 4; // one of these is picked for 'visits'

std::vector<std::string> split(const std::string& text, char between) {
    std::vector<std::string> all;
    std::size_t from = 0;
    for (auto at = text.find(between); at != std::string::npos; at = text.find(between, from)) {
        all.push_back(text.substr(from, at - from));
        from = at + 1;
    }
    all.push_back(text.substr(from));
    return all;
}
std::string replaced(std::string text, const std::string& what, const std::string& with) {
    for (auto at = text.find(what); at != std::string::npos; at = text.find(what, at + with.size())) text.replace(at, what.size(), with);
    return text;
}
std::string villageOf(const std::string& person) { return person.substr(0, person.rfind(' ')); }
// From 0 to 1, and always the same for the same text.
double chanceOf(const std::string& text) {
    std::uint32_t mixed = 2166136261u;
    for (const char letter : text) mixed = (mixed ^ static_cast<unsigned char>(letter)) * 16777619u;
    mixed ^= mixed >> 15;
    mixed *= 0x2c1b3c6du;
    mixed ^= mixed >> 13;
    return mixed / 4294967296.0;
}
template <typename List> const auto& oneOf(const List& all, const std::string& by) { return all[std::min(static_cast<std::size_t>(chanceOf(by) * static_cast<double>(all.size())), all.size() - 1)]; }
double across(const Vec3& a, const BlockPlace& b) { return std::hypot(a.x - b.x, a.z - b.z); }

class ErrandsModule final : public Module, public Errands, public GamePart, public TalkPart {
public:
    ModuleInfo info() const override {
        return {"AI_accursed-errands", {0, 1}, {{"errands", {1, 0}}},
                {{"world", {1, 0}}, {"blocks", {1, 1}}, {"world building", {2, 8}}, {"commands", {1, 0}}, {"interface", {1, 0}}, {"gameplay", {1, 0}}, {"names", {1, 3}}, {"people", {1, 3}}, {"game parts", {1, 2}}}};
    }

    void start(Kernel& kernel) override {
        world_ = &kernel.get<World>();
        blocks_ = &kernel.get<Blocks>();
        building_ = &kernel.get<WorldBuilding>();
        commands_ = &kernel.get<Commands>();
        interface_ = &kernel.get<Interface>();
        gameplay_ = &kernel.get<Gameplay>();
        people_ = &kernel.get<People>();
        objectNames_ = &kernel.get<Names>();
        parts_ = &kernel.get<GameParts>();
        parts_->add(*this);
        people_->addPart(*this);
        const auto alone = [](const std::string& rest) {
            if (!rest.empty()) throw CommandError("'" + rest + "' does not belong here");
        };
        commands_->add({"errands", "errands: shows what the player promised to people", [this](const std::string&, const Doer&) {
            if (files_.there && project_) openList();
        }, alone});
        commands_->add({"count beaten", "count beaten: this object counts for errands that ask to hunt it. For 'when least'", [this](const std::string&, const Doer& doer) {
            if (!project_ || !files_.there) return;
            for (const auto& one : project_->objects()) {
                if (one.id == doer.object && doer.object != 0) return beaten(one.data->name);
            }
        }, alone});
        commands_->addReader([this](const std::string& name, const Doer&) -> std::optional<std::string> {
            if (!files_.there || (name != "errand" && name != "errands open")) return std::nullopt;
            if (name == "errands open") return std::to_string(open_.size());
            const auto found = open_.find(shown_);
            return found == open_.end() ? "" : about(found->second) + wayTo(found->second);
        });
        kernel.provide<Errands>(*this);
    }
    void stop() noexcept override {
        people_->removePart(*this);
        parts_->remove(*this);
        files_ = {};
        project_ = nullptr;
        forget();
    }

    // ---- The contract ----

    std::vector<Favor> open() const override {
        std::vector<Favor> all;
        for (const auto& [id, one] : open_) all.push_back(one);
        return all;
    }

    // The same person has the same wish until time goes on, and it is worked out once.
    Favor wish(const std::string& id) override {
        const long long round = static_cast<long long>(time_ / files_.every);
        const auto person = people_->person(id);
        const auto rests = rested_.find(id);
        if (!files_.there || !project_ || !person || person->age < 18 || open_.contains(id) || (rests != rested_.end() && rests->second >= round)) return {};
        if (const auto known = wishes_.find(id); known != wishes_.end() && known->second.first == round) return known->second.second;
        Favor made = madeUp(*person, id + "/" + std::to_string(round));
        wishes_[id] = {round, made};
        return made;
    }

    bool promise(const std::string& id) override {
        Favor made = wish(id);
        const ErrandKind* kind = kindOf(made);
        if (!kind || static_cast<int>(open_.size()) >= files_.most || people_->hearts(id) < kind->hearts) return false;
        open_[id] = made;
        shown_ = id;
        return true;
    }

    bool finish(const std::string& id) override {
        const auto found = open_.find(id);
        const ErrandKind* kind = found == open_.end() ? nullptr : kindOf(found->second);
        if (!kind || !isReady(found->second)) return false;
        const Favor done = found->second;
        if (kind->way == ErrandWay::bring) (void)gameplay_->give(done.what, -done.count);
        end(id);
        people_->addHearts(id, kind->gives);
        if (kind->cheers > 0) people_->cheer(villageOf(id), kind->cheers);
        if (!kind->whenDone.empty()) (void)commands_->run(kind->whenDone, {scene_, project_->player(), 0});
        return true;
    }
    void giveUp(const std::string& id) override {
        if (open_.contains(id)) end(id);
    }

    void beaten(const std::string& object) override {
        for (auto& [id, one] : open_) {
            const ErrandKind* kind = kindOf(one);
            if (!kind || kind->way != ErrandWay::hunt || one.what != object || one.done >= one.count) continue;
            ++one.done;
            interface_->say(about(one));
        }
    }

    std::string about(const Favor& one) const override {
        const ErrandKind* kind = kindOf(one);
        if (!kind) return "";
        const auto translated = [this](const std::string& text) { return interface_->translate(text); };
        const std::string many = one.count > 1 ? std::to_string(one.count) + " " : "", who = nameOf(one.person);
        if (isReady(one)) {
            if (kind->way == ErrandWay::message) return translated("Bring the message to") + " " + nameOf(one.to);
            return translated("Go back to") + " " + who + ": " + translated(kind->title);
        }
        const int has = kind->way == ErrandWay::bring ? std::min(gameplay_->count(one.what), one.count) : one.done;
        const std::string count = one.count > 1 ? " (" + std::to_string(has) + "/" + std::to_string(one.count) + ")" : "";
        switch (kind->way) {
        case ErrandWay::bring: return translated("Bring") + " " + many + titleOf(*kind, one.what) + " " + translated("to") + " " + who + count;
        case ErrandWay::hunt: return translated("Hunt") + " " + many + titleOf(*kind, one.what) + " " + translated("for") + " " + who + count;
        case ErrandWay::visit: return translated("Look at the place") + ": " + titleOf(*kind, one.what);
        case ErrandWay::find: return translated("Find") + ": " + titleOf(*kind, one.what);
        case ErrandWay::message: break;
        }
        return translated("Bring the message to") + " " + nameOf(one.to);
    }

    // ---- Taking part in talking. All of this is about the player of this computer, so the host has no part in it ----

    std::optional<Answer> given(const Person&, const std::string&, const std::string&) override { return std::nullopt; }
    std::optional<Answer> asked(const Person&, const std::string&, const std::string&) override { return std::nullopt; }
    std::vector<std::string> greets(const Person&, const std::string&) override { return {}; }

    std::string about(const Person& person) override {
        if (!files_.there) return "";
        if (const auto found = open_.find(person.id); found != open_.end()) return about(found->second);
        return wish(person.id).kind.empty() ? "" : interface_->translate("Would like some help");
    }

    std::vector<Choice> choices(const Person& person) override {
        std::vector<Choice> all;
        if (!files_.there) return all;
        const std::string id = person.id;
        const auto add = [&](const std::string& title, std::function<void()> here) { all.push_back({.title = title, .asks = {}, .can = here != nullptr, .here = std::move(here)}); };
        for (const auto& [from, one] : open_) {
            const ErrandKind* kind = kindOf(one);
            if (!kind || kind->way != ErrandWay::message || one.to != id) continue;
            add(interface_->translate("I have a message from") + " " + nameOf(from), [this, from] { tellThanks(from); });
        }
        if (const auto found = open_.find(id); found != open_.end()) {
            const ErrandKind* kind = kindOf(found->second);
            if (!kind || kind->way == ErrandWay::message) return all;
            if (isReady(found->second)) add(kind->way == ErrandWay::bring ? "Here is what you asked for" : "It is done", [this, id] { tellThanks(id); });
            else if (!kind->waits.empty()) add("About your errand", [this, id] { people_->reply(told(open_.at(id), kindOf(open_.at(id))->waits)); });
            return all;
        }
        const Favor one = wish(id);
        const ErrandKind* kind = kindOf(one);
        if (!kind) return all;
        if (offered_ == id) {
            add("I will do it", [this, id] {
                offered_.clear();
                people_->reply(interface_->translate(promise(id) ? "Thank you! I will wait for you." : "You have enough to do already."));
            });
            add("Not now", [this] {
                offered_.clear();
                people_->reply(interface_->translate("Another time, then."));
            });
        } else if (people_->hearts(id) >= kind->hearts) {
            add(files_.hint, [this, id, one, kind] {
                offered_ = id;
                people_->reply(told(one, kind->asks));
            });
        }
        return all;
    }

    // ---- As a part of the game ----

    std::vector<std::string> sections() const override { return {"errands", "errand"}; }
    void load(const GameData& game) override { files_ = readErrands(game); }
    void check(const GameData& game) override {
        for (const auto& kind : files_.kinds) {
            const auto wrong = [&](const std::string& what) { throw ProjectError(kind.file, kind.line, what); };
            for (const auto& [name, count] : kind.wants) {
                const bool object = std::any_of(game.scenes.begin(), game.scenes.end(), [&wanted = name](const auto& scene) {
                    return std::any_of(scene.second.objects.begin(), scene.second.objects.end(), [&](const ObjectData& one) { return one.name == wanted; });
                });
                if (kind.way == ErrandWay::bring && !gameplay_->items().contains(name)) wrong("There is no [item " + name + "]");
                if ((kind.way == ErrandWay::hunt || kind.way == ErrandWay::find) && !object) wrong("There is no [object " + name + "]");
                if (kind.way == ErrandWay::visit && !building_->isStructure(name)) wrong("There is no structure, building, dungeon or village named '" + name + "'");
            }
            for (const auto& job : kind.jobs) {
                if (!people_->isJob(job)) wrong("There is no [job " + job + "]");
            }
            if (kind.whenDone.empty()) continue;
            try {
                commands_->check(kind.whenDone);
            } catch (const std::exception& problem) {
                wrong(problem.what());
            }
        }
    }
    void enter(Project& project, const RunningScene& scene) override {
        project_ = &project;
        scene_ = scene.name;
        wishes_.clear();
        offered_.clear();
    }
    void leave() override {
        wishes_.clear();
        project_ = nullptr;
        scene_.clear();
    }

    // Of the player, so it goes with them to the games of others. "person|kind^what^count^done^x^y^z^to^their name"
    void save(SaveData& to) const override {
        if (!files_.there) return;
        to["errands"]["time"] = std::to_string(static_cast<long long>(time_));
        if (!shown_.empty()) to["errands"]["shown"] = shown_;
        for (const auto& [id, round] : rested_) to["errands"]["rests " + id] = std::to_string(round);
        for (const auto& [id, one] : open_) {
            to["errands"]["open " + id] = one.kind + "^" + one.what + "^" + std::to_string(one.count) + "^" + std::to_string(one.done) + "^" + std::to_string(one.place.x) + "^" + std::to_string(one.place.y) + "^" + std::to_string(one.place.z) + "^" + one.to + "^" +
                                           nameOf(id) + "^" + (one.to.empty() ? "" : nameOf(one.to));
        }
    }
    void restore(const SaveData& from) override {
        forget();
        const auto found = from.find("errands");
        if (found == from.end()) return;
        for (const auto& [key, value] : found->second) {
            const auto number = [](const std::string& text) { return std::clamp(numberIn(text).value_or(0), -1e9, 1e9); };
            if (key == "time") time_ = std::max(number(value), 0.0);
            else if (key == "shown") shown_ = value;
            else if (key.starts_with("rests ")) rested_[key.substr(6)] = static_cast<long long>(number(value));
            else if (key.starts_with("open ")) {
                const auto parts = split(value, '^');
                if (parts.size() != 10) continue;
                Favor one{.person = key.substr(5), .kind = parts[0], .what = parts[1], .count = std::max(static_cast<int>(number(parts[2])), 1), .done = static_cast<int>(number(parts[3])),
                           .place = {static_cast<int>(number(parts[4])), static_cast<int>(number(parts[5])), static_cast<int>(number(parts[6]))}, .to = parts[7]};
                if (!kindOf(one)) continue; // the game does not have it any more
                names_[one.person] = parts[8];
                if (!one.to.empty()) names_[one.to] = parts[9];
                open_[one.person] = one;
            }
        }
    }

    void tick(double seconds) override {
        if (!files_.there || !project_ || scene_.empty() || project_->paused()) return;
        time_ += seconds;
        if ((untilLook_ -= seconds) > 0) return;
        untilLook_ = looksEvery;
        const Scene* scene = world_->findScene(scene_);
        const ObjectId player = project_->player();
        if (!scene || player == 0 || !scene->has(player)) return;
        const Vec3 at = scene->placement(player).position;
        for (auto& [id, one] : open_) {
            const ErrandKind* kind = kindOf(one);
            if (!kind || one.done >= one.count) continue;
            if (kind->way == ErrandWay::visit && across(at, one.place) <= thereWithin) arrive(one);
            else if (kind->way == ErrandWay::find && across(at, one.place) <= appearsWithin + strays) seek(one, *scene, at);
        }
    }

private:
    void forget() {
        open_.clear();
        rested_.clear();
        wishes_.clear();
        names_.clear();
        shown_.clear();
        offered_.clear();
        time_ = untilLook_ = 0;
    }
    void end(const std::string& id) {
        open_.erase(id);
        rested_[id] = static_cast<long long>(time_ / files_.every);
        if (shown_ == id) shown_ = open_.empty() ? "" : open_.begin()->first;
    }
    void tellThanks(const std::string& id) {
        const auto found = open_.find(id);
        if (found == open_.end()) return;
        const Favor one = found->second;
        const ErrandKind* kind = kindOf(one);
        if (kind && finish(id)) people_->reply(kind->thanks.empty() ? interface_->translate("Thank you!") : told(one, kind->thanks));
    }
    void arrive(Favor& one) {
        one.done = one.count;
        interface_->say(about(one));
    }

    // Something lost is only in the world while the player is near, and is found by coming close.
    void seek(Favor& one, const Scene& scene, const Vec3& at) {
        double nearest = strays;
        ObjectId found = 0;
        for (const auto& object : project_->objects()) {
            if (object.data->name != one.what || !scene.has(object.id)) continue;
            const Vec3 there = scene.placement(object.id).position;
            if (const double far = across(there, one.place); far < nearest) {
                nearest = far;
                found = object.id;
            }
        }
        if (found == 0) {
            if (across(at, one.place) <= appearsWithin) (void)commands_->run("make " + one.what + " here", {scene_, project_->player(), 0, Vec3{static_cast<double>(one.place.x), one.place.y + 1.0, static_cast<double>(one.place.z)}});
            return;
        }
        const Vec3 there = scene.placement(found).position;
        if (std::hypot(there.x - at.x, there.y - at.y, there.z - at.z) > foundWithin) return;
        (void)commands_->run("disappear", {scene_, project_->player(), found});
        arrive(one);
    }

    [[nodiscard]] const ErrandKind* kindOf(const Favor& one) const {
        const auto found = std::find_if(files_.kinds.begin(), files_.kinds.end(), [&](const ErrandKind& kind) { return kind.name == one.kind; });
        return found == files_.kinds.end() || one.kind.empty() ? nullptr : &*found;
    }
    [[nodiscard]] bool isReady(const Favor& one) const {
        const ErrandKind* kind = kindOf(one);
        return kind && (kind->way == ErrandWay::message || (kind->way == ErrandWay::bring ? gameplay_->count(one.what) : one.done) >= one.count);
    }

    Favor madeUp(const Person& person, const std::string& by) {
        if (chanceOf(by) >= files_.share) return {};
        std::vector<const ErrandKind*> fit;
        double all = 0;
        for (const auto& kind : files_.kinds) {
            if (!kind.jobs.empty() && std::find(kind.jobs.begin(), kind.jobs.end(), person.job) == kind.jobs.end()) continue;
            fit.push_back(&kind);
            all += kind.share;
        }
        // The next one, when what they would ask for is not possible here.
        double at = chanceOf(by + " kind") * all;
        std::size_t first = 0;
        while (first + 1 < fit.size() && (at -= fit[first]->share) >= 0) ++first;
        for (std::size_t i = 0; i < fit.size(); ++i) {
            const ErrandKind& kind = *fit[(first + i) % fit.size()];
            if (kind.share <= 0) continue;
            const auto& [what, count] = oneOf(kind.wants, by + " what");
            Favor one{.person = person.id, .kind = kind.name, .what = what, .count = count};
            if (fill(one, kind, person, by)) {
                names_[person.id] = person.first;
                return one;
            }
        }
        return {};
    }
    // Where to go, and to whom. False when there is nothing like that.
    bool fill(Favor& one, const ErrandKind& kind, const Person& person, const std::string& by) {
        const BlockGrid* grid = blocks_->find(scene_);
        if (kind.way == ErrandWay::message) {
            std::vector<Person> others;
            for (const auto& id : people_->villages()) {
                const auto village = people_->village(id);
                for (const auto& other : village ? village->people : std::vector<Person>{}) {
                    if (other.id != person.id && other.age >= 18 && people_->person(other.id)) others.push_back(other);
                }
            }
            if (others.empty()) return false;
            const Person& to = oneOf(others, by + " to");
            one.to = to.id;
            one.place = to.home;
            names_[to.id] = to.first;
        } else if (kind.way == ErrandWay::visit) {
            if (!grid) return false;
            auto all = building_->settlements(scene_, person.home, static_cast<int>(kind.furthest), {one.what});
            std::erase_if(all, [&](const Settlement& place) { return std::hypot(place.middle.x - person.home.x, place.middle.z - person.home.z) < kind.nearest; });
            if (all.size() > nearestPlaces) all.resize(nearestPlaces);
            if (all.empty()) return false;
            one.place = oneOf(all, by + " where").middle;
        } else if (kind.way == ErrandWay::find) {
            if (!grid) return false;
            // On solid ground under the open sky.
            for (int i = 0; i < 12; ++i) {
                const std::string again = by + " " + std::to_string(i);
                const double way = chanceOf(again + " way") * 6.283185307, far = kind.nearest + chanceOf(again + " far") * (kind.furthest - kind.nearest);
                BlockPlace at{person.home.x + static_cast<int>(std::cos(way) * far), 0, grid->flat() ? 0 : person.home.z + static_cast<int>(std::sin(way) * far)};
                at.y = grid->landscape().surface(at.x, at.z);
                const BlockId below = grid->at({at.x, at.y - 1, at.z});
                bool fits = below != air && grid->kinds().kind(below).solid;
                for (int up = 0; up < 3 && fits; ++up) fits = grid->at({at.x, at.y + up, at.z}) == air;
                if (!fits) continue;
                one.place = at;
                return true;
            }
            return false;
        }
        return true;
    }

    // ---- What is written ----

    [[nodiscard]] std::string nameOf(const std::string& id) const {
        if (const auto person = people_->person(id)) return person->first;
        const auto known = names_.find(id);
        return known == names_.end() ? "?" : known->second;
    }
    [[nodiscard]] std::string titleOf(const ErrandKind& kind, const std::string& what) const {
        if (kind.way == ErrandWay::bring) {
            const auto item = gameplay_->items().find(what);
            return item == gameplay_->items().end() ? what : interface_->translate(item->second.title);
        }
        if (const auto called = kind.called.find(what); called != kind.called.end()) return interface_->translate(called->second);
        return objectNames_->titleOf(what);
    }
    [[nodiscard]] static std::string side(double x, double z) {
        static const std::vector<std::string> sides{"east", "north-east", "north", "north-west", "west", "south-west", "south", "south-east"};
        return sides[static_cast<std::size_t>(std::lround(std::atan2(z, x) / 0.7853981634) + 8) % 8];
    }
    [[nodiscard]] std::string told(const Favor& one, const std::vector<std::string>& lines) const {
        const ErrandKind* kind = kindOf(one);
        if (!kind || lines.empty()) return "";
        std::string text = interface_->translate(oneOf(lines, one.person + one.what + std::to_string(rested_.size())));
        text = replaced(std::move(text), "<count>", std::to_string(one.count));
        text = replaced(std::move(text), "<what>", titleOf(*kind, one.what));
        text = replaced(std::move(text), "<to>", one.to.empty() ? "" : nameOf(one.to));
        const auto person = people_->person(one.person);
        const double x = person ? one.place.x - person->home.x : 0, z = person ? one.place.z - person->home.z : 0;
        return replaced(std::move(text), "<where>", interface_->translate("some") + " " + std::to_string(std::lround(std::hypot(x, z) / 10) * 10) + " " + interface_->translate("steps to the") + " " + interface_->translate(side(x, z)));
    }
    // From the player to where they have to go now: ", 120 north"
    [[nodiscard]] std::string wayTo(const Favor& one) const {
        const ErrandKind* kind = kindOf(one);
        const Scene* scene = project_ ? world_->findScene(scene_) : nullptr;
        const ObjectId player = project_ ? project_->player() : 0;
        if (!kind || !scene || player == 0 || !scene->has(player)) return "";
        BlockPlace to = one.place;
        if (kind->way == ErrandWay::message || isReady(one)) {
            const auto person = people_->person(kind->way == ErrandWay::message ? one.to : one.person);
            if (person) to = person->home;
            else if (kind->way != ErrandWay::message) return "";
        } else if (kind->way == ErrandWay::bring || kind->way == ErrandWay::hunt) return "";
        const Vec3 at = scene->placement(player).position;
        return ", " + std::to_string(std::lround(across(at, to))) + " " + interface_->translate(side(to.x - at.x, to.z - at.z));
    }

    void openList() {
        MenuData menu{.title = interface_->translate("Errands"), .text = "", .choices = {}, .name = "errands"};
        if (open_.empty()) menu.text = interface_->translate("Nobody waits for you. People in villages sometimes need help.");
        for (const auto& [id, one] : open_) {
            menu.choices.push_back({(id == shown_ ? "> " : "") + about(one) + wayTo(one), [this, person = id] { openOne(person); }});
        }
        menu.choices.push_back({"Close", {}});
        interface_->open(std::move(menu));
    }
    void openOne(const std::string& id) {
        const auto found = open_.find(id);
        const ErrandKind* kind = found == open_.end() ? nullptr : kindOf(found->second);
        if (!kind) return;
        MenuData menu{.title = interface_->translate(kind->title), .text = nameOf(id) + ": \"" + told(found->second, kind->asks) + "\"", .choices = {}, .name = "errands"};
        menu.choices.push_back({"Show this on the screen", [this, id] { shown_ = id; }});
        menu.choices.push_back({"Give up", [this, id] { giveUp(id); }});
        menu.choices.push_back({"Back", [this] { openList(); }});
        interface_->open(std::move(menu));
    }

    World* world_ = nullptr;
    Blocks* blocks_ = nullptr;
    WorldBuilding* building_ = nullptr;
    Commands* commands_ = nullptr;
    Interface* interface_ = nullptr;
    Gameplay* gameplay_ = nullptr;
    People* people_ = nullptr;
    Names* objectNames_ = nullptr;
    GameParts* parts_ = nullptr;
    Project* project_ = nullptr;

    ErrandFiles files_;
    std::string scene_;
    std::map<std::string, Favor> open_;       // by who asked
    std::map<std::string, long long> rested_;  // the time, in 'every', in which somebody asked last
    std::map<std::string, std::pair<long long, Favor>> wishes_; // that are worked out, and for which time
    std::map<std::string, std::string> names_; // of those that can be far away
    std::string shown_, offered_;              // whose errand is on the screen, and who just told theirs
    double time_ = 0, untilLook_ = 0;
};

} // namespace

std::unique_ptr<Module> makeErrands() { return std::make_unique<ErrandsModule>(); }

} // namespace accursed
