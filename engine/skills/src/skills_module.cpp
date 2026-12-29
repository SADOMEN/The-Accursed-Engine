// Made by AI
#include "accursed/skills/skills.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <sstream>
#include <utility>
#include <vector>

#include "accursed/commands/commands.hpp"
#include "accursed/interface/interface.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/project/project.hpp"

namespace accursed {

namespace {

struct SkillKind {
    std::string title, text, whenLevel; // commands
    int start = 1, most = 100;
    double first = 100;   // training for the first level
    double growth = 1.05; // how many times more each next level needs
};
struct PerkKind {
    std::string title, text, skill, whenTaken; // commands
    int level = 1, cost = 1;
    std::vector<std::string> needs; // other perks
};
// How the levels of the skills become a level of the player. One [leveling].
struct LevelingKind {
    int levels = 5, points = 1;
    std::string whenLevel; // commands
};
struct Skill {
    int level = 1;
    double trained = 0; // since that level
};

std::string titleOf(Fields& fields, const Section& section) {
    std::string usual = section.name;
    if (!usual.empty() && usual[0] >= 'a' && usual[0] <= 'z') usual[0] = static_cast<char>(usual[0] - 'a' + 'A');
    return fields.text("title", usual);
}

class SkillsModule final : public Module, public Skills, public GamePart {
public:
    ModuleInfo info() const override {
        return {"AI_accursed-skills", {0, 1}, {{"skills", {1, 0}}}, {{"commands", {1, 0}}, {"game parts", {1, 0}}, {"interface", {1, 0}}}};
    }

    void start(Kernel& kernel) override {
        interface_ = &kernel.get<Interface>();
        commands_ = &kernel.get<Commands>();
        parts_ = &kernel.get<GameParts>();
        parts_->add(*this);
        addCommands();
        kernel.provide<Skills>(*this);
    }
    void stop() noexcept override {
        parts_->remove(*this);
        project_ = nullptr;
        kinds_ = {};
        skills_.clear();
        taken_.clear();
    }

    // ---- The contract ----

    int level(const std::string& skill) const override { return now(skill).level; }
    double progress(const std::string& skill) const override {
        const Skill one = now(skill);
        const SkillKind& kind = skillKind(skill);
        return one.level >= kind.most ? 0 : std::clamp(one.trained / needed(kind, one.level), 0.0, 1.0);
    }
    void train(const std::string& skill, double amount) override {
        const SkillKind kind = skillKind(skill); // copies, because commands can change everything
        const LevelingKind leveling = kinds_.leveling;
        const int before = level();
        Skill one = now(skill);
        const int from = one.level;
        one.trained += std::max(amount, 0.0);
        while (one.level < kind.most && one.trained >= needed(kind, one.level)) one.trained -= needed(kind, one.level++);
        if (one.level >= kind.most) one.trained = 0;
        skills_[skill] = one;
        const int more = level() - before;
        if (one.level > from) interface_->say(interface_->translate(kind.title) + " " + std::to_string(one.level));
        for (int i = from; i < one.level && !kind.whenLevel.empty(); ++i) (void)commands_->run(kind.whenLevel, doer());
        if (more > 0) interface_->say(interface_->translate("You are now level") + " " + std::to_string(before + more));
        for (int i = 0; i < more && !leveling.whenLevel.empty(); ++i) (void)commands_->run(leveling.whenLevel, doer());
    }

    int level() const override {
        int gained = 0;
        for (const auto& [name, kind] : kinds_.skills) gained += std::max(now(name).level - kind.start, 0);
        return 1 + gained / kinds_.leveling.levels;
    }
    int points() const override {
        int left = (level() - 1) * kinds_.leveling.points;
        for (const auto& name : taken_) left -= perkKind(name).cost;
        return std::max(left, 0);
    }
    bool has(const std::string& perk) const override {
        (void)perkKind(perk);
        return taken_.contains(perk);
    }
    bool canTake(const std::string& perk) const override { return !has(perk) && missing(perkKind(perk)).empty() && points() >= perkKind(perk).cost; }
    bool take(const std::string& perk) override {
        if (!canTake(perk)) return false;
        taken_.insert(perk);
        const std::string line = perkKind(perk).whenTaken;
        if (!line.empty()) (void)commands_->run(line, doer());
        return true;
    }

