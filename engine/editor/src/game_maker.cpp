// Made by AI
#include "accursed/editor/game_maker.hpp"

#include <algorithm>
#include <stdexcept>

#include "accursed/project/game_files.hpp"

namespace accursed {

namespace fs = std::filesystem;

namespace {

constexpr const char* usualAutosave = "60"; // seconds

struct Start {
    std::string name, environment; // the lines at the top
    bool ground = false, flat = false, fromAbove = false;
};
const std::vector<Start>& starts() {
    static const std::vector<Start> all{
        {"3D, with a landscape of blocks", "environment = 3D", true},
        {"2D, with a landscape of tiles", "environment = 2D", true, true},
        {"3D, with a floor", "environment = 3D"},
        {"2D, with a floor", "environment = 2D", false, true},
        {"2.5D, seen from the side", "environment = 2.5D"},
        {"2.5D, seen from above", "environment = 2.5D\nstyle = angled-view", false, false, true},
    };
    return all;
}

} // namespace

const std::vector<std::string>& sceneStarts() {
    static const std::vector<std::string> names = [] {
        std::vector<std::string> all;
        for (const auto& start : starts()) all.push_back(start.name);
        return all;
    }();
    return names;
}

std::string newSceneText(std::size_t number, const std::string& gameText) {
    const Start& start = starts().at(number);
    std::vector<std::string> blocks;
    std::string player;
    for (const auto& section : SceneText(gameText).sections()) {
        Fields fields(section);
        if ((section.kind == "block" || section.kind == "tile") && fields.yes("solid", true)) blocks.push_back(section.name);
        if (section.kind == "template" && lowercase(fields.text("controls", "")) == "player") player = section.name;
    }
    std::string text = start.environment + "\nbackground = #8FC1E8\n";
    const std::string who = player.empty() ? std::string("controls = player\nsize = ") + (start.fromAbove ? "0.8, 0.8, 1.8" : "0.8, 1.8, 0.8") + "\ncolor = orange\n" : "template = " + player + "\n";
    if (start.ground) {
        if (blocks.empty()) {
            const std::string kind = start.flat ? "tile" : "block";
            text += "\n[" + kind + " grass]\ncolor = #6FA35B\n\n[" + kind + " dirt]\ncolor = #8A5A34\n\n[" + kind + " stone]\ncolor = #8B909C\n";
            blocks = {"grass", "dirt", "stone"};
        }
        text += "\n[landscape]\nshape = hills\nseed = 1\nsurface = " + blocks[0] + "\nunder = " + blocks[std::min<std::size_t>(1, blocks.size() - 1)] + "\ndeep = " + blocks[std::min<std::size_t>(2, blocks.size() - 1)] + "\n";
        return text + "\n[object player]\nposition = 0, 0" + (start.flat ? "" : ", 0") + "\n" + who;
    }
    // The top of the floor is at height 0.
    if (start.fromAbove) {
        text += "\n[object floor]\nposition = 0, 0, -0.5\nsize = 30, 30, 1\ncolor = #7C8A6E\nbody = still\n";
        return text + "\n[object player]\nposition = 0, 0, 1\n" + who;
    }
    text += std::string("\n[object floor]\nposition = 0, -0.5") + (start.flat ? "\nsize = 30, 1" : ", 0\nsize = 30, 1, 30") + "\ncolor = #7C8A6E\nbody = still\n";
    return text + "\n[object player]\nposition = 0, 1" + (start.flat ? "" : ", 0") + "\n" + who;
}

std::string problemWithName(const std::string& name) {
    if (name.empty()) return "It needs a name";
    if (name.size() > 60) return "That name is too long";
    if (name.find_first_of("\\/:*?\"<>|[]=;,#%") != std::string::npos || name.front() == ' ' || name.back() == ' ' || name.back() == '.' || name.front() == '.') return "A name cannot have any of these: \\ / : * ? \" < > | [ ] = ; , # %";
    // Windows keeps these for itself.
    const std::string low = lowercase(name);
    for (const std::string own : {"con", "prn", "aux", "nul"}) {
        if (low == own) return "Windows does not allow that name";
    }
    if (low.size() == 4 && (low.starts_with("com") || low.starts_with("lpt")) && low[3] >= '0' && low[3] <= '9') return "Windows does not allow that name";
    return "";
}

void makeScene(const fs::path& game, const std::string& name, std::size_t start) {
    if (const std::string problem = problemWithName(name); !problem.empty()) throw std::runtime_error(problem);
    const fs::path file = game / "scenes" / toPath(name + ".txt");
    if (fs::exists(file)) throw std::runtime_error("There is already a scene named '" + name + "'");
    saveText(file, newSceneText(start, readTextFile(game / "game.txt", "game.txt")));
}

fs::path makeGame(const fs::path& where, const std::string& title, std::size_t start, bool mainMenu) {
    if (const std::string problem = problemWithName(title); !problem.empty()) throw std::runtime_error(problem);
    const fs::path folder = where / toPath(title);
    if (fs::exists(folder) && !fs::is_empty(folder)) throw std::runtime_error("There is already a folder named '" + title + "' there, with something in it");
    const std::string scene = "world";
    SceneText text("title = " + title + "\nwindow = 1280, 720\nstart = " + scene + "\n");
    if (mainMenu) setMainMenu(text, {.there = true, .types = {scene}});
    saveText(folder / "scenes" / (scene + ".txt"), newSceneText(start, text.text()));
    saveText(folder / "game.txt", text.text());
    return folder;
}

MainMenuSettings mainMenuOf(const SceneText& game) {
    MainMenuSettings settings;
    const int menu = game.find("main", "menu");
    settings.there = menu > 0;
    if (settings.there) {
        settings.title = game.get(menu, "title").value_or("");
        settings.text = game.get(menu, "text").value_or("");
        settings.picture = game.get(menu, "picture").value_or("");
        settings.scene = game.get(menu, "scene").value_or("");
        settings.worlds = lowercase(game.get(menu, "worlds").value_or("yes")) != "no";
    }
    for (const auto& section : game.sections()) {
        if (section.kind != "world" || !section.name.starts_with("type ")) continue;
        settings.types.push_back(game.get(section.line, "scene").value_or(section.name.substr(5)));
    }
    if (settings.types.empty()) settings.types.push_back(game.get(0, "start").value_or(""));
    if (settings.there) settings.autosave = game.get(game.find("saves", ""), "autosave").value_or("0") != "0";
    return settings;
}

void setMainMenu(SceneText& game, const MainMenuSettings& settings) {
    const auto types = [&] {
        std::vector<Section> all;
        for (const auto& section : game.sections()) {
            if (section.kind == "world" && section.name.starts_with("type ")) all.push_back(section);
        }
        return all;
    };
    const auto sceneOf = [&](const Section& type) { return game.get(type.line, "scene").value_or(type.name.substr(5)); };
    if (!settings.there) {
        // Without a menu there is no making of worlds either, so all of it goes.
        for (;;) {
            const auto all = game.sections();
            const auto found = std::find_if(all.begin(), all.end(), [](const Section& section) { return section.kind == "main" || (section.kind == "world" && section.name.starts_with("type ")); });
            if (found == all.end()) return;
            game.remove(found->line);
        }
    }
    int menu = game.find("main", "menu");
    if (menu < 0) menu = game.add("main", "menu", {});
    game.set(menu, "title", settings.title);
    game.set(menu, "text", settings.text);
    game.set(menu, "picture", settings.picture);
    game.set(menu, "scene", settings.scene);
    game.set(menu, "worlds", settings.worlds ? "" : "no");

    // World types that are not wanted go, and new ones come. The others keep what was written there.
    for (bool gone = true; std::exchange(gone, false);) {
        for (const auto& type : types()) {
            if (std::find(settings.types.begin(), settings.types.end(), sceneOf(type)) != settings.types.end()) continue;
            game.remove(type.line);
            gone = true;
            break;
        }
    }
    const std::string start = game.get(0, "start").value_or("");
    const bool onlyStart = settings.types.empty() || (settings.types.size() == 1 && settings.types.front() == start);
    for (const auto& scene : settings.types) {
        const auto all = types();
        if (onlyStart || std::any_of(all.begin(), all.end(), [&](const Section& type) { return sceneOf(type) == scene; })) continue;
        (void)game.add("world", "type " + scene, {{"title", scene}});
    }
    int saves = game.find("saves", "");
    if (settings.autosave && saves < 0) saves = game.add("saves", "", {});
    if (saves > 0 && settings.autosave != (game.get(saves, "autosave").value_or("0") != "0")) game.set(saves, "autosave", settings.autosave ? usualAutosave : "0");
}

} // namespace accursed
