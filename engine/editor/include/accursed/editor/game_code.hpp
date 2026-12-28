#pragma once

// Finds the code behind everything in a game: which file and which lines make
// each environment, object, NPC, light, block, model and animation. It reads
// files as they are, so it also works while they have mistakes in them.
// The window that shows it is in engine/editor/app/code_window.cpp.

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "accursed/rendering/rendering.hpp"
#include "accursed/world/world_module.hpp"

namespace accursed {

enum class CodeKind { group, game, environment, landscape, object, player, npc, light, shared, block, sound, model, part, animation, joint, engine };

struct CodeItem {
    CodeKind kind = CodeKind::group;
    std::string name;           // as it is shown in the list
    std::filesystem::path file; // empty for a group
    int line = 1, last = 1;     // where it is in the file, starting at 1
    int parent = -1;            // the item it is listed under, or -1
    bool link = false;          // only points to something that has an item of its own

    bool operator==(const CodeItem&) const = default;
};

// Everything in a game, and each item after the one it is listed under. engine
// is the folder with the engine's own code, or empty to leave that out.
[[nodiscard]] std::vector<CodeItem> codeOf(const std::filesystem::path& game, const std::filesystem::path& engine = {});

// The item for a line of a file: the smallest one around it.
[[nodiscard]] std::optional<std::size_t> itemAt(const std::vector<CodeItem>& items, const std::filesystem::path& file, int line);

// The folder with the engine's own code, looking in this folder and then in the
// ones around it. Empty when only the programs are there.
[[nodiscard]] std::filesystem::path engineNear(std::filesystem::path folder);

// The part of the engine that makes this kind of thing work, from the engine's folder.
[[nodiscard]] std::string engineFileFor(CodeKind kind);

// Reads a whole game the way playing it does. Fails with the file and the line of the first mistake.
void checkGame(const std::filesystem::path& game, World& world, Rendering& rendering);

// The line that a mistake in this file is on, or empty when it is about something else.
[[nodiscard]] std::optional<int> lineOfProblem(const std::string& problem, const std::filesystem::path& file);

// How the pieces of one line are colored.
enum class CodeColor { plain, note, heading, name };
struct CodePiece {
    std::size_t from = 0, to = 0;
    CodeColor color = CodeColor::plain;

    bool operator==(const CodePiece&) const = default;
};
// Only the pieces that are not plain. cpp is for the engine's own code.
[[nodiscard]] std::vector<CodePiece> colorsOf(const std::wstring& line, bool cpp);

} // namespace accursed
