// Made by AI
#include "accursed/editor/game_code.hpp"
#include "accursed/game/engine_modules.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <map>
#include <sstream>
#include <utility>

#include "accursed/editor/model_editor.hpp"
#include "accursed/project/game_files.hpp"

namespace accursed {

namespace fs = std::filesystem;

namespace {

// The engine's own files worth looking at first, and what is in them.
struct EngineFile {
    const char* what;
    const char* file;
};
constexpr std::array<EngineFile, 34> engineFiles{{
    {"What players and NPCs do", "engine/project/src/project_module.cpp"},
    {"Settings in game files", "engine/project/src/game_files.cpp"},
    {"Environments", "engine/world/src/default_environments.cpp"},
    {"Landscapes", "engine/blocks/src/landscapes.cpp"},
    {"Kinds of blocks", "engine/blocks/src/block_kinds.cpp"},
    {"Turning blocks", "engine/blocks/src/block_turn.cpp"},
    {"Models", "engine/project/src/model.cpp"},
    {"Joints from names", "engine/project/src/joints.cpp"},
    {"Rigs", "engine/rigging/src/rig.cpp"},
    {"Usual animations", "engine/animation/src/usual_clips.cpp"},
    {"Animation files", "engine/project/src/animation_files.cpp"},
    {"Glowing paint", "engine/project/src/glow.cpp"},
    {"Sounds, and how they fade", "engine/audio/src/audio_module.cpp"},
    {"Captions", "engine/captions/src/captions_module.cpp"},
    {"Keys, and telling keyboards apart", "engine/input/src/input_module.cpp"},
    {"What players can do", "engine/project/src/controls.cpp"},
    {"The settings menu", "engine/controls/src/controls_menu.cpp"},
    {"Moving and falling", "engine/physics/src/physics_module.cpp"},
    {"Cameras", "engine/rendering/src/cameras.cpp"},
    {"Lights and shadows", "engine/rendering/src/direct3d11_backend.cpp"},
    {"How NPCs think", "engine/ai/src/ai_module.cpp"},
    {"Trees, structures and biomes", "engine/building/src/building_module.cpp"},
    {"Values, items, quests and talks", "engine/gameplay/src/gameplay_module.cpp"},
    {"Commands", "engine/commands/src/commands_module.cpp"},
    {"Rules and scripts", "engine/modding/src/scripts.cpp"},
    {"Mods", "engine/modding/src/mods.cpp"},
    {"Texts, buttons and menus", "engine/interface/src/interface_module.cpp"},
    {"Particles and materials", "engine/effects/src/effects_module.cpp"},
    {"Music", "engine/music/src/music_module.cpp"},
    {"Saved games", "engine/saves/src/saves_module.cpp"},
    {"Playing together", "engine/network/src/network_module.cpp"},
    {"The console", "engine/console/src/console_module.cpp"},
    {"Which modules there are", "engine/game/src/engine_modules.cpp"},
    {"Starting a game", "engine/launcher/main.cpp"},
}};

std::string trim(const std::string& text) {
    const auto first = text.find_first_not_of(" \t\r");
    return first == std::string::npos ? "" : text.substr(first, text.find_last_not_of(" \t\r") - first + 1);
}

// One [heading] and what is under it. The first one is what comes before any heading.
struct Part {
    std::string kind, name;
    int line = 1, last = 1;
    std::map<std::string, std::string> settings;

