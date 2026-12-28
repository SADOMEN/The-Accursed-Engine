// Made by AI
#include "accursed/project/text_file.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <map>
#include <optional>
#include <sstream>

namespace accursed {

namespace {

std::string trim(const std::string& text) {
    const auto first = text.find_first_not_of(" \t\r");
    if (first == std::string::npos) return {};
    return text.substr(first, text.find_last_not_of(" \t\r") - first + 1);
}

std::optional<double> toNumber(const std::string& text) {
    double value = 0;
    const char* end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, value);
    if (result.ec != std::errc{} || result.ptr != end || !std::isfinite(value)) return std::nullopt;
    return value;
}

const std::map<std::string, Color>& namedColors() {
    static const std::map<std::string, Color> colors{
        {"white", {0.95f, 0.95f, 0.95f}},  {"black", {0.05f, 0.05f, 0.05f}}, {"gray", {0.45f, 0.48f, 0.55f}},
        {"grey", {0.45f, 0.48f, 0.55f}},   {"red", {0.86f, 0.25f, 0.25f}},   {"orange", {0.95f, 0.55f, 0.15f}},
        {"yellow", {0.95f, 0.82f, 0.30f}}, {"green", {0.30f, 0.62f, 0.33f}}, {"blue", {0.27f, 0.45f, 0.80f}},
        {"purple", {0.55f, 0.35f, 0.75f}}, {"pink", {0.93f, 0.55f, 0.70f}},  {"brown", {0.48f, 0.33f, 0.22f}}};
    return colors;
}

} // namespace

std::string lowercase(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(),
                   [](char letter) { return letter >= 'A' && letter <= 'Z' ? static_cast<char>(letter + 32) : letter; });
    return text;
}

std::vector<Section> parseText(const std::string& text, const std::string& file) {
    std::vector<Section> sections{{.file = file}};
    // Some editors start a file with an invisible mark.
    std::istringstream lines(text.starts_with("\xEF\xBB\xBF") ? text.substr(3) : text);
    std::string raw;
    for (int number = 1; std::getline(lines, raw); ++number) {
        const std::string line = trim(raw);
        if (line.empty() || line.front() == '#') continue;

        if (line.front() == '[') {
            if (line.back() != ']') throw ProjectError(file, number, "This heading needs a ] at the end");
            const std::string inside = trim(line.substr(1, line.size() - 2));
            const auto space = inside.find_first_of(" \t");
            const std::string kind = lowercase(inside.substr(0, space));
            if (kind.empty()) throw ProjectError(file, number, "This heading is empty");
            sections.push_back({kind, space == std::string::npos ? "" : trim(inside.substr(space)), file, number, {}});
            continue;
        }

        const auto equals = line.find('=');
        if (equals == std::string::npos) {
            throw ProjectError(file, number, "Expected 'name = value', a [heading] or a note starting with #");
        }
        Setting setting{lowercase(trim(line.substr(0, equals))), trim(line.substr(equals + 1)), file, number};
        if (setting.key.empty()) throw ProjectError(file, number, "There is no name before the =");
        if (setting.value.empty()) throw ProjectError(file, number, "'" + setting.key + "' has no value after the =");
        auto& settings = sections.back().settings;
        const auto same = std::find_if(settings.begin(), settings.end(),
                                       [&](const Setting& other) { return other.key == setting.key; });
        if (same != settings.end()) {
            throw ProjectError(file, number, "'" + setting.key + "' was already set on line " + std::to_string(same->line));
        }
        settings.push_back(std::move(setting));
    }
    return sections;
}

const Setting* Fields::find(const std::string& key) {
    asked_.insert(key);
    const auto found = std::find_if(section_.settings.begin(), section_.settings.end(),
                                    [&](const Setting& setting) { return setting.key == key; });
    return found == section_.settings.end() ? nullptr : &*found;
}

std::string Fields::text(const std::string& key, const std::string& otherwise) {
    const auto* setting = find(key);
    return setting ? setting->value : otherwise;
}

double Fields::number(const std::string& key, double otherwise) {
    const auto* setting = find(key);
    if (!setting) return otherwise;
    if (const auto value = toNumber(setting->value)) return *value;
    throw ProjectError(setting->file, setting->line, "'" + key + "' should be a number, such as 5 or 0.5");
}

bool Fields::yes(const std::string& key, bool otherwise) {
    const auto* setting = find(key);
    if (!setting) return otherwise;
    const std::string value = lowercase(setting->value);
    if (value == "yes") return true;
    if (value == "no") return false;
    throw ProjectError(setting->file, setting->line, "'" + key + "' should be yes or no");
}

Vec3 Fields::vector(const std::string& key, Vec3 otherwise) {
    const auto* setting = find(key);
    if (!setting) return otherwise;
    std::vector<double> numbers;
    std::istringstream parts(setting->value + ",");
    std::string item;
    bool good = true;
    while (std::getline(parts, item, ',')) {
        const auto value = toNumber(trim(item));
        good = good && value.has_value();
        numbers.push_back(value.value_or(0));
    }
    if (!good || numbers.size() < 2 || numbers.size() > 3) {
        throw ProjectError(setting->file, setting->line,
                           "'" + key + "' should be two or three numbers with commas, such as 4, 0.5 or 4, 0.5, 2");
    }
    return {numbers.at(0), numbers.at(1), numbers.size() == 3 ? numbers.at(2) : otherwise.z};
}

Color Fields::color(const std::string& key, Color otherwise) {
    const auto* setting = find(key);
    if (!setting) return otherwise;
    const std::string value = lowercase(setting->value);
    if (const auto named = namedColors().find(value); named != namedColors().end()) return named->second;
    unsigned mixed = 0;
    if (value.size() == 7 && value.front() == '#') {
        const char* end = value.data() + value.size();
        const auto result = std::from_chars(value.data() + 1, end, mixed, 16);
        if (result.ec == std::errc{} && result.ptr == end) {
            const auto part = [&](int shift) { return static_cast<float>((mixed >> shift) & 0xFF) / 255.0f; };
            return {part(16), part(8), part(0)};
        }
    }
    std::string known;
    for (const auto& [name, color] : namedColors()) known += (known.empty() ? "" : ", ") + name;
    throw ProjectError(setting->file, setting->line,
                       "'" + setting->value + "' is not a colour. Use a code such as #FF8800, or one of: " + known);
}

std::vector<Setting> Fields::others() const {
    std::vector<Setting> left;
    for (const auto& setting : section_.settings) {
        if (!asked_.contains(setting.key)) left.push_back(setting);
    }
    return left;
}

void Fields::finish() const {
    for (const auto& setting : section_.settings) {
        if (asked_.contains(setting.key)) continue;
        std::string known;
        for (const auto& key : asked_) known += (known.empty() ? "" : ", ") + key;
        throw ProjectError(setting.file, setting.line,
                           "There is no setting named '" + setting.key + "' here. The choices are: " + known);
    }
}

} // namespace accursed