    // ---- As a part of the game ----

    std::vector<std::string> sections() const override { return {"skill", "perk", "leveling"}; }

    void load(const GameData& game) override {
        Kinds all;
        bool leveled = false;
        for (const auto& [scene, section] : game.others) {
            if (section.kind != "skill" && section.kind != "perk" && section.kind != "leveling") continue;
            const auto wrong = [&section = section](const std::string& what) { throw ProjectError(section.file, section.line, what); };
            Fields fields(section);
            const auto whole = [&](const std::string& key, int usual, int low, int high) {
                const double number = fields.number(key, usual);
                if (number < low || number > high || number != std::floor(number)) wrong("'" + key + "' should be a whole number from " + std::to_string(low) + " to " + std::to_string(high));
                return static_cast<int>(number);
            };
            if (section.kind == "leveling") {
                if (std::exchange(leveled, true)) wrong("There can only be one [leveling]");
                all.leveling = {whole("skill levels", 5, 1, 1000), whole("points", 1, 0, 100), fields.text("when level", "")};
                all.lines.push_back({all.leveling.whenLevel, section});
                fields.finish();
                continue;
            }
            if (section.name.empty()) wrong("This needs a name, such as [" + section.kind + " mining]");
            if (section.kind == "skill") {
                SkillKind made{.title = titleOf(fields, section), .text = fields.text("text", ""), .whenLevel = fields.text("when level", "")};
                made.start = whole("start", 1, 0, 1000);
                made.most = whole("most", 100, made.start, 1000);
                made.first = fields.number("first", made.first);
                made.growth = fields.number("growth", made.growth);
                if (!(made.first > 0)) wrong("'first' should be more than 0");
                if (made.growth < 1 || made.growth > 2) wrong("'growth' should be from 1 to 2");
                all.lines.push_back({made.whenLevel, section});
                // A skill is read by its name alone, just like values and items.
                for (const auto& [elsewhere, other] : game.others) {
                    if ((other.kind == "value" || other.kind == "item") && other.name == section.name) wrong("There is already a [" + other.kind + " " + section.name + "]");
                }
                if (!all.skills.emplace(section.name, made).second) wrong("There are two of these named '" + section.name + "'");
            } else {
                PerkKind made{.title = titleOf(fields, section), .text = fields.text("text", ""), .skill = fields.text("skill", ""), .whenTaken = fields.text("when taken", "")};
                made.level = whole("level", 1, 0, 1000);
                made.cost = whole("cost", 1, 0, 100);
                std::istringstream names(fields.text("needs", ""));
                for (std::string name; std::getline(names, name, ',');) made.needs.push_back(trimmed(name));
                all.lines.push_back({made.whenTaken, section});
                if (!all.perks.emplace(section.name, made).second) wrong("There are two of these named '" + section.name + "'");
                all.places.emplace(section.name, section);
            }
            fields.finish();
        }
        for (const auto& [name, perk] : all.perks) {
            const Section& at = all.places.at(name);
            if (!all.skills.contains(perk.skill)) throw ProjectError(at.file, at.line, "'skill' should be the name of a [skill]");
            if (perk.level > all.skills.at(perk.skill).most) throw ProjectError(at.file, at.line, "The skill never gets to level " + std::to_string(perk.level));
            for (const auto& need : perk.needs) {
                if (need == name || !all.perks.contains(need)) throw ProjectError(at.file, at.line, "There is no other [perk " + need + "]");
            }
        }
        kinds_ = std::move(all);
        // The files can change while the game runs.
        std::erase_if(taken_, [&](const auto& name) { return !kinds_.perks.contains(name); });
        std::erase_if(skills_, [&](const auto& one) { return !kinds_.skills.contains(one.first); });
    }
    void check(const GameData&) override {
        for (const auto& [line, section] : kinds_.lines) {
            if (line.empty()) continue;
            try {
                commands_->check(line);
            } catch (const std::exception& error) {
                throw ProjectError(section.file, section.line, error.what());
            }
        }
    }
    void enter(Project& project, const RunningScene& scene) override {
        project_ = &project;
        scene_ = scene.name;
    }
    void leave() override { scene_.clear(); }

