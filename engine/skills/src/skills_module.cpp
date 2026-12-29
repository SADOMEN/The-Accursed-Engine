// Made by AI
#include "accursed/skills/skills.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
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

constexpr int mostLevels = 100000;

struct SkillKind {
    std::string title, text, whenLevel; // commands
    int start = 1, most = 100;
    double first = 100;   // training for the first level
    double growth = 1.05; // how many times more each next level needs
};
struct PerkKind {
    std::string title, text, skill, whenTaken; // commands
    int level = 1, cost = 1;
    int ranks = 1, eachRank = 0;    // how often it can be taken, and how many more levels each next time needs
    std::vector<std::string> needs; // other perks
    std::optional<MenuSpot> place;  // in the tree, or empty for one that follows from the others
};
// How the player gets a level. One [leveling]. Either from the levels of the skills together, or from experience.
struct LevelingKind {
    int levels = 5, points = 1;
    bool earned = false;      // with experience
    double first = 100;       // of it for the first level
    double growth = 1.05;     // how many times more each next level needs
    double skillUp = 1;       // of it for a skill that goes up, times its new level
    int price = 5;            // levels for one point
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
        gained_ = bought_ = 0;
        experience_ = 0;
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
        const int before = leveling.earned ? 0 : level();
        Skill one = now(skill);
        const int from = one.level;
        one.trained += std::max(amount, 0.0);
        while (one.level < kind.most && one.trained >= needed(kind, one.level)) one.trained -= needed(kind, one.level++);
        if (one.level >= kind.most) one.trained = 0;
        skills_[skill] = one;
        const int more = leveling.earned ? 0 : level() - before;
        if (one.level > from) interface_->say(interface_->translate(kind.title) + " " + std::to_string(one.level));
        for (int i = from; i < one.level && !kind.whenLevel.empty(); ++i) (void)commands_->run(kind.whenLevel, doer());
        if (more > 0) interface_->say(interface_->translate("You are now level") + " " + std::to_string(before + more));
        for (int i = 0; i < more && !leveling.whenLevel.empty(); ++i) (void)commands_->run(leveling.whenLevel, doer());
        if (!leveling.earned) return;
        double experience = 0;
        for (int i = from + 1; i <= one.level; ++i) experience += leveling.skillUp * i;
        gain(experience);
    }
    void gain(double experience) override {
        if (!kinds_.leveling.earned || !(experience > 0)) return;
        const LevelingKind leveling = kinds_.leveling;
        const int from = gained_;
        experience_ += experience;
        while (gained_ < mostLevels && experience_ >= neededNext()) experience_ -= neededNext(), ++gained_;
        if (gained_ == from) return;
        const int now = gained_;
        interface_->say(interface_->translate("You are now level") + " " + std::to_string(now));
        for (int i = from; i < now && !leveling.whenLevel.empty(); ++i) (void)commands_->run(leveling.whenLevel, doer());
    }
    int levelsLeft() const override { return kinds_.leveling.earned ? std::max(gained_ - bought_ * kinds_.leveling.price, 0) : 0; }
    bool buyPoint() override {
        if (!kinds_.leveling.earned || levelsLeft() < kinds_.leveling.price) return false;
        ++bought_;
        return true;
    }

    int level() const override {
        if (kinds_.leveling.earned) return gained_;
        int gained = 0;
        for (const auto& [name, kind] : kinds_.skills) gained += std::max(now(name).level - kind.start, 0);
        return 1 + gained / kinds_.leveling.levels;
    }
    int points() const override {
        int left = (kinds_.leveling.earned ? bought_ : level() - 1) * kinds_.leveling.points;
        for (const auto& [name, rank] : taken_) left -= perkKind(name).cost * rank;
        return std::max(left, 0);
    }
    bool has(const std::string& perk) const override {
        (void)perkKind(perk);
        return taken_.contains(perk);
    }
    int rank(const std::string& perk) const override {
        (void)perkKind(perk);
        const auto found = taken_.find(perk);
        return found == taken_.end() ? 0 : found->second;
    }
    bool canTake(const std::string& perk) const override { return rank(perk) < perkKind(perk).ranks && missing(perk).empty() && points() >= perkKind(perk).cost; }
    bool take(const std::string& perk) override {
        if (!canTake(perk)) return false;
        ++taken_[perk];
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
                LevelingKind made{.levels = whole("skill levels", 5, 1, 1000), .points = whole("points", 1, 0, 100)};
                made.earned = fields.find("first") || fields.find("levels per point");
                if (made.earned && fields.find("skill levels")) wrong("Levels come from 'skill levels' or from experience, so leave out one of 'skill levels' and 'first'");
                made.first = fields.number("first", made.first);
                made.growth = fields.number("growth", made.growth);
                made.skillUp = fields.number("skill up", made.skillUp);
                made.price = whole("levels per point", made.price, 1, 1000);
                made.whenLevel = fields.text("when level", "");
                if (!(made.first > 0)) wrong("'first' should be more than 0");
                if (made.growth < 1 || made.growth > 2) wrong("'growth' should be from 1 to 2");
                if (made.skillUp < 0) wrong("'skill up' should not be less than 0");
                all.leveling = made;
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
                made.ranks = whole("ranks", 1, 1, 100);
                made.eachRank = whole("each rank", 0, 0, 1000);
                if (fields.find("place")) {
                    const Vec3 at = fields.vector("place", {});
                    if (at.x < 0 || at.x > 30 || at.y < 0 || at.y > 30) wrong("'place' should be a column and a row from 0 to 30, such as: place = 2, 1");
                    made.place = MenuSpot{at.x, at.y};
                }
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
            if (const int last = perk.level + perk.eachRank * (perk.ranks - 1); last > all.skills.at(perk.skill).most) throw ProjectError(at.file, at.line, "The skill never gets to level " + std::to_string(last));
            for (const auto& need : perk.needs) {
                if (need == name || !all.perks.contains(need)) throw ProjectError(at.file, at.line, "There is no other [perk " + need + "]");
            }
        }
        // Perks that wait for each other could never be taken.
        std::set<std::string> fine;
        for (std::size_t before = all.perks.size() + 1; before != fine.size();) {
            before = fine.size();
            for (const auto& [name, perk] : all.perks) {
                if (std::all_of(perk.needs.begin(), perk.needs.end(), [&](const std::string& need) { return fine.contains(need); })) fine.insert(name);
            }
        }
        for (const auto& [name, perk] : all.perks) {
            if (!fine.contains(name)) throw ProjectError(all.places.at(name).file, all.places.at(name).line, "This perk needs one that needs this one first");
        }
        kinds_ = std::move(all);
        // The files can change while the game runs.
        std::erase_if(taken_, [&](const auto& one) { return !kinds_.perks.contains(one.first); });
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
        for (const auto& [name, rank] : taken_) to["perks"][name] = std::to_string(rank);
        if (gained_ > 0 || experience_ > 0) to["leveling"] = {{"level", std::to_string(gained_)}, {"bought", std::to_string(bought_)}, {"experience", textOf(experience_)}};
    }
    void restore(const SaveData& from) override {
        skills_.clear();
        taken_.clear();
        gained_ = bought_ = 0;
        experience_ = 0;
        if (const auto found = from.find("leveling"); found != from.end()) {
            const auto read = [&, &all = found->second](const std::string& name) { return all.contains(name) ? std::clamp(numberIn(all.at(name)).value_or(0), 0.0, 1e9) : 0.0; };
            gained_ = static_cast<int>(std::min(read("level"), static_cast<double>(mostLevels)));
            bought_ = static_cast<int>(std::min(read("bought"), static_cast<double>(gained_)));
            experience_ = read("experience");
        }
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
                const auto kind = kinds_.perks.find(name);
                // It was "yes" before perks had ranks.
                if (kind != kinds_.perks.end()) taken_[name] = static_cast<int>(std::clamp(numberIn(text).value_or(1), 1.0, static_cast<double>(kind->second.ranks)));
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

    [[nodiscard]] double neededNext() const { return kinds_.leveling.first * std::pow(kinds_.leveling.growth, gained_); }

    // What the next rank of a perk still asks for, apart from points.
    [[nodiscard]] std::string missing(const std::string& perk) const {
        const PerkKind& kind = perkKind(perk);
        const int level = kind.level + kind.eachRank * std::min(rank(perk), kind.ranks - 1);
        std::string all;
        const auto add = [&](const std::string& what) { all += (all.empty() ? "" : ", ") + what; };
        if (now(kind.skill).level < level) add(interface_->translate(skillKind(kind.skill).title) + " " + std::to_string(level));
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
        // Such as 5, or a value such as 'worth of this'.
        commands_->add({"gain experience", "gain experience <number>: brings the player nearer to the next level. It can also be a value, such as 'worth of this'", [this](const std::string& rest, const Doer& who) {
            const auto number = numberIn(rest) ? numberIn(rest) : numberIn(commands_->read(rest, who).value_or(""));
            if (!number) throw CommandError("This needs a number, such as 'gain experience 5'");
            gain(*number);
        }, [](const std::string& rest) {
            if (rest.empty()) throw CommandError("This needs a number, such as 'gain experience 5'");
        }});
        commands_->add({"buy perk point", "buy perk point: pays for it with levels", [this](const std::string&, const Doer&) {
            if (!buyPoint()) interface_->say(interface_->translate("You need more levels for that"));
        }, {}});
        commands_->add({"take perk", "take perk <perk>: spends points on a perk", [this](const std::string& rest, const Doer&) {
            if (!take(rest)) interface_->say(interface_->translate("You cannot take that yet"));
        }, [this](const std::string& rest) { (void)perkKind(rest); }});
        commands_->add({"skills", "skills: shows the skills and the perks. 'skills mining' shows the perks of one", [this](const std::string& rest, const Doer&) {
            if (rest.empty()) showSkills();
            else if ((void)skillKind(rest), true) showPerks(rest);
        }, [this](const std::string& rest) {
            if (!rest.empty()) (void)skillKind(rest);
        }});
        commands_->addReader([this](const std::string& name, const Doer&) -> std::optional<std::string> {
            if (kinds_.skills.contains(name)) return std::to_string(level(name));
            if (kinds_.skills.empty()) return std::nullopt;
            if (name == "level") return std::to_string(level());
            if (name == "perk points") return std::to_string(points());
            if (name == "levels left") return std::to_string(levelsLeft());
            if (name == "experience") return textOf(std::floor(kinds_.leveling.earned ? experience_ / neededNext() * 100 : 0)); // in percent
            if (name.starts_with("rank of ") && kinds_.perks.contains(name.substr(8))) return std::to_string(rank(name.substr(8)));
            if (name.starts_with("progress of ") && kinds_.skills.contains(name.substr(12))) return textOf(std::floor(progress(name.substr(12)) * 100));
            if (name.starts_with("perk ") && kinds_.perks.contains(name.substr(5))) return taken_.contains(name.substr(5)) ? "yes" : "no";
            return std::nullopt;
        });
    }

    [[nodiscard]] std::string standing() const {
        const auto say = [this](const std::string& text) { return interface_->translate(text); };
        std::string text = say("Level") + " " + std::to_string(level());
        if (kinds_.leveling.earned) text += " (" + textOf(std::floor(experience_ / neededNext() * 100)) + "%)   " + say("Levels to spend") + ": " + std::to_string(levelsLeft());
        return text + "   " + say("Points for perks") + ": " + std::to_string(points());
    }
    // A line that buys a point, for games where those are bought.
    void addShop(MenuData& menu) {
        if (!kinds_.leveling.earned) return;
        MenuChoice buy{interface_->translate("Buy a perk point") + " (" + std::to_string(kinds_.leveling.price) + " " + interface_->translate("levels") + ")", [this] { (void)buyPoint(); }, false};
        buy.dim = levelsLeft() < kinds_.leveling.price;
        menu.choices.push_back(std::move(buy));
    }
    void showSkills() {
        MenuData menu{.title = interface_->translate("Skills")};
        menu.refill = [this](MenuData& data) {
            data.text = standing();
            data.choices.clear();
            std::vector<std::pair<std::string, std::string>> order;
            for (const auto& [name, kind] : kinds_.skills) order.push_back({interface_->translate(kind.title), name});
            std::sort(order.begin(), order.end());
            for (const auto& [title, name] : order) {
                MenuChoice line{title, [this, name = name] { showPerks(name); }, false};
                line.value = [this, name = name] { return kinds_.skills.contains(name) ? std::to_string(level(name)) : ""; };
                line.details = [this, name = name] { return about(name); };
                data.choices.push_back(std::move(line));
            }
            addShop(data);
        };
        interface_->open(std::move(menu));
    }
    [[nodiscard]] std::vector<MenuDetail> about(const std::string& skill) const {
        using Look = MenuDetail::Look;
        const auto found = kinds_.skills.find(skill);
        if (found == kinds_.skills.end()) return {};
        const auto say = [this](const std::string& text) { return interface_->translate(text); };
        std::vector<MenuDetail> all{{Look::title, say(found->second.title) + " " + std::to_string(level(skill))}};
        if (!found->second.text.empty()) all.push_back({Look::usual, say(found->second.text)});
        all.push_back({});
        if (level(skill) < found->second.most) all.push_back({Look::usual, textOf(std::floor(progress(skill) * 100)) + "% " + say("on the way to") + " " + std::to_string(level(skill) + 1)});
        int has = 0, most = 0, open = 0;
        for (const auto& [name, kind] : kinds_.perks) {
            if (kind.skill != skill) continue;
            has += rank(name);
            most += kind.ranks;
            open += rank(name) < kind.ranks && missing(name).empty();
        }
        all.push_back({Look::usual, say("Perks") + ": " + std::to_string(has) + " / " + std::to_string(most)});
        if (open > 0) all.push_back({Look::good, say("You are ready for") + " " + std::to_string(open)});
        return all;
    }

    // Where each perk is in the tree. One without a place stands above the first one that it needs.
    [[nodiscard]] std::map<std::string, MenuSpot> placesOf(const std::vector<std::string>& perks) const {
        std::map<std::string, MenuSpot> all;
        double next = 0;
        const std::function<double(const std::string&, int)> put = [&](const std::string& name, int row) {
            double first = -1, last = -1;
            for (const auto& other : perks) {
                const PerkKind& kind = kinds_.perks.at(other);
                if (kind.needs.empty() || kind.needs.front() != name) continue;
                last = put(other, row + 1);
                if (first < 0) first = last;
            }
            const double column = first < 0 ? next++ : (first + last) / 2;
            all[name] = {column, static_cast<double>(row)};
            return column;
        };
        for (const auto& name : perks) {
            const PerkKind& kind = kinds_.perks.at(name);
            // Also one that needs a perk of another skill.
            if (kind.needs.empty() || kinds_.perks.at(kind.needs.front()).skill != kind.skill) (void)put(name, 0);
        }
        for (const auto& name : perks) {
            if (kinds_.perks.at(name).place) all[name] = *kinds_.perks.at(name).place;
        }
        return all;
    }
    void showPerks(const std::string& skill) {
        MenuData menu;
        menu.refill = [this, skill](MenuData& data) { fillPerks(data, skill); };
        interface_->open(std::move(menu));
    }
    void fillPerks(MenuData& menu, const std::string& skill) {
        menu.choices.clear();
        const auto found = kinds_.skills.find(skill);
        if (found == kinds_.skills.end()) return;
        menu.title = interface_->translate(found->second.title) + " " + std::to_string(level(skill));
        menu.text = standing();
        // Those that come first are at the start.
        std::vector<std::pair<int, std::string>> order;
        for (const auto& [name, kind] : kinds_.perks) {
            if (kind.skill == skill) order.push_back({kind.level, name});
        }
        std::sort(order.begin(), order.end());
        std::vector<std::string> names;
        for (const auto& [unused, name] : order) names.push_back(name);
        const auto places = placesOf(names);
        for (const auto& name : names) {
            const PerkKind& kind = kinds_.perks.at(name);
            const int taken = rank(name);
            MenuChoice box{interface_->translate(kind.title) + (kind.ranks > 1 ? " " + std::to_string(taken) + "/" + std::to_string(kind.ranks) : ""), [this, name] { (void)take(name); }, false};
            box.dim = !canTake(name);
            box.details = [this, name] { return aboutPerk(name); };
            box.spot = places.at(name);
            for (const auto& need : kind.needs) {
                if (const auto at = std::find(names.begin(), names.end(), need); at != names.end()) box.spot->after.push_back(static_cast<std::size_t>(at - names.begin()));
            }
            using Look = MenuSpot::Look;
            box.spot->look = taken >= kind.ranks ? Look::done : taken > 0 ? Look::begun : missing(name).empty() ? Look::open : Look::closed;
            menu.choices.push_back(std::move(box));
        }
        addShop(menu);
        menu.choices.push_back({interface_->translate("Back"), [this] { interface_->close(); }, false});
    }
    [[nodiscard]] std::vector<MenuDetail> aboutPerk(const std::string& name) const {
        using Look = MenuDetail::Look;
        const auto found = kinds_.perks.find(name);
        if (found == kinds_.perks.end()) return {};
        const PerkKind& kind = found->second;
        const auto say = [this](const std::string& text) { return interface_->translate(text); };
        std::vector<MenuDetail> all{{Look::title, say(kind.title)}};
        if (!kind.text.empty()) all.push_back({Look::usual, say(kind.text)});
        all.push_back({});
        const int taken = rank(name);
        if (kind.ranks > 1) all.push_back({Look::usual, say("Taken") + " " + std::to_string(taken) + " / " + std::to_string(kind.ranks)});
        else if (taken > 0) all.push_back({Look::good, say("You have this")});
        if (taken >= kind.ranks) return all;
        const int level = kind.level + kind.eachRank * taken, now = this->level(kind.skill);
        if (level > 0) all.push_back({now >= level ? Look::good : Look::bad, say(skillKind(kind.skill).title) + "   " + std::to_string(now) + " / " + std::to_string(level)});
        for (const auto& need : kind.needs) all.push_back({taken_.contains(need) ? Look::good : Look::bad, say("After") + " " + say(perkKind(need).title)});
        all.push_back({points() >= kind.cost ? Look::good : Look::bad, say("Points") + "   " + std::to_string(points()) + " / " + std::to_string(kind.cost)});
        return all;
    }

    Kinds kinds_;
    std::map<std::string, Skill> skills_; // those that were trained
    std::map<std::string, int> taken_;    // perks, and how often
    int gained_ = 0, bought_ = 0;         // levels from experience, and points that were paid for with them
    double experience_ = 0;               // since the last level
    std::string scene_;
    Interface* interface_ = nullptr;
    Commands* commands_ = nullptr;
    GameParts* parts_ = nullptr;
    Project* project_ = nullptr;
};

} // namespace

std::unique_ptr<Module> makeSkills() { return std::make_unique<SkillsModule>(); }

} // namespace accursed
