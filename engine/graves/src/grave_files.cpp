// Made by AI
#include "grave_files.hpp"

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

GraveKind readGrave(const Section& section) {
    Fields fields(section);
    GraveKind made{.file = section.file, .line = section.line};
    made.block = fields.text("block", "");
    made.life = fields.text("life", made.life);
    made.monstersDo = fields.text("monsters do", "");
    made.monsters = parts(fields.text("monsters", ""), ',');
    made.monstersEvery = within(section, fields, "monsters every", made.monstersEvery, 0.1, 1000);
    made.monstersReach = within(section, fields, "monsters reach", made.monstersReach, 0.5, 50);
    made.flees = within(section, fields, "flees", made.flees, 0, 100);
    made.heals = within(section, fields, "heals", made.heals, 0, 1000);
    made.grief = within(section, fields, "grief", made.grief, 0, 200);
    made.villageGrief = within(section, fields, "village grief", made.villageGrief, 0, 200);
    made.mournsFor = within(section, fields, "mourns for", made.mournsFor, 0, 1e6);
    made.mourns = parts(fields.text("mourns says", ""), '|');
    made.revives = parts(fields.text("revives with", ""), ',');
    made.revivesSick = parts(fields.text("revives sick with", ""), ',');
    made.back = parts(fields.text("back says", ""), '|');
    fields.finish();
    return made;
}

SicknessKind readSickness(const Section& section) {
    Fields fields(section);
    SicknessKind made{.file = section.file, .line = section.line, .there = true};
    made.from = parts(fields.text("from", ""), ',');
    made.chance = within(section, fields, "chance", made.chance, 0, 1);
    made.lasts = within(section, fields, "lasts", made.lasts, 1, 1e6);
    made.turnsInto = fields.text("turns into", "");
    made.cures = parts(fields.text("cured by", ""), ',');
    made.curesTurned = parts(fields.text("turned needs", ""), ',');
    for (const auto& one : parts(fields.text("looks", ""), ';')) {
        const auto colon = one.find(':');
        if (colon == std::string::npos) wrong(section, "'looks' has a [look] and one of its choices, such as: skin: Green");
        made.looks[trimmed(one.substr(0, colon))] = trimmed(one.substr(colon + 1));
    }
    made.says = parts(fields.text("says", ""), '|');
    made.thanks = parts(fields.text("cured says", ""), '|');
    fields.finish();
    return made;
}

} // namespace

GraveFiles readGraves(const GameData& game) {
    GraveFiles made;
    for (const auto& [scene, section] : game.others) {
        if (section.kind == "graves") {
            if (made.there) wrong(section, "There is more than one [graves]");
            made.graves = readGrave(section);
            made.there = true;
        } else if (section.kind == "sickness") {
            if (made.sickness.there) wrong(section, "There is more than one [sickness]");
            made.sickness = readSickness(section);
        }
    }
    if (made.sickness.there && !made.there) throw ProjectError(made.sickness.file, made.sickness.line, "[sickness] needs a [graves] as well");
    return made;
}

} // namespace accursed