    void save(SaveData& to) const override {
        for (const auto& [name, one] : skills_) to["skills"][name] = std::to_string(one.level) + " " + textOf(one.trained);
        for (const auto& name : taken_) to["perks"][name] = "yes";
    }
    void restore(const SaveData& from) override {
        skills_.clear();
        taken_.clear();
        if (const auto found = from.find("skills"); found != from.end()) {
            for (const auto& [name, text] : found->second) {
                const auto kind = kinds_.skills.find(name);
                if (kind == kinds_.skills.end()) continue;
                const auto [level, trained] = firstWord(text);
                const double number = std::clamp(numberIn(level).value_or(kind->second.start), static_cast<double>(kind->second.start), static_cast<double>(kind->second.most));
                skills_[name] = {static_cast<int>(number), std::max(numberIn(trained).value_or(0), 0.0)};
            }
        }
        if (const auto found = from.find("perks"); found != from.end()) {
            for (const auto& [name, text] : found->second) {
                if (kinds_.perks.contains(name)) taken_.insert(name);
            }
        }
    }

private:
    struct Kinds {
        std::map<std::string, SkillKind> skills;
        std::map<std::string, PerkKind> perks;
        std::map<std::string, Section> places; // of the perks
        LevelingKind leveling;
        std::vector<std::pair<std::string, Section>> lines; // of commands, to check
    };

    [[nodiscard]] const SkillKind& skillKind(const std::string& name) const {
        const auto found = kinds_.skills.find(name);
        if (found == kinds_.skills.end()) throw CommandError("There is no [skill " + name + "]");
        return found->second;
    }
    [[nodiscard]] const PerkKind& perkKind(const std::string& name) const {
        const auto found = kinds_.perks.find(name);
        if (found == kinds_.perks.end()) throw CommandError("There is no [perk " + name + "]");
        return found->second;
    }
    [[nodiscard]] Skill now(const std::string& name) const {
        const SkillKind& kind = skillKind(name);
        const auto found = skills_.find(name);
        return found == skills_.end() ? Skill{kind.start, 0} : found->second;
    }
    static double needed(const SkillKind& kind, int level) { return kind.first * std::pow(kind.growth, level - kind.start); }
    [[nodiscard]] Doer doer() const { return {scene_, project_ ? project_->player() : 0, 0}; }

    // What a perk still asks for, apart from points.
    [[nodiscard]] std::string missing(const PerkKind& kind) const {
        std::string all;
        const auto add = [&](const std::string& what) { all += (all.empty() ? "" : ", ") + what; };
        if (now(kind.skill).level < kind.level) add(interface_->translate(skillKind(kind.skill).title) + " " + std::to_string(kind.level));
        for (const auto& need : kind.needs) {
            if (!taken_.contains(need)) add(interface_->translate(perkKind(need).title));
        }
        return all;
    }

