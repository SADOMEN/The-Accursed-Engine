// Made by AI
#include "accursed/companions/companions.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <random>
#include <set>
#include <sstream>

#include "accursed/blocks/blocks.hpp"
#include "accursed/blocks/ground.hpp"
#include "accursed/commands/commands.hpp"
#include "accursed/creatures/creatures.hpp"
#include "accursed/factions/factions.hpp"
#include "accursed/gameplay/gameplay.hpp"
#include "accursed/interface/interface.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/names/names.hpp"
#include "accursed/network/network.hpp"
#include "accursed/people/people.hpp"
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
constexpr double villagesEvery = 5;   // seconds between two looks at the villages
constexpr double follows = 3;         // blocks to the player
constexpr double lostAt = 40;         // blocks from the player where they appear next to them again
constexpr double talksWithin = 8;     // blocks between a player and what they use
constexpr double defends = 14;        // blocks around the player, or the place that is guarded
constexpr double wandersTo = 9;       // blocks around its place
constexpr double pairsWithin = 12;    // blocks between the two parents
constexpr double restsAfterFight = 6; // seconds until it heals
constexpr double tamesEvery = 1.5;    // seconds between two tries
constexpr double stuckAfter = 20;     // seconds that one of a village gets nowhere, and then it is in the middle again
constexpr double newGolemAfter = 600; // seconds until a village has another one, after one broke
constexpr double villageWithin = 90;  // blocks from a village to a player, for its golems
constexpr std::size_t longestName = 24;
constexpr const char* channel = "companions";

std::vector<std::string> piecesOf(const std::string& text, char between, bool empty = false) {
    std::vector<std::string> all;
    std::istringstream words(text);
    for (std::string one; std::getline(words, one, between);) {
        if (one = trimmed(one); empty || !one.empty()) all.push_back(one);
    }
    return all;
}
bool isIn(const std::string& name, const std::vector<std::string>& all) { return std::find(all.begin(), all.end(), name) != all.end(); }
// Names from players go through saved games and other computers.
std::string cleanName(const std::string& text) {
    std::string clean;
    for (const char one : text) {
        if (one != ';' && one != '|' && one != '/' && one != '{' && one != '}' && static_cast<unsigned char>(one) >= 32) clean += one;
    }
    return trimmed(clean.substr(0, longestName));
}

struct Kind { // [companion]
    std::string name, title, file; // the name is that of its [object]
    int line = 0;
    std::vector<std::string> eats; // items that tame and heal it
    double chance = 0.35, heals = 10, life = 0;
    std::string needs, whenTamed, whenYoung, whenTaken;
    int feast = 0;                                   // how much of what it eats two of them need before they have a young one
    double carries = 0;                              // for its owner, while it comes along
    bool counts = true;                              // for 'most' of [companions], and otherwise for 'flock'
    double hits = 0, every = 1.2, reach = 1.4, mends = 0, takes = 5; // takes is what it loses for each blow, when the other one hits back
    std::string item;                                // that it can become again
    std::optional<Amount> gives;
    double givesEvery = 600;
    std::string young, growsInto;
    double growsAfter = 900, rests = 600;
    int room = 0;                                    // for parts
    std::vector<std::string> races;                  // of villages that have these
    double oneFor = 10;                              // people
    int most = 2;                                    // in one village
    bool free = false;                               // without an owner, it belongs to whoever asks first
    std::vector<std::pair<std::string, std::string>> does, wildDoes; // more lines in its menu and their commands, when it is tame and before
};
struct Part { // [limb <item>]
    std::string slot, title;
    std::vector<std::string> fits;
    double life = 0, hits = 0, reach = 0, faster = 0, quicker = 0, mends = 0, armor = 0, carries = 0;
};
struct Leading { // what the skills of a player do for theirs, in parts of the usual
    double damage = 1, harm = 1;
};
struct Now { // what is not saved
    double untilBlow = 0, sinceFight = 100, untilTry = 0;
    std::optional<Vec3> goal;
    double waits = 0, stuck = 0; // seconds until another goal, and since it got anywhere
    Vec3 was;
    int number = 0;
};

class CompanionsModule final : public Module, public Companions, public GamePart {
public:
    ModuleInfo info() const override {
        return {"AI_accursed-companions", {0, 1}, {{"companions", {1, 0}}},
                {{"world", {1, 0}}, {"physics", {1, 0}}, {"blocks", {1, 1}}, {"commands", {1, 0}}, {"interface", {1, 0}}, {"gameplay", {1, 7}}, {"creatures", {1, 2}}, {"network", {1, 3}}, {"factions", {1, 1}}, {"people", {1, 6}}, {"names", {1, 0}}, {"game parts", {1, 2}}}};
    }

    void start(Kernel& kernel) override {
        world_ = &kernel.get<World>();
        physics_ = &kernel.get<Physics>();
        blocks_ = &kernel.get<Blocks>();
        commands_ = &kernel.get<Commands>();
        interface_ = &kernel.get<Interface>();
        gameplay_ = &kernel.get<Gameplay>();
        creatures_ = &kernel.get<Creatures>();
        network_ = &kernel.get<Network>();
        factions_ = &kernel.get<Factions>();
        people_ = &kernel.get<People>();
        names_ = &kernel.get<Names>();
        messages_ = &kernel.messages();
        parts_ = &kernel.get<GameParts>();
        parts_->add(*this);
        heard_ = messages_->subscribe<ChannelHeard>([this](const ChannelHeard& message) {
            if (message.channel == channel && project_ && scene()) guest() ? fromHost(message.text) : asked_.push_back({message.from, message.text});
        });
        commands_->add({"companion", "companion: opens the menu of this one, to tame it or to tell it what to do. For 'when used'", [this](const std::string&, const Doer& doer) { show(doer.object); }, [](const std::string& rest) {
            if (!rest.empty()) throw CommandError("'" + rest + "' does not belong here");
        }});
        const auto wanted = [](const std::string& rest) {
            const auto space = rest.rfind(" for ");
            return space == std::string::npos ? std::pair{rest, std::string()} : std::pair{trimmed(rest.substr(0, space)), trimmed(rest.substr(space + 5))};
        };
        commands_->add({"new companion", "new companion <companion> for <item>: one that belongs to the player from now on. It takes the item, if one is named", [this, wanted](const std::string& rest, const Doer&) {
            const auto [kind, item] = wanted(rest);
            if (!enough(kind)) throw CommandError(say("You have as many companions as you can lead"));
            if (!item.empty() && gameplay_->count(item) < 1) throw CommandError(say("You do not have it"));
            if (!item.empty()) (void)gameplay_->give(item, -1);
            if (guest()) network_->send(channel, "new;" + kind);
            else (void)join(kind, scene()->placement(project_->player()).position, "");
        }, [this, wanted](const std::string& rest) {
            const auto [kind, item] = wanted(rest);
            if (!kinds_.contains(kind)) throw CommandError("There is no [companion " + kind + "]");
            if (!item.empty() && !gameplay_->items().contains(item)) throw CommandError("There is no [item " + item + "]");
        }});
        commands_->add({"befriend", "befriend: an animal that the player tamed by riding it belongs to them from now on, if they can lead one more", [this](const std::string&, const Doer& doer) {
            const std::string name = nameOf(doer.object);
            const PlacedObject* there = thereIs(name);
            if (there && kinds_.contains(there->data->name) && !of(doer.object) && trusts(kinds_.at(there->data->name), doer.object) && enough(there->data->name)) ask(name, "claim");
        }, [](const std::string& rest) {
            if (!rest.empty()) throw CommandError("'" + rest + "' does not belong here");
        }});
        commands_->add({"companions", "companions: shows all that the player has", [this](const std::string&, const Doer&) { showAll(); }, {}});
        commands_->addReader([this](const std::string& name, const Doer& doer) -> std::optional<std::string> {
            if (kinds_.empty()) return std::nullopt;
            if (name == "tame") return of(doer.object) ? "yes" : "no";
            if (name == "tame by me") return isMine(of(doer.object)) ? "yes" : "no";
            if (name == "companions") return std::to_string(countOf(own(), true));
            if (name == "companions carry") {
                double sum = 0;
                for (const auto& one : all_) {
                    if (const Kind* kind = isMine(&one) && one.order == "follow" ? kindOf(one) : nullptr) sum += kind->carries + sumOf(one, &Part::carries);
                }
                return textOf(sum);
            }
            return std::nullopt;
        });
        kernel.provide<Companions>(*this);
    }
    void stop() noexcept override {
        heard_.reset();
        parts_->remove(*this);
        project_ = nullptr;
        kinds_.clear();
        pieces_.clear();
        forget();
    }

