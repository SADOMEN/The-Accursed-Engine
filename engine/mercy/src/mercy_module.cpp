// Made by AI
#include "accursed/mercy/mercy.hpp"

#include <algorithm>
#include <array>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <vector>

#include "accursed/commands/commands.hpp"
#include "accursed/interface/interface.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/magic/magic.hpp"
#include "accursed/names/names.hpp"
#include "accursed/project/game_part.hpp"
#include "accursed/project/text_file.hpp"

namespace accursed {

namespace {

// ---- Numbers worth changing ----
constexpr double remembers = 0.25; // seconds that an answer about a creature is used again

constexpr std::array<Harm, 3> ways{Harm::weapon, Harm::spell, Harm::helper};
const std::array<std::string, 3> wayNames{"weapons", "spells", "helpers"};
std::size_t numberOf(Harm how) { return static_cast<std::size_t>(how); }

std::vector<std::string> namesIn(const std::string& text) {
    std::vector<std::string> all;
    std::istringstream pieces(text);
    for (std::string piece; std::getline(pieces, piece, ',');) {
        if (const std::string name = trimmed(piece); !name.empty()) all.push_back(name);
    }
    return all;
}

struct Friends { // [friends]
    std::string name, title, when, whenSpell, file;
    int line = 0;
    std::vector<std::string> creatures; // names of objects, or of their 'group'
    bool peaceful = false;              // only those that attack nobody
    bool always = false;                // also while they come after the player
    std::array<bool, 3> spared{};
};

class MercyModule final : public Module, public Mercies, public Mercy, public GamePart {
public:
    ModuleInfo info() const override {
        return {"AI_accursed-mercy", {0, 1}, {{"mercy", {1, 0}}},
                {{"commands", {1, 0}}, {"interface", {1, 0}}, {"names", {1, 0}}, {"magic", {1, 0}}, {"game parts", {1, 2}}}};
    }

    void start(Kernel& kernel) override {
        commands_ = &kernel.get<Commands>();
        interface_ = &kernel.get<Interface>();
        names_ = &kernel.get<Names>();
        parts_ = &kernel.get<GameParts>();
        parts_->add(*this);
        heard_ = kernel.messages().subscribe<SpellHurts>([this](const SpellHurts& message) {
            const PlacedObject* object = objectOf(message.object);
            const Friends* group = object ? friendsOf(*object) : nullptr;
            if (group && !group->whenSpell.empty() && !hostile(*object)) (void)commands_->run(std::string(group->whenSpell), {scene_, project_->player(), object->id});
        });
        const auto nothing = [](const std::string& rest) {
            if (!rest.empty()) throw CommandError("'" + rest + "' does not belong here");
        };
        commands_->add({"friendly fire", "friendly fire: turns it on or off. While it is off, weapons and spells go past friends", [this](const std::string&, const Doer&) {
            setFriendlyFire(!on_);
            interface_->say(say(on_ ? "Friendly fire is on: you can hurt everybody" : "Friendly fire is off: you do not hurt your friends"));
        }, nothing});
        commands_->add({"choose friends", "choose friends: shows whom weapons, spells and helpers of the player hurt", [this](const std::string&, const Doer&) { show(); }, nothing});
        commands_->addReader([this](const std::string& name, const Doer&) -> std::optional<std::string> {
            if (!there_ || name != "friendly fire") return std::nullopt;
            return on_ ? "yes" : "no";
        });
        kernel.provide<Mercies>(*this);
    }
    void stop() noexcept override {
        heard_.reset();
        parts_->remove(*this);
        groups_.clear();
        known_.clear();
        project_ = nullptr;
    }

    // ---- The contracts ----

    bool friendlyFire() const override { return on_; }
    void setFriendlyFire(bool on) override {
        on_ = on;
        known_.clear();
    }
    bool spares(const std::string& friends, Harm how) const override {
        const auto found = std::find_if(groups_.begin(), groups_.end(), [&](const Friends& one) { return one.name == friends; });
        return found != groups_.end() && sparesGroup(*found, how);
    }
    void setSpares(const std::string& friends, Harm how, bool spared) override {
        chosen_[friends][numberOf(how)] = choiceOf(spared);
        known_.clear();
    }
    void setSparesKind(const std::string& object, Harm how, std::optional<bool> spared) override {
        kinds_[object][numberOf(how)] = choiceOf(spared);
        known_.clear();
    }

    std::optional<bool> spares(ObjectId id, Harm how) const override {
        if (!there_ || !project_) return std::nullopt;
        auto& all = known_[id];
        auto& answer = all[numberOf(how)];
        if (!answer) {
            const PlacedObject* object = objectOf(id);
            answer = Answer{object ? decide(*object, how) : std::nullopt};
        }
        return answer->spared;
    }