    void addCommands() {
        const auto amountOf = [](const std::string& rest) {
            const auto [first, name] = firstWord(rest);
            const auto number = numberIn(first);
            if (!number || name.empty()) throw CommandError("This needs a number and a skill, such as 'train 5 mining'");
            return std::pair{*number, name};
        };
        commands_->add({"train", "train <number> <skill>: a skill grows", [this, amountOf](const std::string& rest, const Doer&) {
            const auto [number, name] = amountOf(rest);
            train(name, number);
        }, [this, amountOf](const std::string& rest) { (void)skillKind(amountOf(rest).second); }});
        commands_->add({"take perk", "take perk <perk>: spends points on a perk", [this](const std::string& rest, const Doer&) {
            if (!take(rest)) interface_->say(interface_->translate("You cannot take that yet"));
        }, [this](const std::string& rest) { (void)perkKind(rest); }});
        commands_->add({"skills", "skills: shows the skills and their perks", [this](const std::string&, const Doer&) { showSkills(); }, {}});
        commands_->addReader([this](const std::string& name, const Doer&) -> std::optional<std::string> {
            if (kinds_.skills.contains(name)) return std::to_string(level(name));
            if (kinds_.skills.empty()) return std::nullopt;
            if (name == "level") return std::to_string(level());
            if (name == "perk points") return std::to_string(points());
            if (name.starts_with("progress of ") && kinds_.skills.contains(name.substr(12))) return textOf(std::floor(progress(name.substr(12)) * 100));
            if (name.starts_with("perk ") && kinds_.perks.contains(name.substr(5))) return taken_.contains(name.substr(5)) ? "yes" : "no";
            return std::nullopt;
        });
    }

    [[nodiscard]] std::string standing() const {
        return interface_->translate("Level") + " " + std::to_string(level()) + "   " + interface_->translate("Points for perks") + ": " + std::to_string(points());
    }
    void showSkills() {
        MenuData menu{.title = interface_->translate("Skills"), .text = standing(), .choices = {}};
        for (const auto& [name, kind] : kinds_.skills) {
            menu.choices.push_back({interface_->translate(kind.title) + "   " + std::to_string(level(name)) + "   (" + textOf(std::floor(progress(name) * 100)) + "%)", [this, name] { showPerks(name); }});
        }
        interface_->open(std::move(menu));
    }
    void showPerks(const std::string& skill) {
        const auto found = kinds_.skills.find(skill);
        if (found == kinds_.skills.end()) return;
        const std::string about = interface_->translate(found->second.text);
        MenuData menu{.title = interface_->translate(found->second.title) + " " + std::to_string(level(skill)), .text = (about.empty() ? "" : about + "\n") + standing(), .choices = {}};
        // Those that come first are at the top.
        std::vector<std::pair<int, std::string>> order;
        for (const auto& [name, kind] : kinds_.perks) {
            if (kind.skill == skill) order.push_back({kind.level, name});
        }
        std::sort(order.begin(), order.end());
        for (const auto& [unused, name] : order) {
            const PerkKind& kind = kinds_.perks.at(name);
            const std::string text = interface_->translate(kind.text), left = missing(kind);
            const std::string end = has(name) ? "\xE2\x9C\x93" : !left.empty() ? interface_->translate("Needs") + " " + left : interface_->translate("Points") + ": " + std::to_string(kind.cost);
            menu.choices.push_back({interface_->translate(kind.title) + (text.empty() ? "" : "   " + text) + "   " + end, [this, name, skill] {
                if (!canTake(name)) return;
                (void)commands_->run("take perk " + name, doer());
                showPerks(skill);
            }, canTake(name)});
        }
        menu.choices.push_back({interface_->translate("Back"), [this] { showSkills(); }});
        interface_->open(std::move(menu));
    }

    Kinds kinds_;
    std::map<std::string, Skill> skills_; // those that were trained
    std::set<std::string> taken_;
    std::string scene_;
    Interface* interface_ = nullptr;
    Commands* commands_ = nullptr;
    GameParts* parts_ = nullptr;
    Project* project_ = nullptr;
};

} // namespace

std::unique_ptr<Module> makeSkills() { return std::make_unique<SkillsModule>(); }

} // namespace accursed
