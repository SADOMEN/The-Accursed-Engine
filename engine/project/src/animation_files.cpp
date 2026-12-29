// Made by AI
// Reads and writes the text files in a game's animations folder.

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <fstream>

#include "accursed/project/game_files.hpp"

namespace accursed {

namespace {
// In the order of Happening::Hit.
constexpr std::array<const char*, 6> sides{"none", "above", "front", "back", "left", "right"};
} // namespace

Clip parseClip(const std::string& text, const std::string& name, const std::string& file) {
    Clip clip{.name = name};
    const auto sections = parseText(text, file);
    Fields top(sections.front());
    clip.repeat = top.yes("repeat", true);
    const bool ownLength = top.find("length") != nullptr;
    clip.length = top.number("length", 0);
    clip.happening.fall = top.number("fall", 0);
    if (const auto* hit = top.find("hit")) {
        const std::string from = top.text("hit", "");
        const auto found = std::find(sides.begin(), sides.end(), from);
        if (found == sides.end()) throw ProjectError(file, hit->line, "'hit' should be above, front, back, left, right or none");
        clip.happening.hit = static_cast<Happening::Hit>(found - sides.begin());
    }
    clip.happening.hitTime = top.number("hit time", clip.happening.hitTime);
    clip.happening.hitSpeed = top.number("hit speed", clip.happening.hitSpeed);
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

std::string writeClip(const Clip& clip) {
    const auto number = [](double value) {
        char text[32];
        std::snprintf(text, sizeof(text), "%.3f", value);
        std::string result = text;
        result.erase(result.find_last_not_of('0') + 1);
        if (result.back() == '.') result.pop_back();
        return result == "-0" ? std::string("0") : result;
    };
    const auto three = [&](double a, double b, double c) { return number(a) + ", " + number(b) + ", " + number(c) + "\n"; };
    std::string text = "# An animation. Each line is a time in seconds, and how far the joint is turned then, in degrees.\n\n";
    text += "length = " + number(clip.length) + "\nrepeat = " + (clip.repeat ? "yes" : "no") + "\n";
    const Happening& happening = clip.happening;
    if (happening.fall > 0) text += "fall = " + number(happening.fall) + "\n";
    if (happening.hit != Happening::Hit::none) {
        text += std::string("hit = ") + sides.at(static_cast<std::size_t>(happening.hit)) + "\nhit time = " + number(happening.hitTime) + "\nhit speed = " + number(happening.hitSpeed) + "\n";
    }
    for (const auto& [joint, keys] : clip.joints) {
        text += "\n[joint " + joint + "]\n";
        for (const auto& [time, pose] : keys) {
            text += number(time) + " = " + three(pose.turn.x, pose.turn.y, pose.turn.z);
            if (pose.move != Vec3{}) text += number(time) + " move = " + three(pose.move.x, pose.move.y, pose.move.z);
        }
    }
    return text;
}

void saveClip(const Clip& clip, const std::filesystem::path& path) {
    if (const std::string problem = problemOf(clip); !problem.empty()) throw ProjectError(problem);
    std::filesystem::create_directories(path.parent_path());
    auto unfinished = path;
    unfinished += ".saving";
    {
        std::ofstream stream(unfinished, std::ios::binary);
        stream << writeClip(clip);
        stream.flush();
        if (!stream) throw ProjectError("Could not save " + toText(path));
    }
    std::filesystem::rename(unfinished, path);
}

std::vector<Clip> loadClips(const Assets& assets) {
    std::vector<Clip> clips;
    for (const auto& file : assets.list("animations", {".txt"})) {
        clips.push_back(parseClip(readTextFile(*assets.find(file), file), toText(toPath(file).stem()), file));
    }
    std::sort(clips.begin(), clips.end(), [](const Clip& a, const Clip& b) { return a.name < b.name; });
    return clips;
}

std::vector<Clip> loadClips(const std::filesystem::path& game) { return loadClips(*openAssets({game})); }

} // namespace accursed
