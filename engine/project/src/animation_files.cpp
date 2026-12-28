// Reads the text files in a game's animations folder.

#include <algorithm>
#include <charconv>
#include <cmath>

#include "accursed/project/game_files.hpp"

namespace accursed {

Clip parseClip(const std::string& text, const std::string& name, const std::string& file) {
    Clip clip{.name = name};
    const auto sections = parseText(text, file);
    Fields top(sections.front());
    clip.repeat = top.yes("repeat", true);
    const bool ownLength = top.find("length") != nullptr;
    clip.length = top.number("length", 0);
    top.finish();
    double last = 0;
    for (std::size_t i = 1; i < sections.size(); ++i) {
        const Section& section = sections[i];
        if (section.kind != "joint") throw ProjectError(file, section.line, "An animation can only have [joint ...], with the name of a part");
        if (section.name.empty()) throw ProjectError(file, section.line, "A joint needs the name of a part, such as [joint left arm]");
        if (clip.joints.contains(section.name)) throw ProjectError(file, section.line, "There is already a joint named '" + section.name + "'");
        Fields fields(section);
        std::vector<ClipKey> keys;
        for (const auto& setting : section.settings) {
            // "0.5" turns the joint, and "0.5 move" moves it.
            const auto space = setting.key.find_first_of(" \t");
            const std::string when = setting.key.substr(0, space), rest = space == std::string::npos ? "" : setting.key.substr(setting.key.find_first_not_of(" \t", space));
            double time = 0;
            const auto read = std::from_chars(when.data(), when.data() + when.size(), time);
            if (read.ec != std::errc{} || read.ptr != when.data() + when.size() || !(time >= 0 && time <= 3600) || (!rest.empty() && rest != "move")) {
                throw ProjectError(file, setting.line, "Expected a number of seconds, such as '0.5 = 30, 0, 0' to turn or '0.5 move = 0, 0.1, 0' to move");
            }
            auto key = std::find_if(keys.begin(), keys.end(), [&](const ClipKey& each) { return each.time == time; });
            if (key == keys.end()) key = keys.insert(keys.end(), ClipKey{time, {}});
            const Vec3 value = fields.vector(setting.key, {});
            if (rest.empty()) key->pose.turn = {value.x, value.y, value.z};
            else key->pose.move = value;
            last = std::max(last, time);
        }
        if (keys.empty()) throw ProjectError(file, section.line, "This joint needs lines such as '0 = 30, 0, 0'");
        std::sort(keys.begin(), keys.end(), [](const ClipKey& a, const ClipKey& b) { return a.time < b.time; });
        clip.joints[section.name] = std::move(keys);
    }
    if (!ownLength) clip.length = last > 0 ? last : 1;
    if (const std::string problem = problemOf(clip); !problem.empty()) throw ProjectError(file, 1, problem);
    return clip;
}

std::vector<Clip> loadClips(const std::filesystem::path& game) {
    std::vector<Clip> clips;
    std::error_code problem;
    for (std::filesystem::directory_iterator entry(game / "animations", problem), end; !problem && entry != end; entry.increment(problem)) {
        if (lowercase(toText(entry->path().extension())) != ".txt") continue;
        const std::string file = "animations/" + toText(entry->path().filename());
        clips.push_back(parseClip(readTextFile(entry->path(), file), toText(entry->path().stem()), file));
    }
    std::sort(clips.begin(), clips.end(), [](const Clip& a, const Clip& b) { return a.name < b.name; });
    return clips;
}

} // namespace accursed