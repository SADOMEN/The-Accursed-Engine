// Made by AI
#include "family_files.hpp"

#include <algorithm>
#include <sstream>

#include "accursed/commands/commands.hpp"
#include "accursed/project/text_file.hpp"

namespace accursed {

namespace {

std::vector<std::string> parts(const std::string& text, char between) {
    std::vector<std::string> all;
    std::istringstream words(text);
    for (std::string one; std::getline(words, one, between);) {
        if (one = trimmed(one); !one.empty()) all.push_back(one);
    }
    return all;
}
[[noreturn]] void wrong(const Section& section, const std::string& what) { throw ProjectError(section.file, section.line, what); }

double within(const Section& section, Fields& fields, const std::string& key, double usual, double least, double most) {
    const double value = fields.number(key, usual);
    if (!(value >= least && value <= most)) wrong(section, "'" + key + "' is out of range");
    return value;
}

FamilyStep readStep(const Section& section, Fields& fields, const std::string& name, double needs) {
    FamilyStep made;
    made.gifts = parts(fields.text(name + " with", ""), ',');
    made.needs = within(section, fields, name + " needs", needs, -100, 200);
    made.says = parts(fields.text(name + " says", ""), '|');
    return made;
}

FamilyKind readFamily(const Section& section) {
    Fields fields(section);
    FamilyKind made{.file = section.file, .line = section.line};
    made.courts = readStep(section, fields, "courts", 10);
    made.promises = readStep(section, fields, "promises", 50);
    made.weds = readStep(section, fields, "weds", 100);
    made.partsWith = parts(fields.text("parts with", ""), ',');
    made.pairsWith = parts(fields.text("pairs with", ""), ',');
    made.tooSoon = parts(fields.text("too soon", ""), '|');
    made.taken = parts(fields.text("taken", ""), '|');
    made.parted = parts(fields.text("parted", ""), '|');
    made.paired = parts(fields.text("paired", ""), '|');
    made.expecting = parts(fields.text("expecting", ""), '|');
    made.partner = parts(fields.text("partner says", ""), '|');
    made.child = parts(fields.text("child says", ""), '|');
    made.childHearts = within(section, fields, "child hearts", made.childHearts, 0, 200);
    made.whenMarried = fields.text("when married", "");
    made.weddings = within(section, fields, "weddings", made.weddings, 0, 1);
    made.births = within(section, fields, "births", made.births, 0, 1);
    made.twins = within(section, fields, "twins", made.twins, 0, 1);
    made.yearsEachDay = within(section, fields, "years each day", made.yearsEachDay, 0, 100);
    if (const std::string grown = fields.text("grown years each day", ""); !grown.empty()) {
        made.grownYearsEachDay = numberIn(grown).value_or(-1);
        if (!(made.grownYearsEachDay >= 0 && made.grownYearsEachDay <= 100)) throw ProjectError(section.file, section.line, "'grown years each day' should be from 0 to 100");
    }
    made.mostChildren = static_cast<int>(within(section, fields, "most children", made.mostChildren, 0, 50));
    made.inherits = parts(fields.text("inherits", ""), ',');
    fields.finish();
    return made;
}

ChoreKind readChore(const Section& section) {
    Fields fields(section);
    ChoreKind made{.name = section.name, .file = section.file, .line = section.line};
    if (made.name.empty() || made.name.find_first_of(";|") != std::string::npos) wrong(section, "This needs a name without ; and |, such as [chore farming]");
    made.title = fields.text("title", made.name);
    made.every = within(section, fields, "every", made.every, 1, 1000000);
    made.from = static_cast<int>(within(section, fields, "from", made.from, 3, 17));
    made.gives = parts(fields.text("gives", ""), '|');
    if (made.gives.empty()) wrong(section, "Say what the child brings, such as: gives = give 2 wheat | give 1 egg");
    fields.finish();
    return made;
}

} // namespace

FamilyFiles readFamilies(const GameData& game) {
    FamilyFiles made;
    const Section* first = nullptr;
    for (const auto& [scene, section] : game.others) {
        if (section.kind != "families" && section.kind != "chore") continue;
        if (!scene.empty()) wrong(section, "This belongs in game.txt, because it is for all scenes");
        if (!first) first = &section;
        if (section.kind == "families") {
            if (made.there) wrong(section, "There can only be one [families]");
            made.families = readFamily(section);
            made.there = true;
        } else {
            if (std::any_of(made.chores.begin(), made.chores.end(), [&](const ChoreKind& one) { return one.name == section.name; })) wrong(section, "There are two of these named '" + section.name + "'");
            made.chores.push_back(readChore(section));
        }
    }
    if (!made.there && first) wrong(*first, "This needs a [families] in game.txt");
    return made;
}

} // namespace accursed