    [[nodiscard]] std::string get(const std::string& key) const {
        const auto found = settings.find(key);
        return found == settings.end() ? "" : found->second;
    }
};

// Like parseText, but it goes on after a mistake.
std::vector<Part> partsOf(const fs::path& file) {
    std::vector<Part> parts(1);
    std::string text;
    try {
        text = readTextFile(file, toText(file.filename()));
    } catch (const std::exception&) {
        return parts;
    }
    std::istringstream lines(text.starts_with("\xEF\xBB\xBF") ? text.substr(3) : text);
    std::string raw;
    int number = 1, used = 1; // used is the last line that is not a note or empty, because notes belong to what follows
    for (; std::getline(lines, raw); ++number) {
        const std::string line = trim(raw);
        if (line.empty() || line.front() == '#') continue;
        if (line.front() == '[') {
            parts.back().last = used;
            const std::string inside = trim(line.substr(1, line.find(']') == std::string::npos ? std::string::npos : line.find(']') - 1));
            const auto space = inside.find_first_of(" \t");
            parts.push_back({lowercase(inside.substr(0, space)), space == std::string::npos ? "" : trim(inside.substr(space)), number, number, {}});
        } else if (const auto equals = line.find('='); equals != std::string::npos) {
            parts.back().settings.emplace(lowercase(trim(line.substr(0, equals))), trim(line.substr(equals + 1)));
        }
        used = number;
    }
    parts.back().last = used;
    return parts;
}

class Finder {
public:
    Finder(fs::path game, fs::path engine) : game_(std::move(game)), engine_(std::move(engine)) {}

    std::vector<CodeItem> find() {
        const fs::path file = game_ / "game.txt";
        const std::vector<Part> shared = partsOf(file);
        add(-1, CodeKind::game, "Game", file, shared.front());

        // In the order in which people look for them. Links are added once everything has its place.
        const int scenes = group(-1, "Scenes");
        for (const auto& name : modelNames(game_ / "scenes")) {
            const fs::path place = game_ / "scenes" / toPath(name + ".txt");
            const auto parts = partsOf(place);
            const std::string environment = parts.front().get("environment");
            const int scene = add(scenes, CodeKind::environment, environment.empty() ? name : name + " (" + environment + ")", place, parts.front());
            scenes_[name] = scene;
            std::map<std::string, const Part*> templates;
            for (const auto* all : {&shared, &parts}) {
                for (const auto& part : *all) {
                    if (part.kind == "template") templates[part.name] = &part;
                }
            }
            for (std::size_t i = 1; i < parts.size(); ++i) addPart(scene, place, parts[i], templates);
        }
        for (const auto& [title, kinds] : {std::pair<std::string, std::vector<std::string>>{"Templates", {"template"}}, {"Blocks", {"block", "tile", "substance", "style"}}, {"Sounds", {"sound"}}, {"Rules", {"value", "item", "crafting", "recipe", "station", "quest", "talk", "ability", "carrying", "skill", "perk", "leveling", "machine", "rule"}}, {"On the screen", {"text", "bar", "image", "button", "menu", "theme", "language"}}, {"Looks", {"effect", "material", "screen"}}, {"Nature", {"biome", "hollow", "cave", "plant", "structure", "structures", "rocks", "deposit", "ore", "soil", "fluid", "mix", "meteor", "meteors", "spawns"}}, {"Settings", {"saves", "save", "network", "console"}}, {"Controls", {"controls"}}, {"Modules", {"modules"}}}) {
            if (std::none_of(shared.begin(), shared.end(), [&](const Part& part) { return std::find(kinds.begin(), kinds.end(), part.kind) != kinds.end(); })) continue;
            const int under = group(-1, title);
            for (const auto& part : shared) {
                if (std::find(kinds.begin(), kinds.end(), part.kind) != kinds.end()) addPart(under, file, part, {});
            }
        }
        int models = -1, before = -1, kind = -1;
        for (const auto& saved : savedModels(game_)) {
            if (models < 0) models = group(-1, "Models");
            if (static_cast<int>(saved.kind) != before) {
                before = static_cast<int>(saved.kind);
                kind = group(models, modelKinds()[saved.kind].title);
            }
            const auto parts = partsOf(saved.file);
            const int model = add(kind, CodeKind::model, saved.name, saved.file, parts.front());
            items_[static_cast<std::size_t>(model)].last = parts.back().last;
            models_[modelKinds()[saved.kind].folder + "/" + saved.name] = model;
            for (std::size_t i = 1; i < parts.size(); ++i) add(model, CodeKind::part, parts[i].name, saved.file, parts[i]);
        }
        int animations = -1;
        for (const auto& name : modelNames(game_ / "animations")) {
            if (animations < 0) animations = group(-1, "Animations");
            const fs::path place = game_ / "animations" / toPath(name + ".txt");
            const auto parts = partsOf(place);
            const int animation = add(animations, CodeKind::animation, name, place, parts.front());
            items_[static_cast<std::size_t>(animation)].last = parts.back().last;
            animations_[name] = animation;
            for (std::size_t i = 1; i < parts.size(); ++i) add(animation, CodeKind::joint, parts[i].name, place, parts[i]);
        }
        for (const auto& [title, folder] : {std::pair<std::string, std::string>{"Structures", "structures"}, {"Scripts", "scripts"}, {"Languages", "languages"}, {"Additions", "add"}}) addFiles(-1, title, game_ / folder);
        std::vector<fs::path> mods;
        std::error_code none;
        for (fs::directory_iterator entry(game_ / "mods", none), end; !none && entry != end; entry.increment(none)) {
            std::error_code gone;
            if (fs::is_regular_file(entry->path() / "mod.txt", gone)) mods.push_back(entry->path());
        }
        std::sort(mods.begin(), mods.end());
        const int allMods = mods.empty() ? -1 : group(-1, "Mods");
        for (const auto& folder : mods) {
            const auto parts = partsOf(folder / "mod.txt");
            const int mod = add(allMods, CodeKind::game, toText(folder.filename()), folder / "mod.txt", parts.front());
            for (const char* within : {"add", "scenes", "structures", "scripts", "languages"}) addFiles(mod, within, folder / within);
        }
        if (!engine_.empty()) {
            const int code = group(-1, "The engine's own code (C++)");
            for (const auto& [what, path] : engineFiles) {
                std::error_code problem;
                if (fs::exists(engine_ / path, problem)) items_.push_back({CodeKind::engine, what, engine_ / path, 1, 1, code});
            }
        }
        addLinks();
        return inOrder();
    }

private:
    struct Link {
        int from = 0;
        std::string what, name;
        CodeKind kind = CodeKind::shared;
    };

