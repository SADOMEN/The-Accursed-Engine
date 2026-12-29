// Made by AI
#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>

#include "accursed/editor/viewport.hpp"
#include "accursed/project/game_files.hpp"
#include "accursed/project/skin.hpp"
#include "accursed/world/geometry.hpp"
#include "accursed/project/face_grids.hpp"
#include "accursed/project/smooth.hpp"
#include "check.hpp"
#include "mesh_checks.hpp"

using namespace accursed;
namespace fs = std::filesystem;

namespace {

fs::path root; // the engine's folder

Model base(const std::string& name) { return loadModel(root / "base-models" / (name + ".txt"), name); }

// The editor's picture, with a mouse that tests can move.
struct Editing {
    Kernel kernel;
    ModelEditor editor;
    std::unique_ptr<Viewport> view;
    explicit Editing(const std::string& model) {
        kernel.add(makePlatform({.width = 400, .height = 300, .visible = false}));
        kernel.add(std::make_unique<WorldModule>(EnvironmentChoice{.environment = "3D"}));
        kernel.add(makeRendering());
        kernel.start();
        editor.start(base(model));
        view = std::make_unique<Viewport>(kernel, editor);
        view->frame();
    }
    ~Editing() { view.reset(); }
    void button(MouseButton which, bool down, Vec3 at) {
        kernel.messages().publish(MouseButtonChanged{which, down, static_cast<int>(at.x), static_cast<int>(at.y)});
    }
    void drag(Vec3 from, Vec3 to, MouseButton which = MouseButton::left) {
        button(which, true, from);
        for (int i = 1; i <= 10; ++i) {
            const Vec3 at = geometry::plus(from, geometry::times(geometry::minus(to, from), i / 10.0));
            kernel.messages().publish(MouseMoved{static_cast<int>(at.x), static_cast<int>(at.y)});
        }
        button(which, false, to);
    }
    void move(Vec3 at) { kernel.messages().publish(MouseMoved{static_cast<int>(at.x), static_cast<int>(at.y)}); }
    void click(Vec3 at, bool shift = false) {
        move(at);
        for (const bool down : {true, false}) {
            kernel.messages().publish(MouseButtonChanged{MouseButton::left, down, static_cast<int>(at.x), static_cast<int>(at.y), shift});
        }
    }
    // Keys by name, such as "g x 1 enter". A capital letter holds Shift.
    void keys(const std::string& names) {
        std::istringstream words(names);
        for (std::string word; words >> word;) {
            const bool ctrl = word.starts_with("ctrl+"), alt = word.starts_with("alt+");
            if (ctrl || alt) word = word.substr(word.find('+') + 1);
            const bool shift = word.size() == 1 && word[0] >= 'A' && word[0] <= 'Z';
            if (shift) word[0] = static_cast<char>(word[0] - 'A' + 'a');
            CHECK(view->key(word, shift, ctrl, alt));
        }
    }
    // How many pixels are not background.
    int drawn() {
        const Image image = kernel.get<Rendering>().capture();
        int count = 0;
        for (std::size_t i = 0; i < image.pixels.size(); i += 4) {
            if (image.pixels[i] != image.pixels[0] || image.pixels[i + 1] != image.pixels[1] || image.pixels[i + 2] != image.pixels[2]) ++count;
        }
        return count;
    }
    const ModelPart& part(const std::string& name) {
        for (const auto& piece : editor.model().parts) {
            if (piece.name == name) return piece;
        }
        throw std::runtime_error("no part named " + name);
    }
};

} // namespace

