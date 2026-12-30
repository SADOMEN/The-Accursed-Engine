// Made by AI
#include "errand_files.hpp"

#include <algorithm>
#include <sstream>

#include "accursed/commands/commands.hpp"
#include "accursed/project/text_file.hpp"

namespace accursed {

namespace {

[[noreturn]] void wrong(const Section& section, const std::string& what) { throw ProjectError(section.file, section.line, what); }
std::vector<std::string> parts(const std::string& text, char between) {
    std::vector<std::string> all;
    std::istringstream words(text);
    for (std::string one; std::getline(words, one, between);) {
        if (one = trimmed(one); !one.empty()) all.push_back(one);
    }
    return all;
}
double within(const Section& section, Fields& fields, const std::string& key, double usual, double least, double most) {
    const double value = fields.number(key, usual);
    if (!(value >= least && value <= most)) wrong(section, "'" + key + "' is out of range");
    return value;
}

// "12 AI_iron | AI_coal"
std::vector<std::pair<std::string, int>> amounts(const Section& section, const std::string& text) {
    std::vector<std::pair<std::string, int>> all;
    for (const auto& one : parts(text, '|')) {
        const auto space = one.find(' ');
        const auto number = space == std::string::npos ? std::nullopt : numberIn(one.substr(0, space));
        if (number && (*number < 1 || *number > 10000 || *number != static_cast<int>(*number))) wrong(section, "'" + one + "' should have a whole number of at least 1");
        all.push_back(number ? std::pair{trimmed(one.substr(space + 1)), static_cast<int>(*number)} : std::pair{one, 1});
    }
    return all;
}

ErrandKind readOne(const Section& section) {
    Fields fields(section);
    ErrandKind made{.name = section.name, .title = fields.text("title", section.name), .file = section.file, .line = section.line};
    if (made.name.empty() || made.name.find_first_of(";^|") != std::string::npos) wrong(section, "This needs a name, such as [errand iron]");
    int ways = 0;
    const auto way = [&](const char* key, ErrandWay is) {
        const std::string text = fields.text(key, "");
        if (text.empty()) return;
        ++ways;
        made.way = is;
        made.wants = amounts(section, text);
    };
    way("brings", ErrandWay::bring);
    way("hunts", ErrandWay::hunt);
    way("visits", ErrandWay::visit);
    way("finds", ErrandWay::find);
    if (const std::string text = fields.text("message", ""); !text.empty()) {
        ++ways;
        made.way = ErrandWay::message;
        made.wants = {{text, 1}};
    }
    if (ways != 1 || made.wants.empty()) wrong(section, "An errand has one of 'brings', 'hunts', 'visits', 'finds' and 'message'");
    const auto called = parts(fields.text("called", ""), '|');
    if (!called.empty() && called.size() != made.wants.size()) wrong(section, "'called' needs as many as there are things to choose from");
    for (std::size_t i = 0; i < called.size(); ++i) made.called[made.wants[i].first] = called[i];
    made.jobs = parts(fields.text("jobs", ""), ',');
    made.share = within(section, fields, "share", made.share, 0, 1000);
    made.hearts = within(section, fields, "needs hearts", made.hearts, -100, 200);
    made.gives = within(section, fields, "gives hearts", made.gives, 0, 200);
    made.cheers = within(section, fields, "cheers village", made.cheers, 0, 100);
    made.nearest = within(section, fields, "nearest", made.nearest, 5, 5000);
    made.furthest = within(section, fields, "furthest", made.way == ErrandWay::visit ? 1500 : made.furthest, 5, 5000);
    if (made.nearest > made.furthest) wrong(section, "'nearest' should be less than 'furthest'");
    made.whenDone = fields.text("when done", "");
    made.asks = parts(fields.text("asks", ""), '|');
    made.thanks = parts(fields.text("thanks", ""), '|');
    made.waits = parts(fields.text("waits", ""), '|');
    if (made.asks.empty()) wrong(section, "Say how they ask for it, such as: asks = Could you bring me <count> <what>?");
    fields.finish();
    return made;
}

} // namespace

ErrandFiles readErrands(const GameData& game) {
    ErrandFiles made;
    for (const auto& [scene, section] : game.others) {
        if (section.kind == "errands") {
            if (made.there) wrong(section, "There is more than one [errands]");
            Fields fields(section);
            made.there = true;
            made.file = section.file;
            made.line = section.line;
            made.share = within(section, fields, "share", made.share, 0, 1);
            made.every = within(section, fields, "every", made.every, 1, 1e6);
            made.most = static_cast<int>(within(section, fields, "most", made.most, 1, 50));
            made.hint = fields.text("title", "Can I help you?");
            fields.finish();
        } else if (section.kind == "errand") made.kinds.push_back(readOne(section));
    }
    if (!made.kinds.empty() && !made.there) throw ProjectError(made.kinds.front().file, made.kinds.front().line, "[errand] needs an [errands] as well");
    return made;
}

} // namespace accursed