    // ---- As a part of the game ----

    std::vector<std::string> sections() const override { return {"mercy", "friends"}; }
    void load(const GameData& game) override {
        bool there = false, starts = false;
        std::string never, file;
        int at = 0;
        std::vector<Friends> groups;
        for (const auto& [scene, section] : game.others) {
            if (section.kind != "mercy" && section.kind != "friends") continue;
            const auto wrong = [&section = section](const std::string& what) { throw ProjectError(section.file, section.line, what); };
            Fields fields(section);
            if (section.kind == "mercy") {
                if (there) wrong("There can only be one [mercy]");
                there = true;
                starts = fields.yes("on", false);
                never = fields.text("never", "");
                file = section.file;
                at = section.line;
            } else {
                if (section.name.empty() || section.name.find('/') != std::string::npos) wrong("This needs a name without a /, such as [friends villagers]");
                if (std::any_of(groups.begin(), groups.end(), [&, &name = section.name](const Friends& one) { return one.name == name; })) wrong("There are two of these named '" + section.name + "'");
                Friends made{.name = section.name, .title = fields.text("title", section.name), .when = fields.text("when", ""), .whenSpell = fields.text("when spell", ""), .file = section.file, .line = section.line};
                made.creatures = namesIn(fields.text("creatures", ""));
                made.peaceful = fields.yes("peaceful", false);
                made.always = fields.yes("always", false);
                for (const auto& way : namesIn(fields.text("spared from", ""))) {
                    const auto found = std::find(wayNames.begin(), wayNames.end(), way);
                    if (found == wayNames.end()) wrong("'spared from' can have weapons, spells and helpers");
                    made.spared[static_cast<std::size_t>(found - wayNames.begin())] = true;
                }
                for (const auto& name : made.creatures) {
                    const bool known = std::any_of(game.scenes.begin(), game.scenes.end(), [&](const auto& one) {
                        return std::any_of(one.second.objects.begin(), one.second.objects.end(), [&](const ObjectData& object) { return object.name == name || object.group == name; });
                    });
                    if (!known) wrong("There is no [object " + name + "], and none has that 'group'");
                }
                groups.push_back(std::move(made));
            }
            fields.finish();
        }
        if (!there && !groups.empty()) throw ProjectError(groups.front().file, groups.front().line, "[friends] need a [mercy]");
        there_ = there;
        starts_ = starts;
        never_ = never;
        file_ = file;
        line_ = at;
        groups_ = std::move(groups);
        known_.clear();
    }
    void check(const GameData&) override {
        const auto look = [&](const std::string& line, const std::string& file, int at) {
            try {
                if (!line.empty()) commands_->check(line);
            } catch (const std::exception& problem) {
                throw ProjectError(file, at, problem.what());
            }
        };
        if (!never_.empty()) look("if " + never_ + ": pause", file_, line_);
        for (const auto& one : groups_) {
            if (!one.when.empty()) look("if " + one.when + ": pause", one.file, one.line);
            look(one.whenSpell, one.file, one.line);
        }
    }
    void enter(Project& project, const RunningScene& scene) override {
        project_ = &project;
        project.useMercy(this); // the project starts last of all
        scene_ = scene.name;
        on_ = starts_;
        chosen_.clear();
        kinds_.clear();
        known_.clear();
    }
    void leave() override {
        if (project_) project_->useMercy(nullptr);
        project_ = nullptr;
        scene_.clear();
        known_.clear();
    }
    void save(SaveData& to) const override {
        if (!there_) return;
        auto& mine = to["friendly fire"];
        mine["on"] = on_ ? "yes" : "no";
        const auto write = [&](const char* what, const auto& all) {
            for (const auto& [name, each] : all) {
                for (std::size_t i = 0; i < each.size(); ++i) {
                    if (each[i] != Choice::none) mine[std::string(what) + "/" + name + "/" + wayNames[i]] = each[i] == Choice::spared ? "spared" : "hurt";
                }
            }
        };
        write("friends", chosen_);
        write("kind", kinds_);
    }
    void restore(const SaveData& from) override {
        known_.clear();
        const auto found = from.find("friendly fire");
        if (found == from.end()) return;
        for (const auto& [key, value] : found->second) {
            if (key == "on") on_ = value == "yes";
            const auto first = key.find('/'), last = key.rfind('/');
            if (first == std::string::npos || first == last) continue;
            const auto way = std::find(wayNames.begin(), wayNames.end(), key.substr(last + 1));
            if (way == wayNames.end()) continue;
            auto& all = key.starts_with("kind/") ? kinds_ : chosen_;
            all[key.substr(first + 1, last - first - 1)][static_cast<std::size_t>(way - wayNames.begin())] = choiceOf(value == "spared");
        }
    }
    void tick(double seconds) override {
        if ((sinceClear_ += seconds) < remembers) return;
        sinceClear_ = 0;
        known_.clear();
    }

private:
    struct Answer {
        std::optional<bool> spared;
    };
    enum class Choice : unsigned char { none, hurt, spared }; // none is as usual
    using Choices = std::map<std::string, std::array<Choice, 3>>;
    [[nodiscard]] static Choice choiceOf(std::optional<bool> spared) { return !spared ? Choice::none : *spared ? Choice::spared : Choice::hurt; }
    [[nodiscard]] static std::optional<bool> answerOf(Choice choice) { return choice == Choice::none ? std::nullopt : std::optional(choice == Choice::spared); }

