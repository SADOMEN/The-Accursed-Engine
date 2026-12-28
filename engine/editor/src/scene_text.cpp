// Made by AI
#include "accursed/editor/scene_text.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>

#include "accursed/project/model.hpp"

namespace accursed {

namespace {

std::string plain(const std::string& line) {
    const auto first = line.find_first_not_of(" \t"), last = line.find_last_not_of(" \t");
    return first == std::string::npos ? "" : line.substr(first, last - first + 1);
}

bool isHeading(const std::string& line) { return plain(line).starts_with('['); }

// The two halves of "[kind name]".
std::pair<std::string, std::string> headingOf(const std::string& line) {
    std::string inside = plain(line);
    inside = plain(inside.substr(1, inside.find(']') - 1));
    const auto space = inside.find_first_of(" \t");
    return {lowercase(inside.substr(0, space)), space == std::string::npos ? "" : plain(inside.substr(space))};
}

std::string heading(const std::string& kind, const std::string& name) { return "[" + kind + (name.empty() ? "" : " " + name) + "]"; }

// The key of a "key = value" line, or empty.
std::string keyOf(const std::string& line) {
    const std::string text = plain(line);
    const auto equals = text.find('=');
    return text.starts_with('#') || equals == std::string::npos ? "" : lowercase(plain(text.substr(0, equals)));
}

} // namespace

SceneText::SceneText(const std::string& text) {
    constexpr const char* mark = "\xEF\xBB\xBF";
    mark_ = text.starts_with(mark);
    std::string line;
    for (std::size_t i = mark_ ? 3 : 0; i < text.size(); ++i) {
        if (text[i] == '\r') {
            windowsLines_ = true;
            continue;
        }
        if (text[i] == '\n') lines_.push_back(std::exchange(line, {}));
        else line += text[i];
    }
    if (!line.empty()) lines_.push_back(std::move(line));
}

std::string SceneText::text() const {
    std::string all = mark_ ? "\xEF\xBB\xBF" : "";
    for (const auto& line : lines_) all += line + (windowsLines_ ? "\r\n" : "\n");
    return all;
}

std::vector<Section> SceneText::sections() const {
    auto all = parseText(text(), "scene");
    if (!all.empty()) all.erase(all.begin());
    return all;
}

bool SceneText::has(int heading) const { return heading == 0 || (heading > 0 && static_cast<std::size_t>(heading) <= lines_.size() && isHeading(lines_[static_cast<std::size_t>(heading) - 1])); }
std::string SceneText::kind(int heading) const { return heading == 0 || !has(heading) ? "" : headingOf(lines_[static_cast<std::size_t>(heading) - 1]).first; }
std::string SceneText::name(int heading) const { return heading == 0 || !has(heading) ? "" : headingOf(lines_[static_cast<std::size_t>(heading) - 1]).second; }

int SceneText::find(const std::string& kind, const std::string& name) const {
    for (std::size_t i = 0; i < lines_.size(); ++i) {
        if (isHeading(lines_[i]) && headingOf(lines_[i]) == std::pair{kind, name}) return static_cast<int>(i) + 1;
    }
    return -1;
}

std::string SceneText::freeName(const std::string& kind, const std::string& wanted) const {
    if (find(kind, wanted) < 0) return wanted;
    // "crate 2" goes on with "crate 3", and not with "crate 2 2".
    std::string start = wanted;
    const auto space = wanted.rfind(' ');
    if (space != std::string::npos && space > 0 && space + 1 < wanted.size() && std::all_of(wanted.begin() + static_cast<std::ptrdiff_t>(space) + 1, wanted.end(), [](char c) { return c >= '0' && c <= '9'; })) start = wanted.substr(0, space);
    for (int number = 2;; ++number) {
        const std::string name = start + " " + std::to_string(number);
        if (find(kind, name) < 0) return name;
    }
}

std::size_t SceneText::endOf(int heading) const {
    std::size_t end = static_cast<std::size_t>(heading);
    for (std::size_t i = end; i < lines_.size() && !isHeading(lines_[i]); ++i) {
        if (!keyOf(lines_[i]).empty()) end = i + 1;
    }
    if (heading == 0 && end == 0) {
        while (end < lines_.size() && plain(lines_[end]).starts_with('#')) ++end; // after the notes at the top
    }
    return end;
}

std::optional<std::size_t> SceneText::lineOf(int heading, const std::string& key) const {
    for (std::size_t i = static_cast<std::size_t>(heading); i < lines_.size() && !isHeading(lines_[i]); ++i) {
        if (keyOf(lines_[i]) == key) return i;
    }
    return std::nullopt;
}

std::optional<std::string> SceneText::get(int heading, const std::string& key) const {
    const auto line = lineOf(heading, key);
    return line ? std::optional(plain(lines_[*line].substr(lines_[*line].find('=') + 1))) : std::nullopt;
}

void SceneText::set(int heading, const std::string& key, const std::string& value) {
    const auto line = lineOf(heading, key);
    if (value.empty()) {
        if (line) lines_.erase(lines_.begin() + static_cast<std::ptrdiff_t>(*line));
    } else if (line) lines_[*line] = lines_[*line].substr(0, lines_[*line].find('=') + 1) + " " + value;
    else lines_.insert(lines_.begin() + static_cast<std::ptrdiff_t>(endOf(heading)), key + " = " + value);
}

int SceneText::add(const std::string& kind, const std::string& name, const SettingList& settings) {
    while (!lines_.empty() && plain(lines_.back()).empty()) lines_.pop_back();
    if (!lines_.empty()) lines_.push_back("");
    lines_.push_back(heading(kind, name));
    const int line = static_cast<int>(lines_.size());
    for (const auto& [key, value] : settings) lines_.push_back(key + " = " + value);
    return line;
}

int SceneText::copy(int from, const std::string& name) {
    const std::size_t end = endOf(from);
    std::vector<std::string> added{"", heading(kind(from), name)};
    added.insert(added.end(), lines_.begin() + from, lines_.begin() + static_cast<std::ptrdiff_t>(end));
    lines_.insert(lines_.begin() + static_cast<std::ptrdiff_t>(end), added.begin(), added.end());
    return static_cast<int>(end) + 2;
}

void SceneText::fill(int at, const SettingList& settings) {
    const auto first = lines_.begin() + at;
    lines_.erase(first, lines_.begin() + static_cast<std::ptrdiff_t>(endOf(at)));
    std::vector<std::string> added;
    for (const auto& [key, value] : settings) added.push_back(key + " = " + value);
    lines_.insert(lines_.begin() + at, added.begin(), added.end());
}

void SceneText::rename(int at, const std::string& name) { lines_.at(static_cast<std::size_t>(at) - 1) = heading(kind(at), name); }

void SceneText::remove(int at) {
    std::size_t end = endOf(at);
    if (end < lines_.size() && plain(lines_[end]).empty()) ++end; // one empty line goes with it
    lines_.erase(lines_.begin() + at - 1, lines_.begin() + static_cast<std::ptrdiff_t>(end));
}

std::string numberText(double value) {
    char text[64];
    std::snprintf(text, sizeof(text), "%.3f", value);
    std::string result = text;
    result.erase(result.find_last_not_of('0') + 1);
    if (result.back() == '.') result.pop_back();
    return result == "-0" ? "0" : result;
}

std::string vectorText(const Vec3& value, bool three) { return numberText(value.x) + ", " + numberText(value.y) + (three ? ", " + numberText(value.z) : ""); }

void saveText(const std::filesystem::path& file, const std::string& text) {
    std::filesystem::create_directories(file.parent_path());
    auto unfinished = file;
    unfinished += ".saving";
    {
        std::ofstream to(unfinished, std::ios::binary | std::ios::trunc);
        to << text;
        to.close();
        if (!to) throw ProjectError("Could not save " + toText(file));
    }
    std::filesystem::rename(unfinished, file);
}

} // namespace accursed