int main(int count, char** arguments) {
    if (count != 2) return 2;
    root = arguments[1];

    test("every base model has as many parts as its name says", [] {
        int found = 0;
        for (const auto& kind : modelKinds()) {
            const auto names = modelNames(root / "base-models" / kind.folder);
            CHECK(!names.empty());
            for (const auto& name : names) {
                const Model model = base(kind.folder + "/" + name);
                CHECK(model.base == name);
                CHECK(name.ends_with("_" + std::to_string(model.parts.size())));
                CHECK(boundsOf(model).low.y >= -0.05);
                if (kind.folder == "block" || kind.folder == "tile") {
                    const Bounds bounds = boundsOf(model);
                    CHECK(bounds.low.x >= -0.5 && bounds.high.x <= 0.5 && bounds.high.y <= 1 && bounds.high.z <= 0.5);
                }
                ++found;
            }
        }
        CHECK(found >= 20);
        CHECK((modelNames(root / "base-models/player") ==
               std::vector<std::string>{"AI_Block_Base_Model_2", "AI_Block_Base_Model_4", "AI_Block_Base_Model_6", "AI_Block_Base_Model_10", "AI_Block_Base_Model_14"}));
        const Model six = base("player/AI_Block_Base_Model_6");
        CHECK(six.parts.at(0).name == "head" && six.parts.at(1).name == "torso");
        CHECK(close(boundsOf(six).size(), {1, 2, 0.5}));
        // One unit is one meter. Players are 2 meters tall, blocks are 1 x 1 x 1 and tiles are 1 x 1.
        for (const auto& name : modelNames(root / "base-models/player")) CHECK(close(boundsOf(base("player/" + name)).size().y, 2));
        CHECK(close(boundsOf(base("block/AI_Block_Base_Cube_1")).size(), {1, 1, 1}));
        CHECK(close(boundsOf(base("tile/AI_Tile_Base_Full_1")).size(), {1, 1, 1}));
    });

    test("a model is the same after saving and opening", [] {
        const fs::path folder = fs::temp_directory_path() / ("accursed-editor-test-" + std::to_string(std::hash<std::string>{}(root.string())));
        for (const std::string name : {"enemy/AI_Block_Base_Crawler_10", "item/AI_Item_Base_Gem_1", "player/AI_Block_Base_Model_14"}) {
            const Model before = base(name);
            const fs::path file = folder / "models" / toPath("caf\xC3\xA9.txt");
            saveModel(before, file);
            const Model after = loadModel(file, "caf\xC3\xA9");
            CHECK(writeModel(after) == writeModel(before) && after.base == before.base);
        }
        fs::remove_all(folder);
        CHECK_FAILS((void)parseModel("[part a]\nsize = 0, 1, 1\n", "a.txt"), "a.txt, line 1: A part's size");
        CHECK_FAILS((void)parseModel("# nothing\n", "a.txt"), "at least one [part");
    });

    test("turning sums agree with each other", [] {
        using namespace geometry;
        for (const Turn turn : {Turn{20, 30, 40}, Turn{-70, 10, 170}, Turn{0, 90, 25}, Turn{15, -90, 0}}) {
            const Rotation r = rotation(turn), again = rotation(turnOf(r));
            CHECK(close(r.x, again.x) && close(r.y, again.y) && close(r.z, again.z));
            const Vec3 v{1, 2, 3};
            CHECK(close(undo(r, apply(r, v)), v));
            // Swapping up before or after turning gives the same place.
            CHECK(close(apply(rotation(swapUp(turn)), swapUp(v)), swapUp(apply(r, v))));
        }
    });

    test("changes can be undone, and saving is noticed", [] {
        ModelEditor editor;
        editor.start(base("player/AI_Block_Base_Model_6"));
        CHECK(!editor.changed() && !editor.canUndo() && !editor.selectedPart());
        editor.copy();
        editor.remove();
        CHECK(!editor.changed());
        editor.select(2);
        editor.mirror();
        CHECK(editor.model().parts.size() == 7 && editor.selectedPart()->name == "right arm 2");
        CHECK(close(editor.selectedPart()->position.x, 0.375));
        editor.markSaved();
        editor.remove();
        CHECK(editor.changed() && editor.model().parts.size() == 6);
        editor.undo();
        CHECK(!editor.changed());
        editor.undo();
        CHECK(editor.changed() && editor.canRedo());
        editor.add();
        CHECK(!editor.canRedo() && editor.selectedPart()->position.y > 2);
        editor.undo();
        CHECK(editor.changed()); // the saved version is gone for good
        editor.start(base("block/AI_Block_Base_Cube_1"));
        editor.select(0);
        editor.remove();
        CHECK(editor.model().parts.size() == 1);
        for (int i = 0; i < 700; ++i) editor.add();
        int undone = 0;
        while (editor.canUndo()) editor.undo(), ++undone;
        CHECK(undone == 499 && editor.changed());
    });

    test("names that Windows cannot use are refused", [] {
        // Every saved model of a game, and the games around a program.
        const auto saved = savedModels(root / "games/block-worlds");
        // There can be more, because this is a game to try things in.
        const auto has = [&](const std::string& kind, const std::string& name) {
            return std::any_of(saved.begin(), saved.end(), [&](const SavedModel& one) { return modelKinds()[one.kind].folder == kind && one.name == name; });
        };
        CHECK(saved.size() >= 10 && has("player", "AI_explorer") && has("enemy", "AI_wendigo") && has("block", "AI_stone") && !has("player", "AI_stone"));
        CHECK(std::is_sorted(saved.begin(), saved.end(), [](const SavedModel& a, const SavedModel& b) { return a.kind < b.kind; }));
        for (const auto& one : saved) CHECK(!loadModel(one.file, one.name).parts.empty());
        CHECK(savedModels({}).empty() && savedModels(root / "no such game").empty());
        const auto games = gamesNear(root / "engine/editor/app");
        // The samples, and any games of your own next to them.
        for (const char* sample : {"block-worlds", "first-game", "village"}) {
            CHECK(std::count_if(games.begin(), games.end(), [&](const auto& game) { return game.filename() == sample; }) == 1);
        }
        CHECK(std::is_sorted(games.begin(), games.end()));

        for (const std::string bad : {"", "a/b", "..", "con", "LPT1", "what?", "end.", " a"}) CHECK(!nameProblem(bad).empty());
        for (const std::string good : {"hero", "My hero 2", "caf\xC3\xA9", "console", "com10"}) CHECK(nameProblem(good).empty());
    });

    test("a saved model can become another type", [] {
        const fs::path game = ownFolder("accursed-move-test");
        const auto write = [&](const std::string& file, const std::string& text) {
            fs::create_directories((game / file).parent_path());
            std::ofstream(game / file, std::ios::binary) << text;
        };
        const auto read = [&](const std::string& file) { return readTextFile(game / file, file); };
        // A cube with its middle on the floor, as Add makes it, saved as a player by mistake.
        Model sand = parseModel("[part Sand]\nposition = 0, 0, 0\nsize = 1, 1, 1\n", "Sand");
        sand.parts[0].skin = std::make_shared<Image>(clearSkin(sand.parts[0], 16));
        saveModel(sand, game / "models/player/Sand.txt");
        saveModel(base("player/AI_Block_Base_Model_6"), game / "models/player/Sandy.txt");
        write("game.txt", "title = a\r\n[block Sand]\r\n  model=player/Sand\r\n# model = player/Sand\r\n");
        write("scenes/one.txt", "environment = 3D\n[object a]\nmodel = Player/sand\n[object b]\nmodel = player/Sandy\n# player/Sand");
        const auto find = [&](const std::string& kind, const std::string& name) {
            for (const auto& one : savedModels(game)) if (modelKinds()[one.kind].folder == kind && one.name == name) return one;
            throw std::runtime_error("no " + kind + " " + name);
        };
        const auto kindOf = [](const std::string& folder) {
            return static_cast<std::size_t>(std::find_if(modelKinds().begin(), modelKinds().end(), [&](const ModelKind& kind) { return kind.folder == folder; }) - modelKinds().begin());
        };
        const auto moved = moveModel(game, find("player", "Sand"), kindOf("block"));
        CHECK(moved.followed == 2 && moved.shifted && moved.file == game / "models/block/Sand.txt");
        CHECK(!fs::exists(game / "models/player/Sand.txt") && !fs::exists(game / "models/player/Sand.png"));
        CHECK(boundsOf(loadModel(moved.file, "Sand")).low.y == 0); // it stands in its block now
        CHECK(read("game.txt") == "title = a\r\n[block Sand]\r\n  model= block/Sand\r\n# model = player/Sand\r\n");
        CHECK(read("scenes/one.txt") == "environment = 3D\n[object a]\nmodel = block/Sand\n[object b]\nmodel = player/Sandy\n# player/Sand");
        CHECK(loadGame(game).scenes.size() == 1);

        // Its skin goes along, and nothing is replaced unless that is asked for.
        Model painted = base("player/AI_Block_Base_Model_6");
        painted.parts[0].skin = std::make_shared<Image>(clearSkin(painted.parts[0], 16));
        saveModel(painted, game / "models/player/Sandy.txt");
        CHECK(fs::exists(game / "models/player/Sandy.png"));
        const auto enemy = moveModel(game, find("player", "Sandy"), kindOf("enemy"));
        CHECK(!enemy.shifted && enemy.followed == 1 && fs::exists(game / "models/enemy/Sandy.png") && !fs::exists(game / "models/player/Sandy.png"));
        CHECK(writeModel(loadModel(enemy.file, "Sandy")) == writeModel(painted));
        saveModel(painted, game / "models/player/Sandy.txt");
        CHECK_FAILS((void)moveModel(game, find("player", "Sandy"), kindOf("enemy")), "already");
        CHECK(fs::exists(game / "models/player/Sandy.txt") && fs::exists(game / "models/player/Sandy.png"));
        (void)moveModel(game, find("player", "Sandy"), kindOf("enemy"), true);
        CHECK(!fs::exists(game / "models/player/Sandy.txt"));
        // Too large for a block, so it is left as it is.
        Model large = base("player/AI_Block_Base_Model_6");
        CHECK(!fitInBlock(large) && writeModel(large) == writeModel(base("player/AI_Block_Base_Model_6")));
        fs::remove_all(game);
    });

    test("dragging a part moves it and leaves the rest", [] {
        Editing e("player/AI_Block_Base_Model_6");
        e.view->turnTo(0, 0);
        const Vec3 grab{0, 1.75, -0.25};
        e.drag(e.view->onScreen(grab), e.view->onScreen({0.5, 2.0, -0.25}));
        CHECK(e.editor.selectedPart() && e.editor.selectedPart()->name == "head");
        CHECK(close(e.part("head").position, {0.5, 2.0, 0}));
        CHECK(close(e.part("torso").position, {0, 1.125, 0}));
        e.editor.undo();
        CHECK(close(e.part("head").position, {0, 1.75, 0}) && !e.editor.changed());

        // From above, a drag moves it sideways and back.
        e.view->turnTo(0, 89);
        e.drag(e.view->onScreen({0, 2, 0}), e.view->onScreen({0, 2, 0.5}));
        CHECK(close(e.part("head").position, {0, 1.75, 0.5}));
        // Letting go counts, even if the mouse was never seen moving there.
        e.view->turnTo(0, 0);
        e.button(MouseButton::left, true, e.view->onScreen({0, 1.75, 0.25}));
        e.button(MouseButton::left, false, e.view->onScreen({0.25, 1.75, 0.25}));
        CHECK(close(e.part("head").position, {0.25, 1.75, 0.5}));
        e.editor.undo();
        e.view->turnTo(0, 89);
        // A click changes nothing.
        e.editor.markSaved();
        e.drag(e.view->onScreen({0, 2, 0.5}), e.view->onScreen({0, 2, 0.5}));
        CHECK(!e.editor.changed());
    });

    test("dragging a side stretches only that side", [] {
        Editing e("block/AI_Block_Base_Cube_1");
        e.view->setTool(Tool::resize);
        e.view->turnTo(30, 20);
        e.drag(e.view->onScreen({0, 1, 0}), e.view->onScreen({0, 1.5, 0}));
        CHECK(close(e.part("cube").size, {1, 1.5, 1}) && close(e.part("cube").position, {0, 0.75, 0}));
        // Straight on, the nearest edge is pulled instead.
        e.view->turnTo(0, 0);
        e.drag(e.view->onScreen({-0.45, 0.8, -0.5}), e.view->onScreen({-0.7, 0.8, -0.5}));
        CHECK(close(e.part("cube").size, {1.25, 1.5, 1}) && close(e.part("cube").position, {-0.125, 0.75, 0}));
        // It can be pushed in, but never through itself.
        e.drag(e.view->onScreen({-0.7, 0.8, -0.5}), e.view->onScreen({3, 0.8, -0.5}));
        CHECK(close(e.part("cube").size.x, 1.0 / 16) && close(e.part("cube").position.x, 0.5 - 1.0 / 32));
    });

    test("G, R and S move, rotate and scale, with axis locks and typed numbers", [] {
        Editing e("player/AI_Block_Base_Model_6");
        e.editor.select(0); // the head: position 0, 1.75, 0 and size 0.5
        e.view->refresh();
        e.keys("g x 1 period 5 enter");
        CHECK(close(e.part("head").position, {1.5, 1.75, 0}));
        e.keys("g y 2 minus enter");
        CHECK(close(e.part("head").position, {1.5, -0.25, 0}));
        e.editor.undo();
        e.editor.undo();
        CHECK(close(e.part("head").position, {0, 1.75, 0}) && !e.editor.canUndo());
        e.keys("r z 4 5 enter");
        CHECK(close(e.part("head").turn.z, 45) && close(e.part("head").turn.x, 0));
        e.editor.undo();
        e.keys("s 2 enter");
        CHECK(close(e.part("head").size, {1, 1, 1}));
        e.keys("s Z 2 enter"); // everything but z
        CHECK(close(e.part("head").size, {2, 2, 1}));
        e.editor.undo();
        e.editor.undo();
        // Escape puts it back, and leaves nothing to undo.
        e.keys("g x 3 escape");
        CHECK(!e.view->busy() && !e.editor.canUndo() && close(e.part("head").position.x, 0));

        // With the mouse, along one direction only.
        e.view->turnTo(0, 0);
        e.move(e.view->onScreen({0, 1.75, 0}));
        e.keys("g x");
        e.move(e.view->onScreen({0.5, 2.5, 0}));
        CHECK(e.view->status().starts_with("Move  x 0.5"));
        e.click(e.view->onScreen({0.5, 2.5, 0}));
        CHECK(!e.view->busy() && close(e.part("head").position, {0.5, 1.75, 0}));
    });

    test("several parts are selected and changed together", [] {
        Editing e("player/AI_Block_Base_Model_6");
        e.view->turnTo(0, 0);
        e.click(e.view->onScreen({0, 1.75, -0.25}));
        e.click(e.view->onScreen({0, 1.1, -0.125}), true);
        CHECK((e.editor.selection() == ModelEditor::Selection{0, 1}));
        e.keys("g x 1 enter");
        CHECK(close(e.part("head").position.x, 1) && close(e.part("torso").position.x, 1));
        e.keys("r z 9 0 enter"); // around the middle of both
        CHECK(close(e.part("head").position, {1 - 0.3125, 1.4375, 0}) && close(e.part("torso").position, {1 + 0.3125, 1.4375, 0}));
        e.editor.undo();
        e.editor.undo();
        // A click chooses just one of them.
        e.click(e.view->onScreen({0, 1.75, -0.25}));
        CHECK((e.editor.selection() == ModelEditor::Selection{0}));
        e.keys("alt+a a");
        CHECK(e.editor.selection().size() == 6);
        e.keys("D x 2 enter");
        CHECK(e.editor.model().parts.size() == 12 && e.editor.selection().size() == 6 && close(e.editor.model().parts[6].position.x, 2));
        e.keys("x");
        CHECK(e.editor.model().parts.size() == 6);
        e.keys("D escape");
        CHECK(e.editor.model().parts.size() == 6);
        // A box around the two arms and everything between them.
        e.keys("alt+a b");
        const Vec3 from = e.view->onScreen({-0.6, 1.55, 0}), to = e.view->onScreen({0.6, 0.8, 0});
        e.move(from);
        e.drag(from, to);
        CHECK(!e.view->busy() && e.editor.selection().size() == 3 && !e.editor.isSelected(0));
    });

    test("the colored handles move and turn along one direction", [] {
        Editing e("block/AI_Block_Base_Cube_1");
        e.view->turnTo(30, 20);
        e.editor.select(0);
        e.view->refresh();
        const auto handle = [&](Vec3 way) {
            const Vec3 middle = e.view->onScreen({0, 0.5, 0}), ahead = e.view->onScreen(geometry::plus({0, 0.5, 0}, geometry::times(way, 0.01)));
            const Vec3 by = geometry::minus(ahead, middle);
            return geometry::unit(Vec3{by.x, by.y, 0});
        };
        const Vec3 start = geometry::plus(e.view->onScreen({0, 0.5, 0}), geometry::times(handle({0, 1, 0}), 60));
        e.drag(start, geometry::plus(start, {15, -40, 0}));
        const Vec3 now = e.part("cube").position;
        CHECK(now.y > 0.7 && now.x == 0 && now.z == 0);
        e.editor.undo();
        e.view->refresh();
        e.view->setTool(Tool::rotate);
        e.view->turnTo(0, 0);
        const Vec3 middle = e.view->onScreen({0, 0.5, 0});
        e.drag(geometry::plus(middle, {57, -57, 0}), geometry::plus(middle, {-57, -57, 0}));
        CHECK(close(std::abs(e.part("cube").turn.z), 90));
        // The top right went to the left, as the mouse did.
        CHECK(geometry::apply(geometry::rotation(e.part("cube").turn), {1, 0, 0}).y > 0.99);
    });

    test("a shape is edited by its faces, edges and points", [] {
        Editing e("block/AI_Block_Base_Cube_1");
        e.view->turnTo(30, 30);
        e.keys("tab 3");
        CHECK(e.view->editingShape());
        const auto now = [&] { return meshOf(e.part("cube")); };
        e.click(e.view->onScreen({0, 1, 0}));
        CHECK(e.view->elementsSelected() == 1);
        e.keys("i period 2 5 enter");
        CHECK(now().faces.size() == 10 && closed(now()));
        e.keys("e 1 enter"); // out of the new small face
        CHECK(now().faces.size() == 14 && closed(now()) && close(volume(now()), 1.25));
        CHECK(close(boundsOf(e.editor.model()).high.y, 2) && e.view->elementsSelected() == 1);
        e.keys("s period 5 enter"); // makes it pointed
        CHECK(closed(now()) && volume(now()) < 1.2);
        e.keys("e escape");
        CHECK(now().faces.size() == 14);
        for (int i = 0; i < 3; ++i) e.editor.undo();
        e.view->refresh();
        CHECK(close(e.part("cube").size, {1, 1, 1}) && !e.part("cube").mesh);

        e.keys("1");
        e.click(e.view->onScreen({-0.5, 1, -0.5}));
        CHECK(e.view->elementsSelected() == 1);
        e.keys("g y 1 enter");
        CHECK(close(boundsOf(e.editor.model()).high.y, 2) && closed(now()));
        e.editor.undo();
        e.view->refresh();

        e.keys("alt+a 2");
        e.click(e.view->onScreen({0, 1, -0.5}));
        CHECK(e.view->elementsSelected() == 1);
        e.keys("g y 1 enter"); // a roof
        CHECK(close(volume(now()), 1.5) && closed(now()));
        e.editor.undo();
        e.view->refresh();

        e.keys("ctrl+r");
        e.move(e.view->onScreen({0, 1, -0.5}));
        e.kernel.messages().publish(MouseWheelTurned{1});
        e.click(e.view->onScreen({0, 1, -0.5}));
        CHECK(!e.view->busy() && now().faces.size() == 14 && closed(now()) && e.view->elementsSelected() == 8);
        e.keys("a");
        e.view->subdivideSelected();
        CHECK(now().faces.size() == 56 && closed(now()));
        e.keys("3");
        CHECK(e.view->elementsSelected() == 56);
        e.click(e.view->onScreen({0.1, 1, 0.1}));
        CHECK(e.view->elementsSelected() == 1);
        e.keys("tab");
        CHECK(!e.view->editingShape() && e.editor.selected());
        // Changing which part is active leaves the shape alone.
        e.keys("tab");
        e.editor.add(shapeKinds().at(1));
        e.view->refresh();
        CHECK(!e.view->editingShape() && e.editor.selectedPart()->mesh);
    });

    test("bevel, knife, merging, separating and joining with the mouse and keys", [] {
        Editing e("block/AI_Block_Base_Cube_1");
        e.view->turnTo(30, 30);
        const auto now = [&] { return meshOf(e.part("cube")); };
        const auto back = [&] { while (e.editor.canUndo()) e.editor.undo(); e.view->refresh(); };
        e.keys("tab 2");
        e.click(e.view->onScreen({0, 1, -0.5}));
        e.keys("ctrl+b period 2 enter");
        CHECK(closed(now()) && close(volume(now()), 0.98) && e.view->elementsSelected() == 4);
        back();
        e.click(e.view->onScreen({0, 1, -0.5}));
        e.keys("ctrl+b period 2");
        for (int i = 0; i < 3; ++i) e.kernel.messages().publish(MouseWheelTurned{1});
        e.keys("enter");
        CHECK(closed(now()) && now().faces.size() == 10 && volume(now()) > 0.985);
        back();
        e.click(e.view->onScreen({0, 1, -0.5}));
        e.keys("ctrl+b period 2 escape");
        CHECK(!e.editor.canUndo() && !e.part("cube").mesh);

        // From the middle of one edge of the top to the middle of the opposite one. It snaps.
        e.keys("alt+a k");
        e.click(geometry::plus(e.view->onScreen({0, 1, -0.5}), {3, 2, 0}));
        CHECK(e.view->busy());
        e.click(geometry::plus(e.view->onScreen({0, 1, 0.5}), {-3, 2, 0}));
        CHECK(!e.view->busy() && closed(now()) && now().faces.size() == 7 && close(volume(now()), 1) && e.view->elementsSelected() == 1);
        const auto cut = now();
        CHECK(std::count_if(cut.points.begin(), cut.points.end(), [](const Vec3& p) { return close(p.x, 0) && close(p.y, 1); }) == 2);
        back();
        // All the way through, seen from the front.
        e.view->turnTo(0, 0);
        e.keys("k");
        e.click(e.view->onScreen({0, 1.2, -0.5}));
        e.keys("c");
        e.click(e.view->onScreen({0, -0.2, -0.5}));
        CHECK(closed(now()) && now().faces.size() >= 9 && close(volume(now()), 1));
        back();
        e.keys("k escape");
        CHECK(!e.view->busy() && !e.editor.canUndo());

        e.view->turnTo(30, 30);
        e.keys("3");
        e.click(e.view->onScreen({0, 1, 0}));
        e.keys("m"); // a pyramid
        CHECK(closed(now()) && now().points.size() == 5 && close(volume(now()), 1.0 / 3));
        back();
        e.keys("a m");
        CHECK(!e.editor.canUndo()); // nothing would be left of it

        e.keys("alt+a");
        e.click(e.view->onScreen({0, 1, 0}));
        e.keys("p");
        CHECK(e.editor.model().parts.size() == 2 && !e.view->editingShape() && meshOf(e.part("cube 2")).faces.size() == 1 && now().faces.size() == 5);
        e.keys("a ctrl+j");
        CHECK(e.editor.model().parts.size() == 1);
        e.keys("tab");
        e.view->mergeSelected(true);
        CHECK(closed(meshOf(e.editor.model().parts.at(0))) && close(volume(meshOf(e.editor.model().parts.at(0))), 1));
    });

    test("the two halves of a shape stay alike while it is edited", [] {
        Editing e("block/AI_Block_Base_Cube_1");
        e.view->turnTo(30, 30);
        const auto now = [&] { return meshOf(e.part("cube")); };
        const auto alike = [&] {
            const Mesh mesh = now();
            return std::all_of(mesh.points.begin(), mesh.points.end(), [&](const Vec3& p) {
                return std::any_of(mesh.points.begin(), mesh.points.end(), [&](const Vec3& q) { return close(q, {-p.x, p.y, p.z}); });
            });
        };
        e.keys("tab 1");
        e.view->keepSymmetric(true);
        CHECK(closed(now()) && now().faces.size() == 10 && close(volume(now()), 1));
        e.click(e.view->onScreen({-0.5, 1, -0.5}));
        CHECK(e.view->elementsSelected() == 1);
        e.keys("g y 1 enter");
        CHECK(closed(now()) && alike() && close(boundsOf(e.editor.model()).high.y, 2) && e.view->elementsSelected() == 1);
        e.editor.undo();
        e.view->refresh();
        e.keys("alt+a 3");
        e.click(e.view->onScreen({-0.25, 1, 0}));
        CHECK(e.view->elementsSelected() == 1);
        e.keys("i period 1 enter");
        CHECK(closed(now()) && alike() && now().faces.size() == 18);
        e.keys("e 1 enter"); // two horns
        CHECK(closed(now()) && alike() && now().faces.size() == 26 && close(boundsOf(e.editor.model()).high.y, 2));
        e.keys("ctrl+b period 0 5 enter");
        CHECK(closed(now()) && alike());
        CHECK(e.part("cube").symmetric);
        e.view->keepSymmetric(false);
        e.keys("alt+a 1");
        e.click(e.view->onScreen({-0.5, 1, -0.5}));
        e.keys("g y period 5 enter");
        CHECK(closed(now()) && !alike());
    });

    test("sculpting with the mouse", [] {
        Editing e("block/AI_Block_Base_Cube_1");
        e.view->turnTo(0, 0);
        const auto now = [&] { return meshOf(e.part("cube")); };
        e.editor.select(0);
        for (int i = 0; i < 4; ++i) e.view->addDetail();
        CHECK(now().faces.size() == 1536 && close(volume(now()), 1));
        e.view->sculpt(true);
        e.view->sculptSize = 30;
        CHECK(e.view->sculpting() && !e.view->editingShape());
        const Vec3 a = e.view->onScreen({-0.2, 0.5, -0.5}), b = e.view->onScreen({0.2, 0.5, -0.5});
        e.drag(a, b);
        const double pulled = volume(now());
        CHECK(closed(now()) && pulled > 1.002 && boundsOf(e.editor.model()).low.z < -0.51);
        e.editor.undo(); // all of the stroke at once
        CHECK(close(volume(now()), 1));
        e.view->sculptTool = SculptTool::grab;
        e.drag(e.view->onScreen({0, 0.97, -0.5}), e.view->onScreen({0, 1.4, -0.5}));
        CHECK(boundsOf(e.editor.model()).high.y > 1.3 && closed(now()));
        e.editor.undo();
        e.view->keepSymmetric(true);
        e.view->sculptTool = SculptTool::pull;
        e.drag(a, a);
        const Mesh mesh = now();
        CHECK(volume(mesh) > 1.0005 && std::all_of(mesh.points.begin(), mesh.points.end(), [&](const Vec3& p) {
            return std::any_of(mesh.points.begin(), mesh.points.end(), [&](const Vec3& q) { return close(q, {-p.x, p.y, p.z}); });
        }));
        CHECK(!e.view->key("g", false, false, false) && !e.view->busy());
        e.keys("tab");
        CHECK(!e.view->sculpting() && e.view->editingShape());
    });

    test("Blender's view keys look straight at a model without perspective", [] {
        Editing e("player/AI_Block_Base_Model_6");
        e.keys("num1");
        CHECK(e.view->orbit().flat && close(e.view->orbit().across, 0));
        // Things at different distances line up, and can still be clicked and moved.
        CHECK(close(e.view->onScreen({0.2, 1.7, -0.25}).x, e.view->onScreen({0.2, 1.7, 5}).x));
        e.drag(e.view->onScreen({0, 1.75, 0}), e.view->onScreen({0.5, 1.75, 0}));
        CHECK(close(e.part("head").position, {0.5, 1.75, 0}));
        CHECK(e.drawn() > 1000);
        e.keys("num7");
        CHECK(close(e.view->orbit().down, 89) && e.view->orbit().flat);
        e.drag({5, 5, 0}, {55, 5, 0}, MouseButton::right);
        CHECK(!e.view->orbit().flat);
        e.keys("num5");
        e.drag({5, 5, 0}, {55, 5, 0}, MouseButton::right);
        CHECK(e.view->orbit().flat);
        CHECK(!e.view->key("q", false, false, false));
    });

    test("smooth shapes look round in every kind of world, and keep their outline", [] {
        const auto cylinder = shapeKinds().at(1).mesh;
        const auto round = smoothMesh(cylinder, {1, 2, 1});
        CHECK(round == smoothMesh(cylinder, {1, 2, 1}) && round != smoothMesh(cylinder, {2, 2, 1}) && !smoothMesh(nullptr, {1, 1, 1}));
        for (std::size_t f = 0; f < round->faces.size(); ++f) {
            const Vec3 flat = faceNormal(*round, round->faces[f]);
            for (std::size_t i = 0; i < round->faces[f].size(); ++i) {
                const Vec3& p = round->points[round->faces[f][i]];
                const Vec3 normal = geometry::unit(round->cornerNormals.at(f).at(i));
                // Around the side it looks straight away from the middle, and the ends stay flat.
                CHECK(close(normal, std::abs(flat.y) > 0.9 ? flat : geometry::unit({p.x, 0, p.z})));
            }
        }
        Model saved{"", {{.name = "a", .mesh = cylinder, .smooth = true}}};
        CHECK(parseModel(writeModel(saved), "a").parts.at(0).smooth && writeModel(saved).find("smooth = yes") != std::string::npos);

        for (const EnvironmentChoice& world : {EnvironmentChoice{.environment = "2D"}, {.environment = "2.5D"}, {.environment = "2.5D", .style = "angled-view"}, {.environment = "3D"}}) {
            Kernel kernel;
            kernel.add(makePlatform({.width = 320, .height = 240, .visible = false}));
            kernel.add(std::make_unique<WorldModule>(world));
            kernel.add(makeRendering());
            kernel.start();
            Scene& scene = kernel.get<World>().createScene("a");
            Rendering& rendering = kernel.get<Rendering>();
            rendering.show("a");
            const auto id = scene.add({});
            const auto seen = [&](bool smooth) {
                ModelPart ball{.name = "ball", .size = {1.5, 1, 1}, .turn = {10, 20, 30}, .color = {0.9f, 0.6f, 0.3f}, .mesh = shapeKinds().at(3).mesh, .smooth = smooth};
                rendering.setLook("a", id, {.parts = looksOf(ball)});
                const Image image = rendering.capture();
                std::pair<int, std::set<std::array<int, 3>>> result{0, {}};
                for (std::size_t i = 0; i < image.pixels.size(); i += 4) {
                    const std::array<int, 3> color{image.pixels[i], image.pixels[i + 1], image.pixels[i + 2]};
                    if (color == std::array<int, 3>{image.pixels[0], image.pixels[1], image.pixels[2]}) continue;
                    ++result.first;
                    result.second.insert(color);
                }
                return result;
            };
            const auto flat = seen(false), smooth = seen(true);
            CHECK(flat.first > 250 && std::abs(flat.first - smooth.first) <= flat.first / 200);
            CHECK(world.environment == "2D" || smooth.second.size() > flat.second.size() * 2);
        }
    });

    test("other shapes and marks are drawn", [] {
        Editing e("block/AI_Block_Base_Cube_1");
        e.view->turnTo(0, 0);
        const int box = e.drawn();
        ModelPart part = e.part("cube");
        part.mesh = shapeKinds().at(3).mesh;
        e.editor.select(0);
        e.editor.change(part);
        e.editor.select(std::nullopt);
        e.view->refresh();
        const int ball = e.drawn();
        CHECK(ball > box / 2 && ball < box * 9 / 10);
        // Handles are seen through the model.
        const auto red = [&] {
            const Vec3 at = e.view->onScreen({0, 0.75, 0});
            const Image image = e.kernel.get<Rendering>().capture();
            const auto i = static_cast<std::size_t>(static_cast<int>(at.y) * image.width + static_cast<int>(at.x)) * 4;
            return std::array<int, 3>{image.pixels.at(i), image.pixels.at(i + 1), image.pixels.at(i + 2)};
        };
        const auto before = red();
        e.editor.select(0);
        e.view->refresh();
        CHECK(red() != before);
    });

    test("painting colors the part that was clicked", [] {
        Editing e("player/AI_Block_Base_Model_6");
        e.view->setTool(Tool::paint);
        e.view->paint = {0, 1, 0};
        e.view->turnTo(0, 0);
        const Vec3 at = e.view->onScreen({0, 1.1, -0.125});
        e.drag(at, at);
        CHECK(e.part("torso").color.green == 1 && e.part("head").color.green < 1);
    });

    test("the view turns and zooms without changing the model", [] {
        Editing e("player/AI_Block_Base_Model_6");
        const double before = e.view->orbit().across, distance = e.view->orbit().distance;
        e.drag({5, 5, 0}, {55, 5, 0});
        e.drag({200, 150, 0}, {200, 170, 0}, MouseButton::right);
        CHECK(close(e.view->orbit().across, before + 20) && e.view->orbit().down > 25);
        e.kernel.messages().publish(MouseWheelTurned{2});
        CHECK(e.view->orbit().distance < distance && !e.editor.changed());
    });

    test("a model is seen alone, next to a block, or in the terrain", [] {
        Editing e("player/AI_Block_Base_Model_6");
        const int alone = e.drawn();
        CHECK(alone > 2000);
        e.view->showBeside(base("block/AI_Block_Base_Cube_1"));
        // The block is there, and both fit in the picture.
        const Vec3 middle = e.view->onScreen({1.5, 0.5, 0}), head = e.view->onScreen({0, 1.75, 0});
        const Image image = e.kernel.get<Rendering>().capture();
        for (const Vec3 at : {middle, head}) {
            CHECK(at.x > 0 && at.y > 0 && at.x < image.width && at.y < image.height);
            CHECK(image.pixels.at(static_cast<std::size_t>(static_cast<int>(at.y) * image.width + static_cast<int>(at.x)) * 4) != image.pixels[0]);
        }
        const GameData game = loadGame(root / "games/first-game");
        for (const auto& [name, scene] : game.scenes) {
            e.view->showIn(scene);
            CHECK(e.drawn() > alone + 1000);
        }
        for (const auto& [name, scene] : loadGame(root / "games/block-worlds").scenes) {
            e.view->showIn(scene);
            CHECK(e.drawn() > 20000);
        }
        e.view->showAlone();
        CHECK(e.drawn() == alone);
    });

    test("scenes can use models, standing on the ground in every kind of world", [] {
        const std::string text = "[part a]\nposition = 0, 0.5, 0\nsize = 1, 1, 0.5\n[part b]\nposition = 0, 1.5, 0\nturn = 0, 20, 10\nsize = 0.5, 0.5, 0.25\n";
        ObjectData object;
        object.model = std::make_shared<const Model>(parseModel(text, "a"));
        object.look = Look{.size = boundsOf(*object.model).size()};
        object.body = Body{.size = object.look->size};
        for (const bool zIsHeight : {false, true}) {
            const ObjectData ready = fitted(object, zIsHeight);
            CHECK(ready.look->parts.size() == 2);
            for (const auto& part : ready.look->parts) {
                const Vec3 p = zIsHeight ? geometry::swapUp(part.position) : part.position;
                const double floor = -(zIsHeight ? ready.body->size.z : ready.body->size.y) / 2;
                if (part.size.x == 1) CHECK(close(p.y - 0.5, floor));
            }
            CHECK((ready.body->size.z > ready.body->size.y) == zIsHeight);
            CHECK(close(ready.spacing, ready.body->size));
        }
    });

    return failures == 0 ? 0 : 1;
}
