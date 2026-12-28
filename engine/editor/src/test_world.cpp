// Made by AI
// The test world: a scene with one of everything, written as text like any other
// scene. To add something to it, add a few lines here.

#include <algorithm>
#include <cstdio>
#include <vector>

#include "accursed/editor/model_editor.hpp"
#include "accursed/editor/test_view.hpp"

namespace accursed {

namespace {

namespace fs = std::filesystem;

// The settings of one [object], and room for it.
struct Thing {
    std::string name, settings;
};

std::string value(const Section& section, const std::string& key) {
    for (const auto& setting : section.settings) {
        if (setting.key == key) return setting.value;
    }
    return "";
}

std::string text(double number) {
    char result[32];
    std::snprintf(result, sizeof(result), "%g", number);
    return result;
}

class Writer {
public:
    explicit Writer(bool flat) : flat_(flat) {}

    void add(const std::string& text) { all_ += text; }
    // across and deep say where it is in 3D. In 2D, everything is in one line.
    void place(const Thing& thing, double across, double deep, const std::string& kind = "object", double up = 0) {
        all_ += "\n[" + kind + " " + thing.name + "]\nposition = " + text(across) + ", " + text(up) + (flat_ ? "" : ", " + text(deep)) + "\non ground = yes\n" + thing.settings;
    }
    // Next to each other: in rows from front to back in 3D, and further to the right in 2D.
    void show(const std::vector<Thing>& things, double apart) {
        constexpr std::size_t inRow = 10;
        for (std::size_t i = 0; i < things.size(); ++i) {
            if (flat_) {
                place(things[i], along_, 0);
                along_ += apart;
                continue;
            }
            const std::size_t row = i / inRow, here = std::min(inRow, things.size() - row * inRow);
            place(things[i], (static_cast<double>(i % inRow) - (static_cast<double>(here) - 1) / 2) * apart, deep_ + static_cast<double>(row) * 3);
        }
        if (!things.empty()) deep_ += static_cast<double>((things.size() - 1) / inRow + 1) * 3;
    }
    [[nodiscard]] double deep() const { return deep_; }
    [[nodiscard]] double along() const { return along_; }
    [[nodiscard]] std::string take() { return std::move(all_); }

private:
    bool flat_;
    std::string all_;
    double deep_ = 5, along_ = 4; // of the next row
};

} // namespace

std::string testWorldText(const fs::path& game, const TestWorld& world, const std::string& open, const GameExtras& extras) {
    const auto shared = parseText(readTextFile(game / "game.txt", "game.txt"), "game.txt");

    // Every model by kind, also the open one that may not be saved yet.
    std::map<std::string, std::vector<std::string>> models;
    for (const auto& saved : savedModels(game)) models[modelKinds()[saved.kind].folder].push_back(modelKinds()[saved.kind].folder + "/" + saved.name);
    for (const auto& [name, model] : extras.models) {
        auto& same = models[name.substr(0, name.find('/'))];
        if (std::find(same.begin(), same.end(), name) == same.end()) same.push_back(name);
    }
    const std::string openKind = open.substr(0, open.find('/'));
    const auto called = [](const std::string& model) { return model.substr(model.find('/') + 1); };

    Writer to(world.flat);
    to.add(std::string("# Everything in this game, to try out.\n\nenvironment = ") + (world.flat ? "2D" : "3D") + "\n");
    to.add(world.night ? "background = #070A16\ndaylight = #20263C\n" : "background = #8FC1E8\n");

    // The ground is made of the first blocks that are solid.
    std::vector<std::string> ground;
    for (const auto& section : shared) {
        if ((section.kind == "block" || section.kind == "tile") && lowercase(value(section, "solid")) != "no") ground.push_back(section.name);
    }
    if (ground.empty()) {
        ground.push_back("test ground");
        to.add("\n[block test ground]\ncolor = #6FA35B\n");
    }
    to.add("\n[landscape]\nshape = level\ndepth = 8\ncaves = no\nview = 48\nsurface = " + ground[0] + "\n");
    if (ground.size() > 1) to.add("under = " + ground[1] + "\n");
    if (ground.size() > 2) to.add("deep = " + ground[2] + "\n");

    // Without a file it is only seen in the captions.
    to.add(std::string("\n[sound ") + testSound + "]\ncaption = Test sound\nvolume = 8\n");
    to.place({"speaker", std::string("size = 0.6, 0.6, 0.6\ncolor = #E8B23A\nbody = still\nsound = ") + testSound + "\n"}, world.flat ? -2 : 5, 1);

    // The player: the open model, or else the game's own.
    Thing player{"player", "controls = player\n"};
    std::string body = openKind == "player" ? open : "";
    const auto own = std::find_if(shared.begin(), shared.end(), [](const Section& section) { return section.kind == "template" && lowercase(value(section, "controls")) == "player"; });
    if (own != shared.end()) {
        player.settings = "template = " + own->name + "\n";
        if (!body.empty()) player.settings += "model = " + body + "\n";
        else body = value(*own, "model");
    } else {
        if (body.empty() && !models["player"].empty()) body = models["player"].front();
        player.settings += body.empty() ? "size = 0.8, 1.8, 0.8\ncolor = orange\n" : "model = " + body + "\n";
    }
    to.place(player, 0, 0);

    std::vector<Thing> characters, enemies, others, shown;
    std::vector<std::string> used{body};
    const auto isUsed = [&](const std::string& model) { return std::find(used.begin(), used.end(), model) != used.end(); };
    for (const auto& section : shared) {
        if (section.kind != "template" || (own != shared.end() && section.name == own->name)) continue;
        const std::string model = value(section, "model"), controls = lowercase(value(section, "controls"));
        if (controls == "player") continue;
        const bool enemy = model.starts_with("enemy/") || !value(section, "chases").empty();
        (controls != "npc" ? others : enemy ? enemies : characters).push_back({section.name, "template = " + section.name + "\n"});
        if (controls == "npc") used.push_back(model);
    }
    for (const auto& model : models["player"]) {
        if (!isUsed(model)) characters.push_back({called(model), "model = " + model + "\ncontrols = npc\nwanders = 4\n"});
    }
    for (const auto& model : models["enemy"]) {
        if (!isUsed(model)) enemies.push_back({called(model), "model = " + model + "\ncontrols = npc\nwanders = 6\nchases = 8\n"});
    }
    if (!open.empty() && openKind != "player") {
        // Right in front of the player, where it stays.
        shown.push_back({called(open) + " to look at", "model = " + open + "\n"});
        to.show(shown, 2);
    }

    std::vector<Thing> things;
    for (const auto& model : models["item"]) things.push_back({called(model), "model = " + model + "\n"});
    to.show(things, 1.5);

    std::vector<Thing> blocks;
    std::vector<std::string> inBlocks;
    for (const auto& section : shared) {
        if (section.kind != "block" && section.kind != "tile") continue;
        Thing block{section.name, "body = still\n"};
        for (const char* key : {"model", "color", "light", "light reach", "light strength"}) {
            const std::string set = value(section, key);
            if (!set.empty() && !(std::string(key) == "color" && !value(section, "model").empty())) block.settings += std::string(key) + " = " + set + "\n";
        }
        inBlocks.push_back(value(section, "model"));
        blocks.push_back(std::move(block));
    }
    for (const std::string kind : {"block", "tile"}) {
        if (kind == "tile" && !world.flat) continue; // these are only seen from the front
        for (const auto& model : models[kind]) {
            if (std::find(inBlocks.begin(), inBlocks.end(), model) == inBlocks.end()) blocks.push_back({called(model), "model = " + model + "\nbody = still\n"});
        }
    }
    to.show(blocks, 2);
    to.show(others, 3);

    // Each animation on the player's model.
    if (!body.empty()) {
        std::vector<std::string> clips;
        for (const auto& clip : usualClips()) clips.push_back(clip.name);
        for (const auto& name : modelNames(game / "animations")) {
            if (std::find(clips.begin(), clips.end(), name) == clips.end()) clips.push_back(name);
        }
        std::vector<Thing> dancers;
        for (const auto& clip : clips) dancers.push_back({"shows " + clip, "model = " + body + "\nanimation = " + clip + "\n"});
        to.show(dancers, 2);
    }

    // Things to push, climb, bounce and pick up, on the left.
    to.add("\n# To try the physics: crates to push, a ball that bounces, steps to climb and a coin to pick up.\n");
    for (int i = 0; i < 2; ++i) to.place({"crate " + std::to_string(i + 1), "size = 0.9, 0.9, 0.9\ncolor = #B98A4B\nbody = moving\n"}, -4 - 2 * i, 1);
    to.place({"ball", "size = 0.6, 0.6, 0.6\ncolor = red\nbody = moving\nbounce = 0.9\nfriction = 1\n"}, -8, 1, "object", 4);
    for (int i = 0; i < 3; ++i) {
        to.place({"step " + std::to_string(i + 1), "size = 2, " + std::to_string(i + 1) + ", 2\ncolor = gray\nbody = still\n"}, -11 - 2 * i, 1);
    }
    to.place({"coin", "size = 0.5, 0.5, 0.5\ncolor = yellow\nwhen touched = disappear\n"}, -15, 1, "object", 3.3);

    double at = 7;
    for (const auto& one : characters) {
        to.place(one, world.flat ? at + 2 : 9 + static_cast<double>((static_cast<int>(at) / 3) % 3) * 2, at - 4);
        at += 3;
    }
    // Far away, so there is time to look around first.
    at = 0;
    for (const auto& one : enemies) {
        to.place(one, world.flat ? -30 - at : 14 - at, to.deep() + 14);
        at += 4;
    }

    if (world.night) {
        const std::vector<std::pair<std::string, std::string>> lights{{"red light", "red"}, {"blue light", "#3060FF"}, {"green light", "#30FF50"}};
        for (std::size_t i = 0; i < lights.size(); ++i) {
            const double step = static_cast<double>(i);
            to.place({lights[i].first, "color = " + lights[i].second + "\nreach = 9\nstrength = 2\n"}, world.flat ? 8 + step * 9 : (step - 1) * 7, 6, "light", 2);
        }
    }
    return to.take();
}

} // namespace accursed