    int group(int parent, const std::string& name) {
        items_.push_back({CodeKind::group, name, {}, 1, 1, parent});
        return static_cast<int>(items_.size()) - 1;
    }

    int add(int parent, CodeKind kind, const std::string& name, const fs::path& file, const Part& part) {
        items_.push_back({kind, name.empty() ? "(no name)" : name, file, part.line, part.last, parent});
        return static_cast<int>(items_.size()) - 1;
    }

    // A list of whole files.
    void addFiles(int parent, const std::string& title, const fs::path& folder) {
        const auto names = modelNames(folder);
        if (names.empty()) return;
        const int under = group(parent, title);
        for (const auto& name : names) {
            const fs::path file = folder / toPath(name + ".txt");
            const auto parts = partsOf(file);
            const int item = add(under, CodeKind::game, name, file, parts.front());
            items_[static_cast<std::size_t>(item)].last = parts.back().last;
        }
    }

    // One [heading] of game.txt or of a scene, and links to what it uses.
    void addPart(int parent, const fs::path& file, const Part& part, const std::map<std::string, const Part*>& templates) {
        CodeKind kind = CodeKind::object;
        std::string name = part.name;
        if (part.kind == "template") kind = CodeKind::shared;
        else if (part.kind == "block" || part.kind == "tile") kind = CodeKind::block;
        else if (part.kind == "light") kind = CodeKind::light, name = "light: " + name;
        else if (part.kind == "sound") kind = CodeKind::sound;
        else if (part.kind == "landscape") kind = CodeKind::landscape, name = "landscape";
        else if (part.kind == "controls") kind = CodeKind::game, name = "controls";
        else if (part.kind == "modules") kind = CodeKind::game, name = "modules";
        else if (part.kind != "object") kind = CodeKind::game, name = trim(part.kind + " " + name);
        if (kind == CodeKind::object) {
            std::string controls = part.get("controls");
            if (const auto from = templates.find(part.get("template")); controls.empty() && from != templates.end()) controls = from->second->get("controls");
            controls = lowercase(controls);
            if (controls == "player") kind = CodeKind::player, name += " (player)";
            if (controls == "npc") kind = CodeKind::npc, name += " (NPC)";
        }
        const int item = add(parent, kind, name, file, part);
        if (kind == CodeKind::shared) shared_[{file, part.name}] = item;
        if (kind == CodeKind::block) blocks_[{file, part.name}] = item;
        if (kind == CodeKind::sound) sounds_[part.name] = item;
        const auto link = [&](const std::string& key, CodeKind to) {
            if (const std::string value = part.get(key); !value.empty()) links_.push_back({item, key, value, to});
        };
        link("template", CodeKind::shared);
        link("model", CodeKind::model);
        link("animation", CodeKind::animation);
        for (const char* key : {"sound", "touch sound", "step sound", "jump sound", "chase sound", "dig sound", "build sound"}) link(key, CodeKind::sound);
        for (const char* key : {"surface", "under", "deep"}) {
            if (kind == CodeKind::landscape) link(key, CodeKind::block);
        }
        if (const std::string touched = part.get("when touched"); lowercase(touched).starts_with("go to ")) links_.push_back({item, "goes to", trim(touched.substr(6)), CodeKind::environment});
    }

