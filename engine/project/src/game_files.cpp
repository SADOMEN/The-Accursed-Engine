// Turns a game's text files into data. To add a new setting, read it in
// readObject, readScene or loadGame, and describe it in docs/making-a-game.md.

#include "accursed/project/game_files.hpp"

#include "accursed/world/geometry.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
#include <system_error>

namespace accursed {

namespace {

namespace fs = std::filesystem;

using Templates = std::map<std::string, Section>;

std::string readFile(const fs::path& path, const std::string& name) {
    std::ifstream file(path, std::ios::binary);
    if (!file) throw ProjectError("Could not open " + name);
    return {std::istreambuf_iterator<char>(file), {}};
}

// Loads each model once, the first time something uses it.
class Models {
public:
    explicit Models(fs::path folder) : folder_(std::move(folder)) {}

    std::shared_ptr<const Model> get(const Setting& setting) {
        const auto& name = setting.value;
        if (const auto found = loaded_.find(name); found != loaded_.end()) return found->second;
        const std::string file = "models/" + name + ".txt";
        const fs::path path = folder_ / "models" / toPath(name + ".txt");
        if (name.find("..") != std::string::npos || !fs::exists(path)) {
            throw ProjectError(setting.file, setting.line, "There is no model named '" + name + "'. Expected " + file);
        }
        return loaded_[name] = std::make_shared<const Model>(loadModel(path, file));
    }

private:
    fs::path folder_;
    std::map<std::string, std::shared_ptr<const Model>> loaded_;
};

// Settings on the object win over the ones from its template.
Section withTemplate(const Section& object, const Templates& templates) {
    const auto chosen = std::find_if(object.settings.begin(), object.settings.end(),
                                     [](const Setting& setting) { return setting.key == "template"; });
    if (chosen == object.settings.end()) return object;
    const auto found = templates.find(chosen->value);
    if (found == templates.end()) {
        throw ProjectError(chosen->file, chosen->line, "There is no template named '" + chosen->value + "'");
    }
    Section result = object;
    for (const auto& setting : found->second.settings) {
        const bool replaced = std::any_of(object.settings.begin(), object.settings.end(),
                                          [&](const Setting& own) { return own.key == setting.key; });
        if (!replaced) result.settings.push_back(setting);
    }
    return result;
}

TouchAction readTouch(Fields& fields) {
    const auto* setting = fields.find("when touched");
    if (!setting) return {};
    const std::string value = lowercase(setting->value);
    if (value == "disappear") return {TouchAction::Kind::disappear, {}};
    if (value == "restart") return {TouchAction::Kind::restart, {}};
    if (value.starts_with("go to ")) {
        const auto name = setting->value.find_first_not_of(" \t", 6);
        return {TouchAction::Kind::goTo, setting->value.substr(name)};
    }
    throw ProjectError(setting->file, setting->line, "'when touched' should be disappear, restart or go to <scene>");
}

ObjectData readObject(const Section& section, Models& models) {
    Fields fields(section);
    ObjectData object{.name = section.name, .file = section.file, .line = section.line};
    (void)fields.find("template"); // already used by withTemplate

    object.placement.position = fields.vector("position", {});
    const Vec3 turn = fields.vector("turn", {});
    object.placement.turn = {turn.x, turn.y, turn.z};
    if (const auto* model = fields.find("model")) object.model = models.get(*model);
    object.ownSize = fields.find("size") != nullptr;
    object.ownSpacing = fields.find("spacing") != nullptr;
    const Vec3 size = fields.vector("size", object.model ? boundsOf(*object.model).size() : Vec3{1, 1, 1});

    Look look{.color = fields.color("color", {0.8f, 0.8f, 0.8f}), .size = size};
    look.layer = static_cast<int>(std::clamp(fields.number("layer", 0), -1e6, 1e6));
    if (fields.yes("visible", true)) object.look = look;

    object.touched = readTouch(fields);
    if (const auto* controls = fields.find("controls")) {
        if (lowercase(controls->value) != "player") {
            throw ProjectError(controls->file, controls->line, "'controls' should be player");
        }
        object.player = true;
    }
    object.speed = fields.number("speed", object.speed);
    object.jump = fields.number("jump", object.jump);

    // Players move and touchable things can be touched, unless told otherwise.
    const std::string usual = object.player ? "moving"
                              : object.touched.kind != TouchAction::Kind::nothing ? "sensor" : "none";
    const std::string kind = lowercase(fields.text("body", usual));
    Body body{.size = size};
    body.velocity = fields.vector("velocity", {});
    body.bounce = fields.number("bounce", body.bounce);
    body.friction = fields.number("friction", body.friction);
    body.gravity = fields.number("gravity", body.gravity);
    if (kind == "still") body.kind = BodyKind::still;
    else if (kind == "moving") body.kind = BodyKind::moving;
    else if (kind == "sensor") body.kind = BodyKind::sensor;
    else if (kind != "none") {
        const auto* setting = fields.find("body");
        throw ProjectError(setting->file, setting->line, "'body' should be still, moving, sensor or none");
    }
    if (kind != "none") object.body = body;
    if (object.player && kind != "moving") {
        throw ProjectError(section.file, section.line, "A player needs 'body = moving'");
    }
    if (object.touched.kind != TouchAction::Kind::nothing && kind == "none") {
        throw ProjectError(section.file, section.line, "An object with 'when touched' cannot have 'body = none'");
    }

    if (const auto* setting = fields.find("copies")) {
        const Vec3 copies = fields.vector("copies", {1, 1, 1});
        double total = 1;
        for (const double count : {copies.x, copies.y, copies.z}) {
            if (count < 1 || count != std::floor(count)) {
                throw ProjectError(setting->file, setting->line, "'copies' should be whole numbers of 1 or more");
            }
            total *= count;
        }
        if (total > 100000) throw ProjectError(setting->file, setting->line, "That is more than 100000 copies");
        object.copies = {static_cast<int>(copies.x), static_cast<int>(copies.y), static_cast<int>(copies.z)};
    }
    object.spacing = fields.vector("spacing", size);
    fields.finish();
    return object;
}

void addTemplate(Templates& templates, const Section& section, Models& models) {
    if (section.name.empty()) throw ProjectError(section.file, section.line, "A template needs a name");
    for (const auto& setting : section.settings) {
        if (setting.key == "template") {
            throw ProjectError(setting.file, setting.line, "A template cannot use another template");
        }
    }
    (void)readObject(section, models); // so mistakes show even before it is used
    if (!templates.emplace(section.name, section).second) {
        throw ProjectError(section.file, section.line, "There is already a template named '" + section.name + "'");
    }
}

SceneData readScene(const std::vector<Section>& sections, const std::string& name, Templates templates,
                    Models& models) {
    const Section& top = sections.front();
    Fields fields(top);
    SceneData scene{.name = name, .file = top.file};
    const auto optional = [&](const std::string& key) -> std::optional<std::string> {
        const auto* setting = fields.find(key);
        return setting ? std::optional(setting->value) : std::nullopt;
    };
    scene.environment.environment = fields.text("environment", "");
    if (scene.environment.environment.empty()) {
        throw ProjectError(top.file, 1, "A scene needs a line such as 'environment = 2D'");
    }
    scene.environment.style = optional("style");
    scene.environment.space = optional("space");
    scene.environment.layout = optional("layout");
    scene.environment.regions = optional("regions");
    scene.environment.lookup = optional("lookup");
    scene.camera = fields.text("camera", "");
    scene.background = fields.color("background", scene.background);
    if (fields.find("gravity")) scene.gravity = fields.vector("gravity", {});
    scene.lookAt = fields.vector("look at", {});
    scene.fallLimit = fields.number("fall limit", scene.fallLimit);
    fields.finish();

    for (const auto& section : sections) {
        if (section.kind == "template") addTemplate(templates, section, models);
    }
    for (const auto& section : sections) {
        if (section.kind.empty() || section.kind == "template") continue;
        if (section.kind != "object") {
            throw ProjectError(section.file, section.line, "A scene can only have [object ...] and [template ...]");
        }
        scene.objects.push_back(readObject(withTemplate(section, templates), models));
    }
    return scene;
}

std::string sceneNames(const GameData& game) {
    std::string names;
    for (const auto& [name, scene] : game.scenes) names += (names.empty() ? "" : ", ") + name;
    return names;
}

std::vector<fs::path> sceneFiles(const fs::path& folder) {
    std::vector<fs::path> files;
    std::error_code problem;
    for (fs::directory_iterator entry(folder / "scenes", problem), end; !problem && entry != end; entry.increment(problem)) {
        if (lowercase(toText(entry->path().extension())) == ".txt") files.push_back(entry->path());
    }
    std::sort(files.begin(), files.end());
    return files;
}

} // namespace

ObjectData fitted(ObjectData object, bool zIsHeight) {
    if (!object.model || !object.look) return object;
    using namespace geometry;
    if (zIsHeight && !object.ownSize) {
        object.look->size = swapUp(object.look->size);
        if (object.body) object.body->size = object.look->size;
    }
    if (!object.ownSpacing) object.spacing = object.look->size;
    const Vec3 size = object.look->size;

    const Bounds bounds = boundsOf(*object.model);
    const Vec3 middle = bounds.middle();
    // Measured from the middle of the body, which reaches down half its height.
    const double height = zIsHeight ? size.z : size.y;
    Look look = lookOf(*object.model, {middle.x, bounds.low.y + height / 2, middle.z});
    if (zIsHeight) {
        for (auto& part : look.parts) {
            part = {swapUp(part.position), swapUp(part.turn), swapUp(part.size), part.color};
        }
    }
    object.look->parts = std::move(look.parts);
    return object;
}

std::vector<Placement> placesOf(const ObjectData& object) {
    std::vector<Placement> places;
    for (int x = 0; x < object.copies.at(0); ++x) {
        for (int y = 0; y < object.copies.at(1); ++y) {
            for (int z = 0; z < object.copies.at(2); ++z) {
                Placement place = object.placement;
                place.position.x += x * object.spacing.x;
                place.position.y += y * object.spacing.y;
                place.position.z += z * object.spacing.z;
                places.push_back(place);
            }
        }
    }
    return places;
}

GameData loadGame(const fs::path& folder) {
    if (!fs::exists(folder / "game.txt")) {
        throw ProjectError("There is no game.txt in " + toText(folder));
    }
    const auto sections = parseText(readFile(folder / "game.txt", "game.txt"), "game.txt");

    GameData game;
    Fields fields(sections.front());
    game.title = fields.text("title", "The Accursed Engine");
    if (const auto* setting = fields.find("window")) {
        const Vec3 window = fields.vector("window", {});
        if (window.x < 100 || window.y < 100 || window.x > 10000 || window.y > 10000) {
            throw ProjectError(setting->file, setting->line, "'window' should be a width and height such as 1280, 720");
        }
        game.width = static_cast<int>(window.x);
        game.height = static_cast<int>(window.y);
    }

    Templates templates;
    Models models(folder);
    for (const auto& section : sections) {
        if (section.kind.empty()) continue;
        if (section.kind == "template") {
            addTemplate(templates, section, models);
        } else if (section.kind == "modules") {
            for (const auto& setting : section.settings) game.modules[setting.key] = setting.value;
        } else {
            throw ProjectError(section.file, section.line, "game.txt can only have [modules] and [template ...]");
        }
    }

    for (const auto& path : sceneFiles(folder)) {
        const std::string file = "scenes/" + toText(path.filename());
        const std::string name = toText(path.stem());
        game.scenes.emplace(name, readScene(parseText(readFile(path, file), file), name, templates, models));
    }
    if (game.scenes.empty()) throw ProjectError("There are no scenes. Add a .txt file to the scenes folder");

    const auto* start = fields.find("start");
    fields.finish();
    if (start) {
        if (!game.scenes.contains(start->value)) {
            throw ProjectError(start->file, start->line, "There is no scene named '" + start->value +
                                                             "'. The choices are: " + sceneNames(game));
        }
        game.start = start->value;
    } else if (game.scenes.size() == 1) {
        game.start = game.scenes.begin()->first;
    } else {
        throw ProjectError("game.txt needs a line such as 'start = " + game.scenes.begin()->first + "'");
    }

    for (const auto& [name, scene] : game.scenes) {
        for (const auto& object : scene.objects) {
            if (object.touched.kind == TouchAction::Kind::goTo && !game.scenes.contains(object.touched.scene)) {
                throw ProjectError(object.file, object.line, "'when touched' goes to '" + object.touched.scene +
                                                                 "', but the scenes are: " + sceneNames(game));
            }
        }
    }
    return game;
}

SaveTimes saveTimes(const fs::path& folder) {
    auto files = sceneFiles(folder);
    files.push_back(folder / "game.txt");
    std::error_code problem;
    for (fs::recursive_directory_iterator entry(folder / "models", problem), end; !problem && entry != end;
         entry.increment(problem)) {
        if (lowercase(toText(entry->path().extension())) == ".txt") files.push_back(entry->path());
    }
    SaveTimes times;
    for (const auto& file : files) {
        std::error_code gone;
        const auto time = fs::last_write_time(file, gone);
        if (!gone) times[file] = time;
    }
    return times;
}

} // namespace accursed