    [[nodiscard]] std::string say(const std::string& text) const { return interface_->translate(text); }
    [[nodiscard]] const PlacedObject* objectOf(ObjectId id) const {
        if (!project_ || id == 0) return nullptr;
        for (const auto& one : project_->objects()) {
            if (one.id == id) return one.data ? &one : nullptr;
        }
        return nullptr;
    }
    [[nodiscard]] bool isSo(const std::string& condition, ObjectId object) const {
        try {
            return commands_->isSo(condition, {scene_, project_->player(), object});
        } catch (const std::exception&) {
            return false;
        }
    }
    [[nodiscard]] bool hostile(const PlacedObject& object) const {
        return object.data->chases > 0 && (object.data->chasesWhen.text.empty() || isSo(object.data->chasesWhen.text, object.id));
    }
    [[nodiscard]] static bool attacks(const ObjectData& data) {
        return std::any_of(data.others.begin(), data.others.end(), [](const Setting& one) { return one.key == "attack"; });
    }
    [[nodiscard]] bool isOf(const Friends& group, const PlacedObject& object) const {
        if (!group.creatures.empty() && std::none_of(group.creatures.begin(), group.creatures.end(), [&](const std::string& name) { return name == object.data->name || name == object.data->group; })) return false;
        if (group.peaceful && attacks(*object.data)) return false;
        return group.when.empty() || isSo(group.when, object.id);
    }
    [[nodiscard]] const Friends* friendsOf(const PlacedObject& object) const {
        for (const auto& one : groups_) {
            if (isOf(one, object)) return &one;
        }
        return nullptr;
    }
    [[nodiscard]] bool sparesGroup(const Friends& group, Harm how) const {
        const auto found = chosen_.find(group.name);
        return found == chosen_.end() ? group.spared[numberOf(how)] : answerOf(found->second[numberOf(how)]).value_or(group.spared[numberOf(how)]);
    }
    // Empty when nothing here is about it.
    [[nodiscard]] std::optional<bool> decide(const PlacedObject& object, Harm how) const {
        if (!object.data->npc || object.data->hit.text.empty()) return std::nullopt; // nobody can hurt it anyway
        if (!never_.empty() && isSo(never_, object.id)) return true;
        if (on_ && how != Harm::helper) return false; // nobody aims a helper, so these still go by the choices
        const Friends* group = friendsOf(object);
        if (group && group->always) return sparesGroup(*group, how);
        if (const auto kind = kinds_.find(object.data->name); kind != kinds_.end() && kind->second[numberOf(how)] != Choice::none) return answerOf(kind->second[numberOf(how)]);
        if (hostile(object)) return false;
        if (group) return sparesGroup(*group, how);
        return std::nullopt;
    }

    // ---- The screen ----

    [[nodiscard]] std::string about(const std::array<bool, 3>& spared) const {
        std::string all;
        for (std::size_t i = 0; i < spared.size(); ++i) {
            if (spared[i]) all += (all.empty() ? "" : ", ") + say(wayNames[i]);
        }
        if (all.empty()) return say("You can hurt them");
        return spared[0] && spared[1] && spared[2] ? say("Safe") : say("Safe from") + " " + all;
    }
    [[nodiscard]] static std::string wayTitle(Harm how) { return how == Harm::weapon ? "Weapons, arrows and fists" : how == Harm::spell ? "Spells" : "Summoned helpers"; }