    // ---- The contract ----

    const std::vector<Companion>& all() const override { return all_; }
    const Companion* of(ObjectId object) const override {
        const std::string name = all_.empty() ? std::string() : nameOf(object);
        const auto found = name.empty() ? all_.end() : std::find_if(all_.begin(), all_.end(), [&](const Companion& one) { return one.object == name; });
        return found == all_.end() ? nullptr : &*found;
    }
    const Companion* join(const std::string& kind, const Vec3& near_, const std::string& owner) override {
        const auto found = kinds_.find(kind);
        if (found == kinds_.end() || guest() || !project_ || !scene() || (owner.empty() && !enough(kind))) return nullptr;
        const std::string made = make(kind, near_);
        return made.empty() ? nullptr : &add(found->second, made, owner);
    }

    // ---- As a part of the game ----

    std::vector<std::string> sections() const override { return {"companions", "companion", "limb"}; }
    void load(const GameData& game) override {
        std::map<std::string, Kind> kinds;
        std::map<std::string, Part> pieces;
        std::map<std::string, std::string> sums;
        const auto isObject = [&](const std::string& name) {
            return std::any_of(game.scenes.begin(), game.scenes.end(), [&](const auto& one) {
                return std::any_of(one.second.objects.begin(), one.second.objects.end(), [&](const ObjectData& object) { return object.name == name && object.npc; });
            });
        };
        for (const auto& [scene, section] : game.others) {
            if (section.kind != "companions" && section.kind != "companion" && section.kind != "limb") continue;
            const auto wrong = [&section = section](const std::string& what) { throw ProjectError(section.file, section.line, what); };
            Fields fields(section);
            const auto number = [&](const std::string& key, double usual, double low, double high) {
                const double value = fields.number(key, usual);
                if (!(value >= low && value <= high)) wrong("'" + key + "' is out of range");
                return value;
            };
            const auto isItem = [&](const std::string& name) {
                if (!name.empty() && !gameplay_->items().contains(name)) wrong("There is no [item " + name + "]");
            };
            if (section.kind == "companions") {
                for (const char* key : {"most", "flock", "trust", "damage", "harm"}) {
                    if (const std::string sum = fields.text(key, ""); !sum.empty()) sums[key] = sum;
                }
                fields.finish();
                continue;
            }
            if (section.kind == "limb") {
                isItem(section.name);
                Part made{.slot = fields.text("slot", section.name), .title = fields.text("title", ""), .fits = piecesOf(fields.text("fits", ""), ',')};
                made.life = number("life", 0, -1e6, 1e6);
                made.hits = number("hits", 0, -1e6, 1e6);
                made.reach = number("reach", 0, -10, 100);
                made.faster = number("faster", 0, -90, 1000);
                made.quicker = number("quicker", 0, -90, 1000);
                made.mends = number("mends", 0, 0, 1000);
                made.armor = number("armor", 0, 0, 1000);
                made.carries = number("carries", 0, 0, 1e6);
                fields.finish();
                if (!pieces.emplace(section.name, std::move(made)).second) wrong("There are two of these named '" + section.name + "'");
                continue;
            }
            if (!isObject(section.name)) wrong("This needs the name of an [object] with 'controls = npc', such as [companion wolf]");
            Kind made{.name = section.name, .title = fields.text("title", ""), .file = section.file, .line = section.line, .eats = piecesOf(fields.text("eats", ""), ',')};
            for (const auto& item : made.eats) isItem(item);
            made.chance = number("chance", made.chance, 0, 1);
            made.heals = number("heals", made.heals, 0, 1e6);
            made.life = number("life", 0, 0, 1e6);
            made.needs = fields.text("needs", "");
            made.whenTamed = fields.text("when tamed", "");
            made.whenYoung = fields.text("when young", "");
            made.whenTaken = fields.text("when taken", "");
            made.feast = static_cast<int>(number("feast", 0, 0, 999));
            if (made.feast > 0 && made.eats.empty()) wrong("With 'feast' this needs 'eats' too");
            made.carries = number("carries", 0, 0, 1e6);
            made.counts = fields.yes("counts", true);
            made.hits = number("hits", made.hits, 0, 1e6);
            made.every = number("hits every", made.every, 0.1, 1000);
            made.reach = number("reach", made.reach, 0.1, 100);
            made.mends = number("mends", made.mends, 0, 1000);
            made.takes = number("takes", made.takes, 0, 1e6);
            isItem(made.item = fields.text("item", ""));
            if (const std::string gives = fields.text("gives", ""); !gives.empty()) {
                const auto [count, item] = firstWord(gives);
                const auto many = numberIn(count);
                isItem(item);
                if (!many || *many < 1 || *many > 999 || item.empty()) wrong("'gives' should be a number and an [item], such as 2 wool");
                made.gives = Amount{item, static_cast<int>(*many)};
            }
            made.givesEvery = number("gives every", made.givesEvery, 1, 1e6);
            made.young = fields.text("young", "");
            made.growsInto = fields.text("grows into", "");
            made.growsAfter = number("grows after", made.growsAfter, 1, 1e7);
            made.rests = number("rests", made.rests, 1, 1e7);
            made.room = static_cast<int>(number("room", 0, 0, 20));
            made.races = piecesOf(fields.text("villages of", ""), ',');
            made.oneFor = number("one for", made.oneFor, 1, 1000);
            made.most = static_cast<int>(number("most", made.most, 1, 20));
            made.free = fields.yes("free", false);
            for (const auto& [key, lines] : {std::pair{"does", &made.does}, std::pair{"wild does", &made.wildDoes}}) {
                for (const auto& one : piecesOf(fields.text(key, ""), '|')) {
                    const auto colon = one.find(':');
                    if (colon == std::string::npos) wrong(std::string("'") + key + "' should be a title and commands, such as Ride: ride");
                    lines->emplace_back(trimmed(one.substr(0, colon)), trimmed(one.substr(colon + 1)));
                }
            }
            fields.finish();
            if (!kinds.emplace(section.name, std::move(made)).second) wrong("There are two of these named '" + section.name + "'");
        }
        for (const auto& [name, one] : kinds) {
            for (const auto* other : {&one.young, &one.growsInto}) {
                if (!other->empty() && !kinds.contains(*other)) throw ProjectError(one.file, one.line, "There is no [companion " + *other + "]");
            }
        }
        kinds_ = std::move(kinds);
        pieces_ = std::move(pieces);
        sums_ = std::move(sums);
    }
    void check(const GameData&) override {
        for (const auto& [key, sum] : sums_) {
            if (!gameplay_->sum(sum)) throw ProjectError("game.txt", 1, "'" + key + "' of [companions] should be a sum of numbers, values and skills, such as 3+taming/25");
        }
        if (!kinds_.empty() && !gameplay_->values().contains("life")) throw ProjectError(kinds_.begin()->second.file, kinds_.begin()->second.line, "A [companion] needs a [value life]");
        for (const auto& [name, kind] : kinds_) {
            try {
                for (const auto* line : {&kind.whenTamed, &kind.whenYoung, &kind.whenTaken}) {
                    if (!line->empty()) commands_->check(*line);
                }
                for (const auto* lines : {&kind.does, &kind.wildDoes}) {
                    for (const auto& [title, line] : *lines) commands_->check(line);
                }
                if (!kind.needs.empty()) commands_->check("if " + kind.needs + ": pause");
            } catch (const std::exception& problem) {
                throw ProjectError(kind.file, kind.line, problem.what());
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
        for (std::size_t i = 0; i < all_.size() && !guest(); ++i) to["companions"][std::to_string(i)] = written(all_[i], false);
        for (const auto& [village, left] : broken_) to["companions lost"][village] = textOf(std::round(left));
    }
    void restore(const SaveData& from) override {
        forget();
        if (const auto found = from.find("companions"); found != from.end()) {
            for (const auto& [number, text] : found->second) {
                if (auto one = readFrom(text)) {
                    all_.push_back(std::move(*one));
                    now_.push_back({.number = ++number_});
                }
            }
        }
        if (const auto found = from.find("companions lost"); found != from.end()) {
            for (const auto& [village, left] : found->second) broken_[village] = numberIn(left).value_or(0);
        }
        kept_ = false;
    }

    void tick(double seconds) override {
        if (kinds_.empty() || !project_ || project_->paused() || !scene() || network_->role() == NetworkRole::joining) return;
        // Not while the message arrives, because the others are not told what that changes.
        for (const auto& [from, text] : std::exchange(asked_, {})) fromGuest(from, text);
        if (!project_ || !scene() || (sinceLook_ += seconds) < looksEvery) return;
        const double passed = std::min(sinceLook_, 1.0);
        sinceLook_ = 0;
        // What they are called is above them on every computer.
        for (const auto& one : all_) {
            if (const PlacedObject* object = thereIs(one.object)) {
                if (std::string& shown = called_[one.object]; shown != one.name) names_->setName(object->id, shown = one.name);
            }
        }
        const Leading mine{std::max(sumOr("damage", 100), 0.0) / 100, std::max(sumOr("harm", 100), 0.0) / 100};
        if (guest()) {
            if ((untilInform_ -= passed) <= 0) {
                untilInform_ = informsEvery * 5;
                network_->send(channel, "leads;" + textOf(mine.damage) + ";" + textOf(mine.harm));
            }
            return;
        }
        leading_[""] = mine;
        if (!std::exchange(kept_, true)) {
            for (const auto& one : all_) creatures_->keep(one.object);
        }
        const auto around = players();
        std::vector<std::function<void()>> after; // commands can change anything, so they come last
        for (std::size_t i = 0; i < all_.size();) {
            if (live(all_[i], now_[i], passed, around, after)) ++i;
            else erase(i);
        }
        if ((untilVillages_ -= passed) <= 0) {
            untilVillages_ = villagesEvery;
            lookAfterVillages(around);
        }
        inform(passed);
        for (const auto& one : after) {
            if (project_ && scene()) one();
        }
    }

private:
    [[nodiscard]] std::string say(const std::string& text) const { return interface_->translate(text); }
    [[nodiscard]] bool guest() const { return network_->role() == NetworkRole::guest; }
    [[nodiscard]] Scene* scene() const { return project_ ? world_->findScene(scene_) : nullptr; }
    [[nodiscard]] static double away(const Vec3& a, const Vec3& b) { return std::hypot(a.x - b.x, a.y - b.y, a.z - b.z); }
    [[nodiscard]] double between(double from, double to) { return std::uniform_real_distribution<double>(from, to)(random_); }
    [[nodiscard]] Vec3 at(const PlacedObject& object) const { return scene()->placement(object.id).position; }
    [[nodiscard]] Doer doer(ObjectId object = 0) const { return {scene_, project_->player(), object}; }
    [[nodiscard]] bool isSo(const std::string& condition, ObjectId object) const {
        try {
            return condition.empty() || commands_->isSo(condition, doer(object));
        } catch (const std::exception&) {
            return false;
        }
    }
    void run(const std::string& line, ObjectId object = 0) const {
        if (!line.empty()) (void)commands_->run(std::string(line), doer(object));
    }
    void forget() {
        all_.clear();
        now_.clear();
        last_.clear();
        called_.clear();
        broken_.clear();
        asked_.clear();
        leading_.clear();
        kept_ = false;
    }
    void erase(std::size_t i) {
        all_.erase(all_.begin() + static_cast<std::ptrdiff_t>(i));
        now_.erase(now_.begin() + static_cast<std::ptrdiff_t>(i));
    }
    [[nodiscard]] std::string nameOf(ObjectId object) const {
        if (!project_ || object == 0) return "";
        for (const auto& one : project_->objects()) {
            if (one.id == object) return one.name;
        }
        return "";
    }
    [[nodiscard]] const PlacedObject* thereIs(const std::string& name) const {
        const PlacedObject* object = name.empty() || !project_ ? nullptr : project_->find(name);
        return object && object->data && scene()->has(object->id) ? object : nullptr;
    }
    [[nodiscard]] Companion* named(const std::string& object) {
        const auto found = std::find_if(all_.begin(), all_.end(), [&](const Companion& one) { return one.object == object; });
        return found == all_.end() ? nullptr : &*found;
    }
    [[nodiscard]] const Kind* kindOf(const Companion& one) const {
        const auto found = kinds_.find(one.kind);
        return found == kinds_.end() ? nullptr : &found->second;
    }
    [[nodiscard]] std::string titleOf(const std::string& kind) const {
        const auto found = kinds_.find(kind);
        return found != kinds_.end() && !found->second.title.empty() ? say(found->second.title) : names_->titleOf(kind);
    }
    [[nodiscard]] std::string calledOf(const Companion& one) const { return one.name.empty() ? titleOf(one.kind) : one.name; }
    // The name of the player on this computer, as in Companion::owner.
    [[nodiscard]] std::string own() const {
        if (!guest()) return "";
        for (const auto& one : network_->players()) {
            if (one.number == network_->number()) return one.name;
        }
        return "";
    }
    [[nodiscard]] bool isMine(const Companion* one) const { return one && one->village.empty() && one->owner == own(); }
    [[nodiscard]] double sumOr(const std::string& key, double usual) const {
        const auto found = sums_.find(key);
        return found == sums_.end() ? usual : gameplay_->sum(found->second).value_or(usual);
    }
    [[nodiscard]] std::size_t countOf(const std::string& owner, bool counts) const {
        return static_cast<std::size_t>(std::count_if(all_.begin(), all_.end(), [&](const Companion& one) {
            const Kind* kind = kindOf(one);
            return kind && kind->counts == counts && one.village.empty() && one.owner == owner;
        }));
    }
    // Whether there is room for one more of this kind with the player of this computer, who is the only one whose skills it knows.
    [[nodiscard]] bool enough(const std::string& kind) const {
        const auto found = kinds_.find(kind);
        const bool counts = found == kinds_.end() || found->second.counts;
        return static_cast<double>(countOf(own(), counts)) + 1 <= std::floor(sumOr(counts ? "most" : "flock", 1e9));
    }
    [[nodiscard]] std::vector<std::pair<std::string, Vec3>> players() const {
        std::vector<std::pair<std::string, Vec3>> found;
        if (scene()->has(project_->player())) found.push_back({"", scene()->placement(project_->player()).position});
        if (network_->role() != NetworkRole::host) return found;
        for (const auto& one : network_->players()) {
            const ObjectId figure = one.number == network_->number() ? 0 : network_->figure(one.number);
            if (figure != 0 && scene()->has(figure)) found.push_back({one.name, scene()->placement(figure).position});
        }
        return found;
    }

    // ---- What they can do, with all their parts ----

    [[nodiscard]] double sumOf(const Companion& one, double Part::*what) const {
        double sum = 0;
        for (const auto& name : one.parts) {
            if (const auto part = pieces_.find(name); part != pieces_.end()) sum += part->second.*what;
        }
        return sum;
    }
    [[nodiscard]] double mostLife(const Companion& one) const { return std::max(one.life + sumOf(one, &Part::life), 1.0); }

    std::string make(const std::string& kind, const Vec3& near_) {
        const BlockGrid* grid = blocks_->find(scene_);
        std::optional<Vec3> feet;
        for (int tries = 0; grid && tries < 10 && !feet; ++tries) feet = openGround(*grid, near_.x + between(-2.5, 2.5), near_.z + between(-2.5, 2.5), static_cast<int>(near_.y));
        Vec3 place = near_;
        if (feet) {
            place = *feet;
            for (const auto& object : project_->game().scenes.at(scene_).objects) {
                if (object.name == kind && object.body) place.y += object.body->size.y / 2 + 0.05;
            }
        }
        return nameOf(project_->make(kind, &place));
    }
    Companion& add(const Kind& kind, const std::string& object, const std::string& owner, const std::string& village = "") {
        const PlacedObject* there = thereIs(object);
        Companion made{.object = object, .kind = kind.name, .owner = owner, .village = village, .order = village.empty() ? "follow" : "wander", .place = there ? at(*there) : Vec3{}};
        made.life = kind.life > 0 ? kind.life : std::max(gameplay_->value("life", object), 1.0);
        made.gives = kind.givesEvery;
        made.rests = kind.rests / 2;
        gameplay_->setValue("life", made.life, object);
        creatures_->keep(object);
        all_.push_back(std::move(made));
        now_.push_back({.number = ++number_});
        untilInform_ = 0;
        return all_.back();
    }

    // ---- What they do ----

    void go(const PlacedObject& object, const Vec3& goal, double near_, double speed = 1) {
        const Vec3 here = at(object);
        project_->direct(object.id, std::hypot(goal.x - here.x, goal.z - here.z) <= near_ ? Errand{} : Errand{.goal = goal, .speed = speed, .determined = true});
    }
    // Who comes after somebody near this place.
    [[nodiscard]] const PlacedObject* threatTo(const Vec3& place) const {
        const PlacedObject* found = nullptr;
        double least = defends;
        for (const auto& one : project_->objects()) {
            if (!one.data || !one.data->npc || one.data->chases <= 0 || !scene()->has(one.id)) continue;
            const double far_ = away(at(one), place);
            if (far_ > least || of(one.id) || gameplay_->value("life", one.name) <= 0 || !isSo(one.data->chasesWhen.text, one.id)) continue;
            least = far_;
            found = &one;
        }
        return found;
    }
    void attack(const Kind& kind, Companion& one, Now& now, const PlacedObject& by, const PlacedObject& to, std::vector<std::function<void()>>& after) {
        const Vec3 way{at(to).x - at(by).x, at(to).y - at(by).y, at(to).z - at(by).z};
        const Vec3 mine = physics_->body(scene_, by.id).size, theirs = physics_->body(scene_, to.id).size;
        const double gap = std::hypot(std::max(std::abs(way.x) - (mine.x + theirs.x) / 2, 0.0), std::max(std::abs(way.y) - (mine.y + theirs.y) / 2, 0.0), std::max(std::abs(way.z) - (mine.z + theirs.z) / 2, 0.0));
        const double reach = std::max(kind.reach + sumOf(one, &Part::reach), 0.3);
        const bool close = gap <= reach;
        project_->direct(by.id, Errand{.goal = at(to), .speed = close ? 0.05 : 1.0, .determined = true}); // slowly enough to stay there, and to look at the other
        now.sinceFight = 0;
        if (!close || now.untilBlow > 0) return;
        now.untilBlow = kind.every / (1 + sumOf(one, &Part::quicker) / 100);
        const auto leads = leading_.find(one.owner);
        const Leading by_ = one.village.empty() && leads != leading_.end() ? leads->second : Leading{};
        const double hits = std::max(kind.hits + sumOf(one, &Part::hits), 0.0) * by_.damage, back = gap < 2.5 ? std::max(kind.takes - sumOf(one, &Part::armor), 0.0) * by_.harm : 0;
        after.push_back([this, name = by.name, other = to.name, hits, back, far_ = reach > 4] {
            const PlacedObject *mineNow = thereIs(name), *theirsNow = thereIs(other);
            if (!mineNow || !theirsNow) return;
            messages_->publish(ObjectAttacks{name, far_});
            // The one that it fights does not only stand there.
            if (back > 0) gameplay_->setValue("life", std::max(gameplay_->value("life", name) - back, 0.0), name);
            gameplay_->setValue("life", gameplay_->value("life", other) - hits, other);
        });
    }

    // False when it is gone.
    bool live(Companion& one, Now& now, double seconds, const std::vector<std::pair<std::string, Vec3>>& around, std::vector<std::function<void()>>& after) {
        const PlacedObject* object = thereIs(one.object);
        const Kind* kind = kindOf(one);
        const auto lost = [&] {
            if (!one.village.empty()) broken_[one.village] = newGolemAfter;
            else tell(one.owner, "lost;" + calledOf(one), after);
        };
        if (!object) {
            lost();
            return false;
        }
        if (!kind) return true; // the files do not know it any more, but may again
        double life = gameplay_->value("life", one.object);
        if (life <= 0) {
            lost();
            after.push_back([this, name = one.object] {
                if (const PlacedObject* gone = thereIs(name)) run("disappear", gone->id);
            });
            return false;
        }
        one.age += seconds;
        one.rests = std::max(one.rests - seconds, 0.0);
        one.gives = std::max(one.gives - seconds, 0.0);
        now.untilBlow -= seconds;
        now.untilTry -= seconds;
        now.sinceFight += seconds;
        const double most = mostLife(one), mends = kind->mends + sumOf(one, &Part::mends);
        if (mends > 0 && life < most && now.sinceFight > restsAfterFight) gameplay_->setValue("life", std::min(most, life + mends * seconds), one.object);
        project_->setPaceOf(object->id, std::max(1 + sumOf(one, &Part::faster) / 100, 0.1));

        if (!kind->growsInto.empty() && one.age >= kind->growsAfter) {
            after.push_back([this, name = one.object] { grow(name); });
            return true;
        }
        if (commands_->read("ridden", doer(object->id)).value_or("no") == "yes") { // it goes where its rider wants, and waits where that one gets off
            one.place = at(*object);
            now.goal.reset();
            return true;
        }
        if (factions_->fighting(object->id)) return true; // those of a [faction] do that on their own
        const Vec3 here = at(*object);
        const auto owner = std::find_if(around.begin(), around.end(), [&](const auto& player) { return player.first == one.owner; });
        const bool comes = one.village.empty() && one.order == "follow";
        if (comes && owner == around.end()) {
            project_->direct(object->id, Errand{});
            return true;
        }
        const Vec3 middle = comes ? owner->second : one.order == "guard" || !one.village.empty() ? one.place : here;
        if (kind->hits > 0 && one.order != "stay" && (one.village.empty() || one.order == "guard")) {
            const double within = one.order == "wander" ? 6 : defends;
            if (const PlacedObject* threat = threatTo(middle); threat && away(at(*threat), middle) <= within) {
                attack(*kind, one, now, *object, *threat, after);
                return true;
            }
        }
        if (comes) {
            if (away(here, owner->second) > lostAt) bring(*object, owner->second);
            else go(*object, owner->second, follows + static_cast<double>(now.number % 4) * 0.7);
        } else if (one.order == "wander") {
            const double far_ = one.village.empty() ? wandersTo : 26;
            const bool arrived = now.goal && std::hypot(now.goal->x - here.x, now.goal->z - here.z) < 2;
            if ((now.waits -= seconds) <= 0 || arrived) {
                if (arrived) now.goal.reset();
                if (now.waits <= 0) {
                    const BlockGrid* grid = blocks_->find(scene_);
                    now.goal.reset();
                    for (int i = 0; grid && i < 6 && !now.goal; ++i) now.goal = openGround(*grid, one.place.x + between(-far_, far_), one.place.z + between(-far_, far_), static_cast<int>(one.place.y), 12);
                    now.waits = between(8, 20);
                }
            }
            if (away(here, now.was) > 3) {
                now.was = here;
                now.stuck = 0;
            } else if ((now.stuck += seconds) > stuckAfter && !one.village.empty()) {
                now.stuck = 0;
                now.goal.reset();
                bring(*object, {one.place.x + between(-8, 8), one.place.y, one.place.z + between(-8, 8)}, 12);
            }
            if (now.goal) go(*object, *now.goal, 1.5, 0.45);
            else project_->direct(object->id, Errand{});
        } else {
            go(*object, one.place, 1.2, 0.7);
        }
        return true;
    }
    void bring(const PlacedObject& object, const Vec3& to, int within = 6) {
        const BlockGrid* grid = blocks_->find(scene_);
        const auto feet = grid ? openGround(*grid, to.x + between(-3, 3), to.z + between(-3, 3), static_cast<int>(to.y), within) : std::nullopt;
        if (!feet) return;
        Placement place = scene()->placement(object.id);
        place.position = {feet->x, feet->y + physics_->body(scene_, object.id).size.y / 2 + 0.05, feet->z};
        scene()->place(object.id, place);
    }
    // A young one becomes a large one, with the same name and owner.
    void grow(const std::string& name) {
        Companion* one = named(name);
        const PlacedObject* object = thereIs(name);
        const Kind* kind = one ? kindOf(*one) : nullptr;
        if (!kind || !object || kind->growsInto.empty()) return;
        const Kind into = kinds_.at(kind->growsInto);
        const ObjectId before = object->id; // making one moves the others in memory
        const std::string made = make(into.name, at(*object));
        if (made.empty()) return;
        const Companion old = *one;
        erase(static_cast<std::size_t>(one - all_.data()));
        Companion& now = add(into, made, old.owner);
        now.name = old.name;
        now.order = old.order;
        now.place = old.place;
        run("disappear", before);
    }

    // ---- Villages with golems of their own ----

    void lookAfterVillages(const std::vector<std::pair<std::string, Vec3>>& around) {
        for (auto& [village, left] : broken_) left -= villagesEvery;
        std::erase_if(broken_, [](const auto& one) { return one.second <= 0; });
        if (std::none_of(kinds_.begin(), kinds_.end(), [](const auto& one) { return !one.second.races.empty(); })) return;
        for (const auto& [player, place] : around) {
            const auto village = people_->villageAt(place, villageWithin);
            if (!village || village->people.empty() || broken_.contains(village->id)) continue;
            std::map<std::string, int> races;
            for (const auto& one : village->people) ++races[one.race];
            const std::string race = std::max_element(races.begin(), races.end(), [](const auto& a, const auto& b) { return a.second < b.second; })->first;
            for (const auto& [name, kind] : kinds_) {
                if (!isIn(race, kind.races)) continue;
                const auto there = std::count_if(all_.begin(), all_.end(), [&, &kindName = name](const Companion& one) { return one.village == village->id && one.kind == kindName; });
                const int wanted = std::min(static_cast<int>(static_cast<double>(village->people.size()) / kind.oneFor), kind.most);
                if (there >= wanted) continue;
                // On the ground near somebody who is there now, because the land has to be there as well.
                for (const auto& [object, person] : people_->here()) {
                    if (!person.id.starts_with(village->id + " ") || !scene()->has(object)) continue;
                    const std::string made = make(name, scene()->placement(object).position);
                    if (made.empty()) break;
                    Companion& one = add(kind, made, "", village->id);
                    if (const auto numbers = piecesOf(village->id, ' '); numbers.size() >= 2) {
                        one.place.y = village->of.middle.y;
                        one.place.x = numberIn(numbers[0]).value_or(one.place.x);
                        one.place.z = numberIn(numbers[1]).value_or(one.place.z);
                    }
                    break;
                }
            }
        }
    }

    // ---- Menus, on the computer of each player ----

    // Something for everybody who wants it: the player pays here, and the host does the rest.
    void ask(const std::string& object, const std::string& what, const std::string& more = "") {
        if (guest()) network_->send(channel, what + ";" + network_->nameThere(object) + ";" + more);
        else decided(object, what, more, "");
    }
    void show(ObjectId object) {
        const std::string name = nameOf(object);
        const PlacedObject* there = thereIs(name);
        const Companion* one = of(object);
        const auto found = there ? kinds_.find(there->data->name) : kinds_.end();
        if (found == kinds_.end()) return;
        const Kind& kind = found->second;
        if (one && !isMine(one)) return interface_->say(calledOf(*one) + ": " + (one->village.empty() ? say("It belongs to somebody else") : say("It looks after this village")));
        if (!one) return showWild(kind, name, object);
        MenuData menu{.title = calledOf(*one), .pauses = false};
        menu.refill = [this, name](MenuData& data) { fillMenu(data, name); };
        menu.again = 0.5;
        interface_->open(std::move(menu));
    }
    void showWild(const Kind& kind, const std::string& name, ObjectId object) {
        MenuData menu{.title = titleOf(kind.name), .pauses = false};
        for (const auto& line : kind.wildDoes) menu.choices.push_back(doing(line, name));
        if (trusts(kind, object)) {
            menu.choices.push_back({say("Come with me"), [this, name, what = kind.name] {
                if (!enough(what)) return interface_->say(say("You have as many companions as you can lead"));
                ask(name, "claim");
            }});
        } else if (kind.eats.empty()) {
            menu.text = say("Nobody can tame this");
        } else if (!isSo(kind.needs, object)) {
            menu.text = say("You do not know enough about these creatures yet");
        } else {
            menu.text = say("It likes") + ": ";
            for (std::size_t i = 0; i < kind.eats.size(); ++i) menu.text += (i == 0 ? "" : ", ") + say(gameplay_->items().at(kind.eats[i]).title);
            for (const auto& item : kind.eats) {
                if (gameplay_->count(item) < 1) continue;
                menu.choices.push_back({say("Give it") + " " + say(gameplay_->items().at(item).title) + " (" + std::to_string(gameplay_->count(item)) + ")", [this, name, item, object, what = kind.name, chance = kind.chance * (1 + sumOr("trust", 0) / 100)] {
                    if (!enough(what)) return interface_->say(say("You have as many companions as you can lead"));
                    if (gameplay_->count(item) < 1 || !thereIs(name)) return;
                    (void)gameplay_->give(item, -1);
                    if (between(0, 1) < chance) ask(name, "tame");
                    else interface_->say(say("It eats, and does not trust you yet"));
                    if (project_ && thereIs(name)) show(object); // for one more
                }});
            }
        }
        interface_->open(std::move(menu));
    }
    // Whether it goes along with whoever asks: nobody has to tame it, or somebody did by riding it.
    [[nodiscard]] bool trusts(const Kind& kind, ObjectId object) const { return kind.free || commands_->read("mount tame", doer(object)).value_or("no") == "yes"; }
    [[nodiscard]] MenuChoice doing(const std::pair<std::string, std::string>& line, const std::string& name) const {
        return {say(line.first), [this, name, commands = line.second] {
            if (const PlacedObject* object = thereIs(name)) run(commands, object->id);
        }};
    }
    void fillMenu(MenuData& menu, const std::string& name) {
        menu.choices.clear();
        const Companion* one = named(name);
        const PlacedObject* object = thereIs(name);
        const Kind* kind = one ? kindOf(*one) : nullptr;
        if (!kind || !object || !isMine(one)) {
            menu.text = say("It is gone");
            return;
        }
        const double life = gameplay_->value("life", name), most = mostLife(*one);
        menu.title = calledOf(*one);
        menu.text = say("Life") + " " + std::to_string(std::lround(life)) + " / " + std::to_string(std::lround(most));
        if (kind->hits > 0) menu.text += ".  " + say("Damage") + " " + textOf(std::max(kind->hits + sumOf(*one, &Part::hits), 0.0));
        if (!kind->growsInto.empty()) menu.text += ".  " + say("Grown up in") + " " + minutes(kind->growsAfter - one->age);
        for (const auto& line : kind->does) menu.choices.push_back(doing(line, name));
        for (const auto& [order, title] : {std::pair{"follow", "Come with me"}, std::pair{"stay", "Stay here"}, std::pair{"guard", "Guard this place"}, std::pair{"wander", "Walk around here"}}) {
            if (std::string(order) == "guard" && kind->hits <= 0) continue;
            menu.choices.push_back({(one->order == order ? "> " : "") + say(title), [this, name, order = std::string(order)] { ask(name, "order", order); }, false});
        }
        for (const auto& item : kind->eats) {
            if (gameplay_->count(item) < 1 || life >= most) continue;
            menu.choices.push_back({say("Feed it") + ": " + say(gameplay_->items().at(item).title) + " (" + std::to_string(gameplay_->count(item)) + ")", [this, name, item] {
                if (gameplay_->count(item) < 1) return;
                (void)gameplay_->give(item, -1);
                ask(name, "feed");
            }, false});
        }
        if (kind->gives) {
            const std::string what = std::to_string(kind->gives->count) + " " + say(gameplay_->items().at(kind->gives->item).title);
            MenuChoice line{one->gives <= 0 ? say("Take") + " " + what : what + " " + say("in") + " " + minutes(one->gives), [this, name, taken = kind->whenTaken] {
                ask(name, "take");
                if (const PlacedObject* from = thereIs(name)) run(taken, from->id);
            }, false};
            line.dim = one->gives > 0;
            menu.choices.push_back(std::move(line));
        }
        if (!kind->young.empty()) {
            const Companion* other = partner(*one);
            const auto food = std::find_if(kind->eats.begin(), kind->eats.end(), [&](const std::string& item) { return gameplay_->count(item) >= kind->feast; });
            const bool fed = kind->feast == 0 || food != kind->eats.end();
            const std::string what = kind->feast == 0 ? "" : "   " + (fed ? std::to_string(kind->feast) + " " + say(gameplay_->items().at(*food).title) : say("needs") + " " + std::to_string(kind->feast) + " " + say("of what it eats"));
            MenuChoice line{say("Have young ones") + (one->rests > 0 ? "   " + say("in") + " " + minutes(one->rests) : other ? what : "   " + say("needs another one that is near and rested")), [this, name, young = kind->young, count = kind->feast, item = fed && kind->feast > 0 ? *food : std::string()] {
                if (!enough(young)) return interface_->say(say("You have as many companions as you can lead"));
                if (!item.empty() && gameplay_->count(item) < count) return;
                if (!item.empty()) (void)gameplay_->give(item, -count);
                ask(name, "breed");
            }, false};
            line.dim = one->rests > 0 || !other || !fed;
            menu.choices.push_back(std::move(line));
        }
        if (kind->room > 0) {
            menu.choices.push_back({say("Parts") + "   " + std::to_string(one->parts.size()) + " / " + std::to_string(kind->room), [this, name] { showParts(name); }, false});
        }
        MenuChoice called{say("Name")};
        called.value = [this, name] { const Companion* now = named(name); return now ? now->name : std::string(); };
        called.typed = [this, name](const std::string& text) { ask(name, "name", cleanName(text)); };
        called.longest = longestName;
        called.closes = false;
        menu.choices.push_back(std::move(called));
        if (!kind->item.empty()) menu.choices.push_back({say("Take it apart and along"), [this, name] { ask(name, "pack"); }});
        menu.choices.push_back({say("Let it go"), [this, name] { ask(name, "free"); }});
    }
    [[nodiscard]] static std::string minutes(double seconds) { return std::to_string(static_cast<int>(std::ceil(std::max(seconds, 0.0) / 60))) + " min"; }
    // What this part does, such as "+20 life, 10% faster".
    [[nodiscard]] std::string aboutPart(const Part& part) const {
        std::string all;
        const auto more = [&](double number, const std::string& what, const char* unit = "") {
            if (number != 0) all += (all.empty() ? "" : ", ") + std::string(number > 0 ? "+" : "") + textOf(number) + unit + " " + say(what);
        };
        more(part.life, "life");
        more(part.hits, "damage");
        more(part.reach, "reach");
        more(part.faster, "speed", "%");
        more(part.quicker, "speed of blows", "%");
        more(part.mends, "life each second");
        more(part.armor, "armor");
        more(part.carries, "that it carries");
        return all;
    }
    void showParts(const std::string& name) {
        MenuData menu{.title = say("Parts"), .pauses = false};
        menu.refill = [this, name](MenuData& data) {
            data.choices.clear();
            const Companion* one = named(name);
            const Kind* kind = one ? kindOf(*one) : nullptr;
            if (!kind) return;
            for (const auto& item : one->parts) {
                const auto part = pieces_.find(item);
                if (part == pieces_.end()) continue;
                data.choices.push_back({say("Take off") + ": " + say(gameplay_->items().at(item).title) + "   " + aboutPart(part->second), [this, name, item = item] { ask(name, "part off", item); }, false});
            }
            for (const auto& [item, part] : pieces_) {
                if (gameplay_->count(item) < 1 || !isIn(one->kind, part.fits)) continue;
                MenuChoice line{say("Put on") + ": " + say(gameplay_->items().at(item).title) + "   " + aboutPart(part), [this, name, item = item] {
                    if (gameplay_->count(item) < 1 || !partGoesOn(named(name), item)) return;
                    (void)gameplay_->give(item, -1);
                    ask(name, "part on", item);
                }, false};
                line.dim = !partGoesOn(one, item);
                data.choices.push_back(std::move(line));
            }
            data.text = data.choices.empty() ? say("You have no part that goes on this one") : "";
        };
        menu.again = 0.5;
        interface_->open(std::move(menu));
    }
    [[nodiscard]] bool partGoesOn(const Companion* one, const std::string& item) const {
        const Kind* kind = one ? kindOf(*one) : nullptr;
        const auto part = pieces_.find(item);
        if (!kind || part == pieces_.end() || !isIn(one->kind, part->second.fits) || static_cast<int>(one->parts.size()) >= kind->room) return false;
        return std::none_of(one->parts.begin(), one->parts.end(), [&](const std::string& other) { return pieces_.contains(other) && pieces_.at(other).slot == part->second.slot; });
    }
    [[nodiscard]] const Companion* partner(const Companion& one) const {
        const PlacedObject* object = thereIs(one.object);
        for (const auto& other : all_) {
            if (!object || &other == &one || other.kind != one.kind || !other.village.empty() || other.owner != one.owner || other.rests > 0) continue;
            if (const PlacedObject* there = thereIs(other.object); there && away(at(*there), at(*object)) <= pairsWithin) return &other;
        }
        return nullptr;
    }
    void showAll() {
        MenuData menu{.title = say("Companions"), .text = sums_.contains("most") ? std::to_string(countOf(own(), true)) + " / " + std::to_string(static_cast<int>(std::floor(sumOr("most", 0)))) : std::string(), .pauses = false};
        for (const auto& one : all_) {
            const PlacedObject* object = thereIs(one.object);
            if (!isMine(&one) || !object) continue;
            const double far_ = scene()->has(project_->player()) ? away(at(*object), scene()->placement(project_->player()).position) : 0;
            menu.choices.push_back({calledOf(one) + "   " + std::to_string(std::lround(gameplay_->value("life", one.object))) + " / " + std::to_string(std::lround(mostLife(one))) + "   " + std::to_string(std::lround(far_)) + " m", [this, name = one.object] { ask(name, "order", "follow"); }});
        }
        if (menu.choices.empty()) menu.text = say("You have none. Give a creature something that it likes");
        else menu.text += "   " + say("Choose one to call it");
        interface_->open(std::move(menu));
    }

    // ---- What the host decides ----

    void decided(const std::string& object, const std::string& what, const std::string& more, const std::string& player) {
        const PlacedObject* there = thereIs(object);
        if (!there) return;
        std::vector<std::function<void()>> after;
        Companion* one = named(object);
        const auto found = kinds_.find(there->data->name);
        if (found == kinds_.end()) return;
        const Kind kind = found->second;
        if (what == "tame" || what == "claim") {
            if (one || (what == "claim") != trusts(kind, there->id)) return;
            add(kind, object, player);
            project_->direct(there->id, Errand{});
            tell(player, "tamed;" + kind.name, after);
        } else if (one && one->village.empty() && one->owner == player) {
            Now& now = now_[static_cast<std::size_t>(one - all_.data())];
            if (what == "order" && (more == "follow" || more == "stay" || more == "guard" || more == "wander")) {
                one->order = more;
                one->place = at(*there);
                now.goal.reset();
                now.waits = 0;
            } else if (what == "feed") {
                gameplay_->setValue("life", std::min(gameplay_->value("life", object) + kind.heals, mostLife(*one)), object);
            } else if (what == "name") {
                one->name = cleanName(more);
            } else if (what == "take" && kind.gives && one->gives <= 0) {
                one->gives = kind.givesEvery;
                tell(player, "give;" + kind.gives->item + ";" + std::to_string(kind.gives->count), after);
            } else if (what == "breed" && !kind.young.empty() && one->rests <= 0) {
                const Companion* other = partner(*one);
                if (!other) return;
                const std::string second = other->object;
                one->rests = kind.rests;
                named(second)->rests = kind.rests;
                const Kind young = kinds_.at(kind.young);
                if (const std::string made = make(young.name, at(*there)); !made.empty()) {
                    add(young, made, player);
                    tell(player, "young;" + kind.name, after);
                }
            } else if (what == "part on" && partGoesOn(one, more)) {
                one->parts.push_back(more);
                gameplay_->setValue("life", std::min(gameplay_->value("life", object) + std::max(pieces_.at(more).life, 0.0), mostLife(*one)), object);
            } else if (what == "part off" && isIn(more, one->parts)) {
                one->parts.erase(std::find(one->parts.begin(), one->parts.end(), more));
                gameplay_->setValue("life", std::min(gameplay_->value("life", object), mostLife(*one)), object);
                tell(player, "give;" + more + ";1", after);
            } else if (what == "pack" && !kind.item.empty()) {
                for (const auto& part : one->parts) tell(player, "give;" + part + ";1", after);
                tell(player, "give;" + kind.item + ";1", after);
                erase(static_cast<std::size_t>(one - all_.data()));
                after.push_back([this, object] {
                    if (const PlacedObject* gone = thereIs(object)) run("disappear", gone->id);
                });
            } else if (what == "free") {
                for (const auto& part : one->parts) tell(player, "give;" + part + ";1", after);
                erase(static_cast<std::size_t>(one - all_.data()));
                project_->direct(there->id, std::nullopt);
            }
        }
        untilInform_ = 0;
        for (const auto& next : after) {
            if (project_ && scene()) next();
        }
    }

    // ---- With others ----

    // What somebody gets to know, such as "tamed;wolf" and "give;wool;2".
    void tell(const std::string& player, const std::string& text, std::vector<std::function<void()>>& after) {
        after.push_back([this, player, text] {
            if (player.empty()) return hear(text);
            for (const auto& one : network_->players()) {
                if (one.name == player && one.number != network_->number()) network_->send(channel, text, one.number);
            }
        });
    }
    void hear(const std::string& text) {
        const auto all = piecesOf(text, ';');
        if (all.size() < 2) return;
        const auto kind = kinds_.find(all[1]);
        if (all[0] == "lost") interface_->say(all[1] + ": " + say("It is dead"));
        if (all[0] == "give" && all.size() == 3 && gameplay_->knowsItem(all[1])) (void)gameplay_->give(all[1], static_cast<int>(std::clamp(numberIn(all[2]).value_or(0), 0.0, 999.0)));
        if (kind == kinds_.end()) return;
        if (all[0] == "tamed") {
            interface_->close();
            interface_->say(titleOf(kind->first) + ": " + say(kind->second.free ? "It follows you" : "It trusts you now, and follows you"));
            run(kind->second.whenTamed);
        }
        if (all[0] == "young") {
            interface_->say(titleOf(kind->first) + ": " + say("There is a young one"));
            run(kind->second.whenYoung);
        }
    }
    [[nodiscard]] static std::string written(const Companion& one, bool rounded) {
        const auto number = [&](double value) { return textOf(rounded ? std::ceil(value / 15) * 15 : std::round(value * 10) / 10); };
        std::string parts;
        for (const auto& part : one.parts) parts += part + "/";
        return one.object + ";" + one.kind + ";" + one.owner + ";" + one.village + ";" + one.order + ";" + textOf(std::round(one.place.x)) + " " + textOf(std::round(one.place.y)) + " " + textOf(std::round(one.place.z)) + ";" + one.name + ";" + parts + ";" + textOf(one.life) + ";" + number(one.age) + ";" + number(one.rests) + ";" + number(one.gives) + ";";
    }
    [[nodiscard]] static std::optional<Companion> readFrom(const std::string& text) {
        const auto all = piecesOf(text, ';', true);
        if (all.size() < 12) return std::nullopt;
        Companion one{.object = all[0], .kind = all[1], .owner = all[2], .village = all[3], .order = all[4], .name = cleanName(all[6]), .parts = piecesOf(all[7], '/')};
        const auto place = piecesOf(all[5], ' ');
        if (place.size() != 3) return std::nullopt;
        one.place = {numberIn(place[0]).value_or(0), numberIn(place[1]).value_or(0), numberIn(place[2]).value_or(0)};
        one.life = numberIn(all[8]).value_or(1);
        one.age = numberIn(all[9]).value_or(0);
        one.rests = numberIn(all[10]).value_or(0);
        one.gives = numberIn(all[11]).value_or(0);
        return one;
    }
    void inform(double seconds) {
        if ((untilInform_ -= seconds) > 0 || network_->role() != NetworkRole::host || network_->players().size() < 2) return;
        untilInform_ = informsEvery;
        std::string numbers = "all";
        for (std::size_t i = 0; i < all_.size(); ++i) {
            numbers += ";" + std::to_string(now_[i].number);
            const std::string text = "is;" + std::to_string(now_[i].number) + ";" + written(all_[i], true);
            std::string& last = last_[now_[i].number];
            // Now and then also when nothing changed, for those who came later.
            if (last == text && between(0, 1) > 0.2) continue;
            network_->send(channel, last = text);
        }
        if (numbers != told_ || between(0, 1) < 0.2) network_->send(channel, told_ = numbers);
    }
    void fromHost(const std::string& text) {
        const auto all = piecesOf(text, ';', true);
        if (all.empty()) return;
        if (all[0] == "is" && all.size() > 3) {
            const int number = static_cast<int>(numberIn(all[1]).value_or(0));
            auto one = readFrom(text.substr(all[0].size() + all[1].size() + 2));
            if (!one) return;
            one->object = network_->nameHere(one->object);
            for (std::size_t i = 0; i < now_.size(); ++i) {
                if (now_[i].number != number) continue;
                all_[i] = std::move(*one);
                return;
            }
            all_.push_back(std::move(*one));
            now_.push_back({.number = number});
        } else if (all[0] == "all") {
            for (std::size_t i = 0; i < now_.size();) {
                if (std::find(all.begin() + 1, all.end(), std::to_string(now_[i].number)) != all.end()) ++i;
                else erase(i);
            }
        } else hear(text);
    }
    void fromGuest(int number, const std::string& text) {
        const auto all = piecesOf(text, ';', true);
        const ObjectId figure = network_->figure(number);
        if (all.size() < 2 || figure == 0 || !scene()->has(figure)) return;
        std::string player;
        for (const auto& one : network_->players()) {
            if (one.number == number) player = one.name;
        }
        if (player.empty()) return;
        const Vec3 there = scene()->placement(figure).position;
        if (all[0] == "new") {
            (void)join(all[1], there, player);
            return;
        }
        if (all[0] == "leads" && all.size() > 2) {
            leading_[player] = {std::clamp(numberIn(all[1]).value_or(1), 0.0, 100.0), std::clamp(numberIn(all[2]).value_or(1), 0.0, 100.0)};
            return;
        }
        const PlacedObject* object = thereIs(all[1]);
        // One can call them from anywhere, and do everything else only next to them.
        if (!object || (all[0] != "order" && away(there, at(*object)) > talksWithin * 2)) return;
        decided(all[1], all[0], all.size() > 2 ? all[2] : "", player);
    }

    World* world_ = nullptr;
    Physics* physics_ = nullptr;
    Blocks* blocks_ = nullptr;
    Commands* commands_ = nullptr;
    Interface* interface_ = nullptr;
    Gameplay* gameplay_ = nullptr;
    Creatures* creatures_ = nullptr;
    Network* network_ = nullptr;
    Factions* factions_ = nullptr;
    People* people_ = nullptr;
    Names* names_ = nullptr;
    MessageBus* messages_ = nullptr;
    GameParts* parts_ = nullptr;
    Project* project_ = nullptr;
    Subscription heard_;
    std::string scene_;
    std::map<std::string, std::string> sums_;  // of [companions], by their keys
    std::map<std::string, Leading> leading_;   // by the names of players
    std::map<std::string, Kind> kinds_;
    std::map<std::string, Part> pieces_;
    std::vector<Companion> all_;
    std::vector<Now> now_; // one for each of those. A guest only knows their numbers
    std::map<int, std::string> last_;
    std::vector<std::pair<int, std::string>> asked_; // by guests, since the last tick
    std::map<std::string, std::string> called_; // what is above each object
    std::map<std::string, double> broken_;      // villages that lost one, and the seconds until the next
    std::string told_;
    bool kept_ = false;
    int number_ = 0;
    double sinceLook_ = 0, untilInform_ = 0, untilVillages_ = 0;
    std::mt19937 random_{std::random_device{}()};
};

} // namespace

std::unique_ptr<Module> makeCompanions() { return std::make_unique<CompanionsModule>(); }

} // namespace accursed
