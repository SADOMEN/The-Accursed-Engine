// Made by AI
#include "labor_files.hpp"

#include <map>
#include <sstream>

#include "accursed/commands/commands.hpp"
#include "accursed/project/text_file.hpp"

namespace accursed {

namespace {

std::vector<std::string> pieces(const std::string& text, char between) {
    std::vector<std::string> all;
    std::istringstream from(text);
    for (std::string one; std::getline(from, one, between);) {
        if (one = trimmed(one); !one.empty()) all.push_back(one);
    }
    return all;
}

} // namespace

LaborFiles readLabor(const GameData& game) {
    LaborFiles all;
    std::string firstFile;
    int firstLine = 0;
    for (const auto& [scene, section] : game.others) {
        if (section.kind != "labor" && section.kind != "task" && section.kind != "goods") continue;
        const auto wrong = [&section = section](const std::string& what) { throw ProjectError(section.file, section.line, what); };
        Fields fields(section);
        const auto number = [&](const std::string& key, double usual, double least, double most) {
            const double value = fields.number(key, usual);
            if (!(value >= least && value <= most)) wrong("'" + key + "' should be from " + textOf(least) + " to " + textOf(most));
            return value;
        };
        // "3 meat & 1 hide"
        const auto load = [&](const std::string& text, char between) {
            Load made;
            for (const auto& one : pieces(text, between)) {
                const auto [first, rest] = firstWord(one);
                const auto count = numberIn(first);
                if (count && !(*count >= 1 && *count <= 1000)) wrong("'" + one + "' should have a number from 1 to 1000");
                made.push_back(count && !rest.empty() ? Amount{rest, static_cast<int>(*count)} : Amount{one, 1});
            }
            return made;
        };
        // "hare: 1 meat, deer: 3 meat & 1 hide"
        const auto each = [&](const std::string& key) {
            std::vector<std::pair<std::string, Load>> made;
            for (const auto& one : pieces(fields.text(key, ""), ',')) {
                const auto colon = one.find(':');
                if (colon == std::string::npos) wrong("'" + one + "' should say what it gives, such as: " + one + ": 2 meat");
                made.push_back({trimmed(one.substr(0, colon)), load(one.substr(colon + 1), '&')});
                if (made.back().second.empty()) wrong("'" + one + "' should say what it gives");
            }
            return made;
        };
        if (section.kind != "labor" && firstFile.empty()) std::tie(firstFile, firstLine) = std::pair{section.file, section.line};
        if (section.kind == "labor") {
            LaborKind& made = all.labor;
            if (made.there) wrong("There can only be one [labor]");
            made.there = true;
            made.file = section.file;
            made.line = section.line;
            made.keeps = static_cast<int>(number("keeps", made.keeps, 1, 1e6));
            made.reach = number("reach", made.reach, 8, 200);
            made.rests = number("rests", made.rests, 0, 3600);
            made.day = number("day length", made.day, 1, 1e6);
            made.meals = pieces(fields.text("meals", ""), ',');
            made.eatsEvery = number("eats every", made.eatsEvery, 1, 1e6);
            made.fed = number("fed", made.fed, 0, 100);
            made.hungry = number("hungry", made.hungry, 0, 100);
            made.mealTitle = fields.text("eats title", made.mealTitle);
            made.bringTitle = fields.text("brings title", made.bringTitle);
        } else if (section.kind == "goods") {
            GoodsKind made{.item = section.name};
            made.starts = static_cast<int>(number("start", 0, 0, 1e6));
            made.most = static_cast<int>(number("most", 0, 0, 1e6));
            made.arrives = number("arrives", 0, 0, 1e6);
            made.worth = number("worth", 0, 0, 1e6);
            all.goods.push_back(made);
        } else {
            static const std::map<std::string, Work> kinds{{"grow", Work::grow}, {"hunt", Work::hunt}, {"fish", Work::fish}, {"gather", Work::gather}, {"make", Work::make}, {"trade", Work::trade}};
            TaskKind made{.name = section.name, .title = fields.text("title", section.name), .file = section.file, .line = section.line};
            if (made.name.empty()) wrong("This needs a name, such as [task harvest]");
            const auto kind = kinds.find(fields.text("work", "gather"));
            if (kind == kinds.end()) wrong("'work' should be grow, hunt, fish, gather, make or trade");
            made.work = kind->second;
            made.jobs = pieces(fields.text("jobs", ""), ',');
            if (made.jobs.empty()) wrong("Say who does it, such as: jobs = farmer");
            made.helped = fields.yes("others help", false);
            made.share = number("share", 1, 0, 1e6);
            made.seconds = number("seconds", made.seconds, 0.1, 3600);
            made.times = static_cast<int>(number("times", made.work == Work::grow ? 8 : 1, 1, 100));
            made.holds = fields.text("holds", "");
            made.swings = fields.yes("swings", made.work != Work::fish && made.work != Work::trade);
            made.whenWorks = fields.text("when works", "");
            made.whenDone = fields.text("when done", "");
            const auto only = [&](Work work, const std::string& key) {
                if (made.work != work && fields.find(key)) wrong("'" + key + "' is not for this kind of 'work'");
            };
            for (const auto& [work, key] : {std::pair{Work::grow, "crops"}, {Work::grow, "field"}, {Work::hunt, "hunts"}, {Work::hunt, "hits"}, {Work::hunt, "reach"}, {Work::hunt, "sees"}, {Work::fish, "rod level"}, {Work::fish, "pond"}}) only(work, key);
            made.crops = each("crops");
            made.plot = static_cast<int>(number("field", made.plot, 1, 9));
            made.prey = each("hunts");
            made.hits = number("hits", made.hits, 1, 100);
            made.reach = number("reach", made.reach, 1, 40);
            made.sees = number("sees", made.sees, 1, 100);
            made.level = static_cast<int>(number("rod level", 0, 0, 1000));
            made.pond = fields.text("pond", "");
            made.at = pieces(fields.text("at", ""), ',');
            made.takes = load(fields.text("takes", ""), ',');
            for (const auto& one : pieces(fields.text("gives", ""), '|')) made.gives.push_back(load(one, ','));
            if (made.work == Work::grow && made.crops.empty()) wrong("Say what they grow, such as: crops = seedling: 3 carrot");
            if (made.work == Work::hunt && made.prey.empty()) wrong("Say what they go after, such as: hunts = hare: 1 meat");
            if ((made.work == Work::gather || made.work == Work::make) && made.gives.empty()) wrong("Say what it gives, such as: gives = 2 wood | 1 apple");
            all.tasks.push_back(std::move(made));
        }
        fields.finish();
    }
    if (!all.labor.there && !firstFile.empty()) throw ProjectError(firstFile, firstLine, "A game with a [task] or [goods] also needs [labor]");
    return all;
}

} // namespace accursed