    [[nodiscard]] int target(const Link& link) const {
        const auto in = [&](const auto& places, const auto& key) {
            const auto found = places.find(key);
            return found == places.end() ? -1 : found->second;
        };
        const fs::path& file = items_[static_cast<std::size_t>(link.from)].file;
        switch (link.kind) {
        case CodeKind::shared:
        case CodeKind::block: {
            // What a scene has of its own comes first.
            const auto& places = link.kind == CodeKind::block ? blocks_ : shared_;
            const int own = in(places, std::pair{file, link.name});
            return own >= 0 ? own : in(places, std::pair{game_ / "game.txt", link.name});
        }
        case CodeKind::model: return in(models_, link.name);
        case CodeKind::sound: return in(sounds_, link.name);
        case CodeKind::animation: {
            const int own = in(animations_, link.name);
            if (own >= 0) return own;
            // The animations that come with the engine are written in its own code.
            const bool usual = std::any_of(usualClips().begin(), usualClips().end(), [&](const Clip& clip) { return clip.name == link.name; });
            for (std::size_t i = 0; usual && i < items_.size(); ++i) {
                if (items_[i].kind == CodeKind::engine && items_[i].name == "Usual animations") return static_cast<int>(i);
            }
            return -1;
        }
        case CodeKind::environment: return in(scenes_, link.name);
        default: return -1;
        }
    }

    void addLinks() {
        for (const auto& link : links_) {
            const int to = target(link);
            if (to < 0) continue;
            CodeItem item = items_[static_cast<std::size_t>(to)];
            item.name = link.what + ": " + link.name;
            item.parent = link.from;
            item.link = true;
            items_.push_back(std::move(item));
        }
    }

    // Puts every item after the one it is listed under.
    [[nodiscard]] std::vector<CodeItem> inOrder() const {
        std::vector<CodeItem> result;
        std::map<int, std::vector<int>> under;
        for (std::size_t i = 0; i < items_.size(); ++i) under[items_[i].parent].push_back(static_cast<int>(i));
        const auto place = [&](const auto& self, int parent, int newParent) -> void {
            const auto found = under.find(parent);
            if (found == under.end()) return;
            for (const int i : found->second) {
                result.push_back(items_[static_cast<std::size_t>(i)]);
                result.back().parent = newParent;
                self(self, i, static_cast<int>(result.size()) - 1);
            }
        };
        place(place, -1, -1);
        return result;
    }

