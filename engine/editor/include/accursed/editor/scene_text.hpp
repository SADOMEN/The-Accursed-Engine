// Made by AI
#pragma once

// Changes one thing at a time in the text of a scene or of game.txt, and leaves the rest as the
// person wrote it: the notes, the order and the empty lines. This knows nothing about windows.

#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "accursed/project/text_file.hpp"

namespace accursed {

using SettingList = std::vector<std::pair<std::string, std::string>>;

// Sections are told apart by the line of their [heading], counted from 1. 0 is the top of the
// file, before the first heading. After a change, look the lines up again.
class SceneText {
public:
    SceneText() = default;
    explicit SceneText(const std::string& text);

    [[nodiscard]] std::string text() const;
    bool operator==(const SceneText&) const = default;

    [[nodiscard]] std::vector<Section> sections() const; // without the top. Fails for a mistake in the text
    [[nodiscard]] bool has(int heading) const;           // whether there is a heading on this line
    [[nodiscard]] int lines() const { return static_cast<int>(lines_.size()); }
    [[nodiscard]] std::string kind(int heading) const;   // such as "object"
    [[nodiscard]] std::string name(int heading) const;
    [[nodiscard]] int find(const std::string& kind, const std::string& name) const; // the heading, or -1
    // One that no section of this kind has yet, such as "crate 2".
    [[nodiscard]] std::string freeName(const std::string& kind, const std::string& wanted) const;

    [[nodiscard]] std::optional<std::string> get(int heading, const std::string& key) const;
    void set(int heading, const std::string& key, const std::string& value); // an empty value takes the line away
    int add(const std::string& kind, const std::string& name, const SettingList& settings); // at the end
    int copy(int heading, const std::string& name);                                         // right after it
    void fill(int heading, const SettingList& settings); // only these, instead of all it had
    void rename(int heading, const std::string& name);
    void remove(int heading);

private:
    [[nodiscard]] std::size_t endOf(int heading) const;  // the line after its last setting, counted from 0
    [[nodiscard]] std::optional<std::size_t> lineOf(int heading, const std::string& key) const;

    std::vector<std::string> lines_;
    bool windowsLines_ = false, mark_ = false;
};

// Such as 1.25, without zeros at the end.
[[nodiscard]] std::string numberText(double value);
// With z only when the scene has three directions.
[[nodiscard]] std::string vectorText(const Vec3& value, bool three = true);

// Writes the file in one go, so a running game never reads half of it.
void saveText(const std::filesystem::path& file, const std::string& text);

} // namespace accursed
