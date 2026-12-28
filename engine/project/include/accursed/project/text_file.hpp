// Made by AI
#pragma once

#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include "accursed/rendering/backend.hpp"
#include "accursed/world/environment.hpp"

namespace accursed {

// A mistake in a game's files. The message says which file and line.
class ProjectError : public std::runtime_error {
public:
    explicit ProjectError(const std::string& problem) : std::runtime_error(problem) {}
    ProjectError(const std::string& file, int line, const std::string& problem)
        : std::runtime_error(file + ", line " + std::to_string(line) + ": " + problem) {}
};

// One "key = value" line.
struct Setting {
    std::string key, value;
    std::string file;
    int line = 0;
};

// A "[kind name]" line and the settings under it.
struct Section {
    std::string kind, name;
    std::string file;
    int line = 1;
    std::vector<Setting> settings;
};

// Splits a file into sections. The first one has no kind, and holds the
// settings that come before any [heading]. Lines starting with # are notes.
[[nodiscard]] std::vector<Section> parseText(const std::string& text, const std::string& file);

// Reads a section's settings by key, turning them into numbers, colours and so on.
class Fields {
public:
    explicit Fields(const Section& section) : section_(section) {}

    // Null when the setting is missing.
    [[nodiscard]] const Setting* find(const std::string& key);

    [[nodiscard]] std::string text(const std::string& key, const std::string& otherwise);
    [[nodiscard]] double number(const std::string& key, double otherwise);
    [[nodiscard]] bool yes(const std::string& key, bool otherwise);
    // Two or three numbers. With two, z comes from otherwise.
    [[nodiscard]] Vec3 vector(const std::string& key, Vec3 otherwise);
    [[nodiscard]] Color color(const std::string& key, Color otherwise);

    // Refuses settings nobody asked for, which are usually spelling mistakes.
    void finish() const;
    // The settings nobody asked for, instead of refusing them.
    [[nodiscard]] std::vector<Setting> others() const;
    [[nodiscard]] const std::set<std::string>& asked() const { return asked_; }

private:
    const Section& section_;
    std::set<std::string> asked_;
};

[[nodiscard]] std::string lowercase(std::string text);

} // namespace accursed