    fs::path game_, engine_;
    std::vector<CodeItem> items_;
    std::vector<Link> links_;
    std::map<std::pair<fs::path, std::string>, int> shared_, blocks_;
    std::map<std::string, int> scenes_, models_, animations_, sounds_;
};

} // namespace

std::vector<CodeItem> codeOf(const fs::path& game, const fs::path& engine) { return game.empty() ? std::vector<CodeItem>{} : Finder(game, engine).find(); }

std::optional<std::size_t> itemAt(const std::vector<CodeItem>& items, const fs::path& file, int line) {
    std::optional<std::size_t> best;
    for (std::size_t i = 0; i < items.size(); ++i) {
        const CodeItem& item = items[i];
        if (item.link || item.kind == CodeKind::group || item.file != file) continue;
        const bool around = line >= item.line && line <= item.last;
        // Without one around it, such as for a new line at the end, the last one that begins before it.
        if (!best) best = i;
        const CodeItem& before = items[*best];
        const bool beforeAround = line >= before.line && line <= before.last;
        if (around ? !beforeAround || item.last - item.line < before.last - before.line : !beforeAround && item.line <= line && item.line >= before.line) best = i;
    }
    return best;
}

fs::path engineNear(fs::path folder) {
    for (;;) {
        std::error_code problem;
        if (fs::exists(folder / engineFiles.front().file, problem)) return folder;
        if (folder.empty() || folder == folder.parent_path()) return {};
        folder = folder.parent_path();
    }
}

std::string engineFileFor(CodeKind kind) {
    switch (kind) {
    case CodeKind::environment: return "engine/world/src/default_environments.cpp";
    case CodeKind::landscape: return "engine/blocks/src/landscapes.cpp";
    case CodeKind::object:
    case CodeKind::player:
    case CodeKind::npc: return "engine/project/src/project_module.cpp";
    case CodeKind::light: return "engine/rendering/src/direct3d11_backend.cpp";
    case CodeKind::block: return "engine/blocks/src/block_kinds.cpp";
    case CodeKind::sound: return "engine/audio/src/audio_module.cpp";
    case CodeKind::model:
    case CodeKind::part: return "engine/project/src/model.cpp";
    case CodeKind::animation:
    case CodeKind::joint: return "engine/project/src/animation_files.cpp";
    case CodeKind::game:
    case CodeKind::shared: return "engine/project/src/game_files.cpp";
    default: return "";
    }
}

void checkEverything(const fs::path& folder) {
    checkGame(folder);
    // Also the models that no scene uses yet.
    for (const auto& saved : savedModels(folder)) (void)loadModel(saved.file, "models/" + modelKinds()[saved.kind].folder + "/" + saved.name + ".txt");
}

std::optional<int> lineOfProblem(const std::string& problem, const fs::path& file) {
    const auto comma = problem.find(", line ");
    if (comma == std::string::npos || comma == 0) return std::nullopt;
    const std::string named = problem.substr(0, comma), whole = toText(fs::path(file.generic_wstring()));
    if (!whole.ends_with(named) || (whole.size() > named.size() && whole[whole.size() - named.size() - 1] != '/')) return std::nullopt;
    int line = 0;
    const char* const from = problem.data() + comma + 7;
    const auto read = std::from_chars(from, problem.data() + problem.size(), line);
    return read.ec == std::errc{} && line > 0 ? std::optional(line) : std::nullopt;
}

std::vector<CodePiece> colorsOf(const std::wstring& line, bool cpp) {
    const auto first = line.find_first_not_of(L" \t");
    if (first == std::wstring::npos) return {};
    if (cpp) {
        // Notes, but not the // inside of a text such as "https://".
        bool inText = false;
        for (std::size_t i = first; i < line.size(); ++i) {
            if (line[i] == L'\\' && inText) ++i;
            else if (line[i] == L'"') inText = !inText;
            else if (!inText && line.compare(i, 2, L"//") == 0) return {{i, line.size(), CodeColor::note}};
        }
        return line[first] == L'#' ? std::vector<CodePiece>{{first, line.size(), CodeColor::heading}} : std::vector<CodePiece>{};
    }
    if (line[first] == L'#') return {{first, line.size(), CodeColor::note}};
    if (line[first] == L'[') return {{first, line.size(), CodeColor::heading}};
    const auto equals = line.find(L'=');
    return equals == std::wstring::npos || equals == first ? std::vector<CodePiece>{} : std::vector<CodePiece>{{first, equals, CodeColor::name}};
}

} // namespace accursed