    void show() {
        if (!there_ || !project_) return;
        // What the player looked at when they opened this.
        const PlacedObject* before = objectOf(names_->shown().object);
        const std::string looked = before && before->data->npc && !before->data->hit.text.empty() ? names_->titleOf(before->data->name) : "";
        MenuData menu{.title = say("Friends and foes"), .text = say("Whom you do not hurt. Who attacks you is never safe, except your own creatures")};
        menu.refill = [this, looked](MenuData& data) {
            data.choices.clear();
            MenuChoice fire{say("Friendly fire"), [this] { setFriendlyFire(!on_); }, false};
            fire.value = [this] { return say(on_ ? "On: weapons and spells hurt everybody" : "Off"); };
            data.choices.push_back(std::move(fire));
            for (const auto& group : groups_) {
                MenuChoice line{say(group.title), [this, name = group.name] { showFriends(name); }, false};
                line.value = [this, name = group.name] {
                    return about({spares(name, Harm::weapon), spares(name, Harm::spell), spares(name, Harm::helper)});
                };
                data.choices.push_back(std::move(line));
            }
            if (!looked.empty()) data.choices.push_back({say("What you look at") + ": " + looked, [this, looked] { showKind(looked); }, false});
            data.choices.push_back({say("One kind of creature"), [this] { showKinds(); }, false});
        };
        interface_->open(std::move(menu));
    }
    void showFriends(const std::string& name) {
        const auto group = std::find_if(groups_.begin(), groups_.end(), [&](const Friends& one) { return one.name == name; });
        if (group == groups_.end()) return;
        MenuData menu{.title = say(group->title)};
        for (const Harm how : ways) {
            MenuChoice line{say(wayTitle(how)), [this, name, how] { setSpares(name, how, !spares(name, how)); }, false};
            line.value = [this, name, how] { return say(spares(name, how) ? "Spare them" : "Hurt them"); };
            menu.choices.push_back(std::move(line));
        }
        menu.choices.push_back({say("Back"), {}});
        interface_->open(std::move(menu));
    }
    // All that can be hurt here, by what players call them. Some objects share a title, such as villagers of each race.
    [[nodiscard]] std::map<std::string, std::vector<std::string>> titles() const {
        std::map<std::string, std::vector<std::string>> all;
        const auto scene = project_->game().scenes.find(scene_);
        if (scene == project_->game().scenes.end()) return all;
        for (const auto& object : scene->second.objects) {
            if (object.npc && !object.hit.text.empty()) all[names_->titleOf(object.name)].push_back(object.name);
        }
        return all;
    }
    [[nodiscard]] std::optional<bool> ofKind(const std::string& object, Harm how) const {
        const auto found = kinds_.find(object);
        return found == kinds_.end() ? std::nullopt : answerOf(found->second[numberOf(how)]);
    }
    void showKinds() {
        MenuData menu{.title = say("One kind of creature"), .text = say("What you choose for one kind counts more than its group")};
        for (const auto& [title, objects] : titles()) {
            MenuChoice line{title, [this, title = title] { showKind(title); }, false};
            line.value = [this, first = objects.front()] {
                std::string all;
                for (const Harm how : ways) {
                    if (const auto chosen = ofKind(first, how)) all += (all.empty() ? "" : ", ") + say(wayNames[numberOf(how)]) + ": " + say(*chosen ? "safe" : "hurt");
                }
                return all;
            };
            menu.choices.push_back(std::move(line));
        }
        interface_->open(std::move(menu));
    }
    void showKind(const std::string& title) {
        const auto all = titles();
        const auto found = all.find(title);
        if (found == all.end()) return;
        MenuData menu{.title = title};
        for (const Harm how : ways) {
            MenuChoice line{say(wayTitle(how)), [this, objects = found->second, how] {
                const auto now = ofKind(objects.front(), how);
                const std::optional<bool> next = !now ? std::optional(true) : *now ? std::optional(false) : std::nullopt;
                for (const auto& object : objects) setSparesKind(object, how, next);
            }, false};
            line.value = [this, first = found->second.front(), how] {
                const auto now = ofKind(first, how);
                return say(!now ? "As its group" : *now ? "Spare them" : "Hurt them");
            };
            menu.choices.push_back(std::move(line));
        }
        menu.choices.push_back({say("Back"), {}});
        interface_->open(std::move(menu));
    }

    bool there_ = false, starts_ = false, on_ = false;
    std::string never_, file_, scene_;
    int line_ = 0;
    std::vector<Friends> groups_;
    Choices chosen_, kinds_; // by [friends], and by [object]
    mutable std::map<ObjectId, std::array<std::optional<Answer>, 3>> known_;
    double sinceClear_ = 0;
    Subscription heard_;
    Commands* commands_ = nullptr;
    Interface* interface_ = nullptr;
    Names* names_ = nullptr;
    GameParts* parts_ = nullptr;
    Project* project_ = nullptr; // while a scene runs
};

} // namespace

std::unique_ptr<Module> makeMercy() { return std::make_unique<MercyModule>(); }

} // namespace accursed
