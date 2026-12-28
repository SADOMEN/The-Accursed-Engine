// Made by AI
// What the Code window lists, where it goes, and what it says about mistakes.

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>

#include "accursed/editor/game_code.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/platform/platform.hpp"
#include "accursed/project/model.hpp"
#include "check.hpp"

using namespace accursed;
namespace fs = std::filesystem;

namespace {

// A copy of a game in a temporary folder, removed again afterwards.
struct Copy {
    fs::path folder = fs::temp_directory_path() / ("accursed-code-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    explicit Copy(const fs::path& game) { fs::copy(game, folder, fs::copy_options::recursive); }
    ~Copy() {
        std::error_code ignored;
        fs::remove_all(folder, ignored);
    }
    void write(const std::string& file, const std::string& text) const { std::ofstream(folder / file, std::ios::binary) << text; }
};

const CodeItem* find(const std::vector<CodeItem>& items, CodeKind kind, const std::string& name, bool link = false) {
    const auto found = std::find_if(items.begin(), items.end(), [&](const CodeItem& item) { return item.kind == kind && item.name == name && item.link == link; });
    return found == items.end() ? nullptr : &*found;
}

std::string lineOf(const fs::path& file, int wanted) {
    std::ifstream from(file);
    std::string line;
    for (int i = 0; i < wanted; ++i) std::getline(from, line);
    if (!line.empty() && line.back() == '\r') line.pop_back();
    return line;
}

} // namespace

int main(int count, char** arguments) {
    if (count < 2) return 2;
    const fs::path root = arguments[1], sample = root / "games" / "block-worlds";

    test("everything in a level is listed, with the right lines", [&] {
        const auto items = codeOf(sample, root);
        const auto* villager = find(items, CodeKind::npc, "villager (NPC)");
        CHECK(villager != nullptr);
        CHECK(villager->file == sample / "scenes" / "blocks.txt");
        CHECK(lineOf(villager->file, villager->line) == "[object villager]");
        CHECK(lineOf(villager->file, villager->last) == "position = 4, 0, 4");
        CHECK(find(items, CodeKind::environment, "blocks (3D)") != nullptr);
        CHECK(find(items, CodeKind::landscape, "landscape") != nullptr);
        CHECK(find(items, CodeKind::player, "player (player)") != nullptr);
        CHECK(find(items, CodeKind::object, "door") != nullptr);
        CHECK(find(items, CodeKind::shared, "wendigo") != nullptr);
        CHECK(find(items, CodeKind::block, "AI_grass") != nullptr);
        CHECK(find(items, CodeKind::engine, "Landscapes") != nullptr);
        for (const auto& item : items) {
            if (item.kind == CodeKind::group) continue;
            CHECK(fs::exists(item.file));
            CHECK(item.line >= 1 && item.last >= item.line);
        }
    });
    test("an item comes after the one it is listed under", [&] {
        const auto items = codeOf(sample, root);
        for (std::size_t i = 0; i < items.size(); ++i) CHECK(items[i].parent < static_cast<int>(i));
        CHECK(std::any_of(items.begin(), items.end(), [](const CodeItem& item) { return item.kind == CodeKind::light; }));
    });
    test("links go to what an object uses", [&] {
        const auto items = codeOf(sample, root);
        const auto* link = find(items, CodeKind::shared, "template: villager", true);
        const auto* target = find(items, CodeKind::shared, "villager");
        CHECK(link && target);
        CHECK(link->file == target->file && link->line == target->line);
        const auto* scene = find(items, CodeKind::environment, "goes to: tiles", true);
        CHECK(scene && scene->file == sample / "scenes" / "tiles.txt");
    });
    test("every engine file that is named exists", [&] {
        CHECK(engineNear(root / "games" / "block-worlds") == root);
        for (int kind = 0; kind <= static_cast<int>(CodeKind::engine); ++kind) {
            const std::string file = engineFileFor(static_cast<CodeKind>(kind));
            CHECK(file.empty() || fs::exists(root / file));
        }
        const auto items = codeOf(sample, root);
        CHECK(std::count_if(items.begin(), items.end(), [](const CodeItem& item) { return item.kind == CodeKind::engine && !item.link; }) == 34);
    });
    test("rules, menus, scripts, structures and mods are listed too", [&] {
        const fs::path village = root / "games" / "village";
        const auto items = codeOf(village);
        for (const char* name : {"value hearts", "talk hello", "rule heal", "menu bag", "effect fire", "plant AI_tree", "network", "AI_house", "welcome", "golden-gems"}) CHECK(find(items, CodeKind::game, name) != nullptr);
        const auto* hearts = find(items, CodeKind::game, "value hearts");
        CHECK(hearts && lineOf(hearts->file, hearts->line) == "[value hearts]");
        checkEverything(village);
    });
    test("a line belongs to the smallest thing around it", [&] {
        const auto items = codeOf(sample);
        const auto* villager = find(items, CodeKind::npc, "villager (NPC)");
        const auto at = itemAt(items, villager->file, villager->last);
        CHECK(at && items[*at] == *villager);
        const auto top = itemAt(items, villager->file, 1);
        CHECK(top && items[*top].kind == CodeKind::environment);
        const auto model = std::find_if(items.begin(), items.end(), [](const CodeItem& item) { return item.kind == CodeKind::part; });
        CHECK(model != items.end());
        const auto part = itemAt(items, model->file, model->line + 1);
        CHECK(part && items[*part].kind == CodeKind::part);
        CHECK(!itemAt(items, sample / "nothing.txt", 1));
    });
    test("a game with mistakes can still be listed", [&] {
        const Copy copy(sample);
        copy.write("scenes/blocks.txt", "environment = 3D\nnonsense\n[object one\nposition = 1\n[]\n[object two]\n");
        const auto items = codeOf(copy.folder);
        const auto* two = find(items, CodeKind::object, "two");
        CHECK(two && two->line == 6);
        CHECK(codeOf(copy.folder / "nowhere").size() <= 2);
        CHECK(codeOf({}).empty());
    });
    test("mistakes are found with their file and line", [&] {
        const Copy copy(sample);
        const auto problem = [&]() -> std::string {
            try {
                checkEverything(copy.folder);
                return "";
            } catch (const std::exception& error) {
                return error.what();
            }
        };
        const fs::path scene = copy.folder / "scenes" / "blocks.txt";
        CHECK(problem().empty());
        copy.write("scenes/blocks.txt", "environment = 3D\n\n[object a]\nsise = 1, 1, 1\n");
        CHECK(lineOfProblem(problem(), scene) == 4);
        CHECK(!lineOfProblem(problem(), copy.folder / "game.txt"));
        copy.write("scenes/blocks.txt", "environment = 9D\n");
        CHECK(lineOfProblem(problem(), scene) == 1);
        copy.write("scenes/blocks.txt", "environment = 3D\n[object a]\nmodel = player/AI_explorer\nanimation = moonwalk\n");
        CHECK(problem().find("moonwalk") != std::string::npos);
        copy.write("scenes/blocks.txt", "environment = 3D\n");
        CHECK(problem().empty());
        copy.write("models/block/broken.txt", "[part a]\nsize = big\n"); // used nowhere yet
        CHECK(lineOfProblem(problem(), copy.folder / "models" / "block" / "broken.txt") == 2);
        CHECK(!lineOfProblem("Something else went wrong", scene));
    });
    test("lines have colors", [] {
        CHECK((colorsOf(L"# a note", false) == std::vector<CodePiece>{{0, 8, CodeColor::note}}));
        CHECK((colorsOf(L"[object a]", false) == std::vector<CodePiece>{{0, 10, CodeColor::heading}}));
        CHECK((colorsOf(L"size = 1", false) == std::vector<CodePiece>{{0, 5, CodeColor::name}}));
        CHECK(colorsOf(L"", false).empty());
        CHECK((colorsOf(L"call(\"http://x\"); // why", true) == std::vector<CodePiece>{{18, 24, CodeColor::note}}));
        CHECK(colorsOf(L"int a = 1;", true).empty());
    });
    return failures == 0 ? 0 : 1;
}