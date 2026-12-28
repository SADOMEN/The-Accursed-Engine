// Made by AI
// Making scenes in the editor: changing their text, and the picture where things are moved.

#include <chrono>
#include <cstdio>

#include "accursed/blocks/blocks.hpp"
#include "accursed/editor/game_maker.hpp"
#include "accursed/editor/scene_view.hpp"
#include "accursed/interface/interface.hpp"
#include "accursed/mainmenu/main_menu.hpp"
#include "accursed/physics/physics.hpp"
#include "playing.hpp"

using namespace accursed;
namespace fs = std::filesystem;

namespace {

const std::string open = "# My scene\nenvironment = 3D\n\n# The floor\n[object floor]\nposition = 0, -0.5, 0\nsize = 20, 1, 20\nbody = still\n\n[object box]\nposition = 2, 0.5, 0\ncolor = red\nwhen touched = disappear\n";

struct Making {
    TestFolder folder;
    std::unique_ptr<SceneView> view;
    explicit Making(const std::string& scene, const std::string& game = "") {
        folder.write("game.txt", "title = Test\nstart = one\n" + game).write("scenes/one.txt", scene);
        view = std::make_unique<SceneView>(folder.folder, "one", nullptr, nullptr, false);
        run();
    }
    void run(int times = 3) {
        for (int i = 0; i < times; ++i) view->update(1.0 / 60);
    }
    int line(const std::string& name) const { return view->text().find("object", name); }
    std::string get(const std::string& name, const std::string& key) const { return view->text().get(line(name), key).value_or("nothing"); }
    void mouse(MouseButton button, bool down, const Vec3& at) {
        view->kernel().messages().publish(MouseButtonChanged{button, down, static_cast<int>(at.x), static_cast<int>(at.y)});
    }
    void move(const Vec3& at) { view->kernel().messages().publish(MouseMoved{static_cast<int>(at.x), static_cast<int>(at.y)}); }
    void click(const Vec3& at) {
        mouse(MouseButton::left, true, at);
        mouse(MouseButton::left, false, at);
        run();
    }
    void drag(const Vec3& from, const Vec3& to) {
        mouse(MouseButton::left, true, from);
        move({(from.x + to.x) / 2, (from.y + to.y) / 2, 0});
        move(to);
        mouse(MouseButton::left, false, to);
        run();
    }
    Vec3 at(const std::string& name) {
        const auto* object = view->project().find(name);
        return object ? view->kernel().get<World>().findScene("one")->placement(object->id).position : Vec3{-999, 0, 0};
    }
};

bool close(double a, double b, double by = 1e-6) { return std::abs(a - b) <= by; }

} // namespace

int main(int count, char** arguments) {
    test("changing one setting leaves the rest of the text alone", [] {
        SceneText text(open);
        CHECK(text.text() == open);
        const int box = text.find("object", "box");
        CHECK(box == 10 && text.kind(box) == "object" && text.name(box) == "box" && !text.has(9));
        CHECK(text.get(box, "color") == "red" && !text.get(box, "size"));
        text.set(box, "color", "blue");
        text.set(box, "size", "1, 2, 3");
        text.set(text.find("object", "floor"), "body", "");
        CHECK(text.text() == "# My scene\nenvironment = 3D\n\n# The floor\n[object floor]\nposition = 0, -0.5, 0\nsize = 20, 1, 20\n\n[object box]\nposition = 2, 0.5, 0\ncolor = blue\nwhen touched = disappear\nsize = 1, 2, 3\n");
        text.set(0, "background", "black");
        CHECK(text.text().starts_with("# My scene\nenvironment = 3D\nbackground = black\n\n# The floor\n"));
    });

    test("sections can be added, copied, renamed and removed", [] {
        SceneText text("environment = 2D\r\n\r\n[object a]\r\nsize = 1, 1\r\n# note\r\n");
        const int copy = text.copy(3, text.freeName("object", "a"));
        CHECK(text.name(copy) == "a 2" && text.get(copy, "size") == "1, 1" && text.freeName("object", "a 2") == "a 3");
        const int light = text.add("light", "lamp", {{"color", "red"}});
        CHECK(text.name(light) == "lamp" && text.sections().size() == 3);
        text.rename(copy, "b");
        CHECK(text.find("object", "b") == copy);
        text.remove(3);
        CHECK(text.text() == "environment = 2D\r\n\r\n[object b]\r\nsize = 1, 1\r\n# note\r\n\r\n[light lamp]\r\ncolor = red\r\n");
        CHECK(numberText(1.25) == "1.25" && numberText(-0.0001) == "0" && numberText(100) == "100" && vectorText({1, 2.5, 3}, false) == "1, 2.5");
    });

    test("a scene stands still, and things are found under the mouse", [] {
        Making making(open + "[object ball]\nposition = -3, 6, 0\nbody = moving\n[light lamp]\nposition = 0, 3, 0\ncolor = red\n[object hidden]\nposition = -5, 1, 0\nstarts = no\nvisible = no\n");
        making.run(60);
        CHECK(close(making.at("ball").y, 6) && making.view->project().paused());
        const auto under = [&](const Vec3& at) {
            const Vec3 on = making.view->onScreen(at);
            return making.view->under(static_cast<int>(on.x), static_cast<int>(on.y));
        };
        CHECK(under({2, 0.5, 0}) == making.line("box"));
        CHECK(under({-3, 6, 0}) == making.line("ball"));
        CHECK(under({0, 3, 0}) == making.view->text().find("light", "lamp"));
        CHECK(under({-5, 1, 0}) == making.line("hidden"));
        CHECK(under({6, 0, 2}) == making.line("floor"));
        CHECK(!under({0, 60, 0}));
        int told = 0;
        making.view->onChange = [&] { ++told; };
        making.click(making.view->onScreen({2, 0.5, 0}));
        CHECK(making.view->selected() == making.line("box") && told > 0 && !making.view->changed());
        making.click(making.view->onScreen({0, 12, 0}));
        CHECK(!making.view->selected());
    });

    test("dragging moves things along the ground, in steps", [] {
        Making making(open);
        SceneView& view = *making.view;
        making.drag(view.onScreen({2, 0.5, 0}), view.onScreen({5.1, 0.5, 2.1}));
        CHECK(making.get("box", "position") == "5, 0.5, 2" && making.at("box") == (Vec3{5, 0.5, 2}));
        CHECK(view.changed() && view.canUndo());
        // Up, by its handle.
        const Vec3 on = view.onScreen({5, 2, 2});
        making.drag(on, view.onScreen({5, 4, 2}));
        CHECK(making.at("box").y > 1 && making.at("box").x == 5 && making.at("box").z == 2);
        view.undo();
        making.run();
        CHECK(making.get("box", "position") == "5, 0.5, 2" && making.at("box") == (Vec3{5, 0.5, 2}));
        view.undo();
        making.run();
        CHECK(view.text().text() == open && !view.changed() && !view.canUndo());
        view.redo();
        making.run();
        CHECK(making.get("box", "position") == "5, 0.5, 2");
        view.save();
        CHECK(!view.changed() && readTextFile(view.file(), "one").find("position = 5, 0.5, 2") != std::string::npos);
    });

    test("the keys of Blender move, turn, resize, copy and delete", [] {
        Making making(open);
        SceneView& view = *making.view;
        view.select(making.line("box"));
        const Vec3 start = view.onScreen({2, 0.5, 0});
        making.move({start.x + 50, start.y, 0});
        CHECK(view.key("g", false, false) && view.busy());
        CHECK(view.key("z", false, false));
        making.move({start.x + 50, start.y + 80, 0});
        making.click({start.x + 50, start.y + 80, 0});
        CHECK(making.at("box").x == 2 && making.at("box").z < 0 && !view.busy());
        CHECK(view.key("r", false, false));
        making.move({start.x, start.y + 200, 0});
        view.key("enter", false, false);
        making.run();
        CHECK(making.get("box", "turn") != "nothing");
        const double turned = std::strtod(making.get("box", "turn").substr(3).c_str(), nullptr);
        CHECK(turned != 0 && close(std::remainder(turned, 15), 0));
        CHECK(view.key("s", false, false));
        making.move({start.x + 200, start.y + 200, 0});
        view.key("enter", false, false);
        making.run();
        CHECK(making.get("box", "size") == "2, 2, 2");
        // Escape puts everything back.
        view.key("s", false, false);
        making.move({start.x + 400, start.y + 200, 0});
        view.key("escape", false, false);
        making.run();
        CHECK(making.get("box", "size") == "2, 2, 2" && view.size() == (Vec3{2, 2, 2}));

        view.key("d", true, false);
        making.run();
        CHECK(view.busy() && making.line("box 2") > 0 && view.selected() == making.line("box 2"));
        view.key("escape", false, false);
        making.run();
        CHECK(making.line("box 2") < 0 && view.selected() == making.line("box"));
        view.key("x", false, false);
        making.run();
        CHECK(making.line("box") < 0 && !view.selected() && view.project().objects().size() == 1);
        view.undo();
        making.run();
        CHECK(making.line("box") > 0);
    });

    const std::string row = "environment = 3D\n[object floor]\nposition = 0, -0.5, 0\nsize = 40, 1, 40\nbody = still\nlocked = yes\n\n# first\n[object a]\nposition = 0, 0.5, 0\nbody = still\n\n[object b]\nposition = 3, 0.5, 0\nbody = still\n\n[light c]\nposition = 6, 2, 0\ncolor = red\n";
    test("several things are changed together, as one step", [&] {
        Making making(row);
        SceneView& view = *making.view;
        const auto lines = [&](std::vector<std::string> names) {
            std::vector<int> all;
            for (const auto& name : names) all.push_back(name == "c" ? view.text().find("light", name) : making.line(name));
            return all;
        };
        making.click(view.onScreen({0, 0.5, 0}));
        view.kernel().messages().publish(MouseButtonChanged{MouseButton::left, true, static_cast<int>(view.onScreen({3, 0.5, 0}).x), static_cast<int>(view.onScreen({3, 0.5, 0}).y), true});
        making.mouse(MouseButton::left, false, view.onScreen({3, 0.5, 0}));
        CHECK(view.chosen() == lines({"a", "b"}));
        making.drag(view.onScreen({0, 0.5, 0}), view.onScreen({2, 0.5, 4}));
        CHECK(making.at("a") == (Vec3{2, 0.5, 4}) && making.at("b") == (Vec3{5, 0.5, 4}) && view.chosen().size() == 2);
        view.undo();
        making.run();
        CHECK(view.text().text() == row && !view.canUndo() && view.chosen().size() == 2);

        // Around the middle of both.
        view.key("r", false, false);
        const Vec3 middle = view.onScreen({1.5, 0.5, 0});
        making.move({middle.x + 100, middle.y, 0});
        view.key("escape", false, false);
        making.run();
        making.move({middle.x + 100, middle.y, 0});
        view.key("r", false, false);
        making.move({middle.x, middle.y + 100, 0});
        view.key("enter", false, false);
        making.run();
        CHECK(close(making.at("a").x, 1.5, 0.01) && close(making.at("b").x, 1.5, 0.01) && close(std::abs(making.at("a").z), 1.5, 0.01) && close(making.at("a").z, -making.at("b").z, 0.01));
        CHECK(making.get("a", "turn") != "nothing" && making.get("a", "turn") == making.get("b", "turn"));
        view.undo();
        making.run();

        view.key("d", true, false);
        making.run();
        CHECK(view.busy() && view.chosen() == lines({"b 2", "a 2"}));
        view.key("escape", false, false);
        making.run();
        CHECK(view.text().text() == row && view.chosen() == lines({"b", "a"}));
        view.selectAll(); // but not what is locked
        CHECK(view.chosen() == lines({"a", "b", "c"}));
        view.select(lines({"a", "b"}));
        view.moveTo("4, 0.5, 1");
        making.run();
        CHECK(making.at("a") == (Vec3{1, 0.5, 1}) && making.at("b") == (Vec3{4, 0.5, 1}));
        view.setAll("color", "blue");
        view.setAll("body", "none"); // before the first is shown
        making.run();
        CHECK(making.get("a", "color") == "blue" && making.get("b", "body") == "none");
        view.remove();
        making.run();
        CHECK(making.line("a") < 0 && making.line("b") < 0 && view.text().find("light", "c") > 0 && view.chosen().empty());
        view.undo();
        making.run();
        CHECK(making.line("a") > 0 && view.chosen() == lines({"a", "b"}));
    });

    test("a box selects, groups stay together, and locked things stay as they are", [&] {
        Making making(row);
        SceneView& view = *making.view;
        const auto box = [&](const Vec3& from, const Vec3& to) {
            view.key("b", false, false);
            CHECK(view.busy());
            const Vec3 a = view.onScreen(from), b = view.onScreen(to);
            making.drag({std::min(a.x, b.x) - 8, std::min(a.y, b.y) - 8, 0}, {std::max(a.x, b.x) + 8, std::max(a.y, b.y) + 8, 0});
            CHECK(!view.busy());
        };
        box({0, 0.5, 0}, {3, 0.5, 0});
        CHECK(view.chosen().size() == 2);
        view.key("g", false, true);
        making.run();
        CHECK(view.grouped() && making.get("a", "group") == making.get("b", "group") && making.get("a", "group") != "nothing");
        view.select(std::nullopt);
        making.click(view.onScreen({0, 0.5, 0}));
        CHECK(view.chosen().size() == 2 && view.selected() == making.line("a"));
        view.duplicate();
        making.run();
        view.key("enter", false, false);
        making.run();
        CHECK(making.get("a 2", "group") == making.get("b 2", "group") && making.get("a 2", "group") != making.get("a", "group"));
        view.undo();
        making.run();
        view.key("g", true, true);
        making.run();
        CHECK(making.get("a", "group") == "nothing" && making.get("b", "group") == "nothing");

        CHECK(!view.under(static_cast<int>(view.onScreen({0, 0, 5}).x), static_cast<int>(view.onScreen({0, 0, 5}).y))); // the floor
        view.select(making.line("floor"));
        view.key("g", false, false);
        CHECK(!view.busy());
        view.remove();
        view.setAll("color", "red");
        making.run();
        CHECK(making.line("floor") > 0 && making.get("floor", "color") == "nothing");
        view.lock(false);
        making.run();
        CHECK(making.get("floor", "locked") == "nothing");
        view.remove();
        making.run();
        CHECK(making.line("floor") < 0);
    });

    test("new things go where the mouse is, also on top of others", [] {
        Making making(open);
        SceneView& view = *making.view;
        const auto things = thingsToPlace(making.folder.folder, false);
        const auto box = std::find_if(things.begin(), things.end(), [](const NewThing& thing) { return thing.title == "Box"; });
        CHECK(box != things.end());
        view.place(*box);
        making.click(view.onScreen({-4, 0, 2}));
        CHECK(making.at("box 2") == (Vec3{-4, 0.5, 2}) && view.placing());
        making.click(view.onScreen({-4, 1, 2}));
        CHECK(making.at("box 3") == (Vec3{-4, 1.5, 2}));
        view.key("escape", false, false);
        CHECK(!view.placing());
    });

    test("a change that does not work is taken back", [] {
        Making making(open);
        SceneView& view = *making.view;
        view.select(making.line("box"));
        view.set("body", "wobbly");
        making.run();
        CHECK(view.text().text() == open && !view.changed() && !view.canUndo());
        CHECK(view.status().find("'body' should be") != std::string::npos);
        view.set("body", "still");
        making.run();
        CHECK(making.get("box", "body") == "still" && view.project().problem().empty());
        view.rename("floor");
        making.run();
        CHECK(making.line("floor 2") > 0);
    });

    test("on a landscape things stand on the ground, and it stays while they change", [] {
        const std::string land = "environment = 3D\n[block grass]\ncolor = green\n[landscape]\nview = 32\n[object box]\nposition = 3, 0, 3\non ground = yes\nbody = still\n";
        Making making(land);
        SceneView& view = *making.view;
        const BlockGrid* grid = view.kernel().get<Blocks>().find("one");
        const auto top = [&](double x, double z) { return grid->landscape().surface(static_cast<int>(x), static_cast<int>(z)); };
        making.run(20);
        const Vec3 before = making.at("box");
        CHECK(close(before.y, top(3, 3) + 0.5));
        view.select(making.line("box"));
        making.drag(view.onScreen(before), view.onScreen({before.x + 4, before.y, before.z}));
        const Vec3 after = making.at("box");
        CHECK(after.x > 5 && making.get("box", "position").find(", 0, ") != std::string::npos);
        CHECK(after.y >= top(after.x, after.z) + 0.5);
        CHECK(view.kernel().get<Blocks>().find("one") == grid); // was not made again
        NewThing thing{"", "Box", "object", "new", {{"size", "1, 1, 1"}}, {1, 1, 1}};
        view.place(thing);
        const int x = 0, z = 6;
        making.click(view.onScreen({x + 0.1, static_cast<double>(top(x, z)), z + 0.1}));
        CHECK(making.get("new", "on ground") == "yes" && making.at("new").x == x && close(making.at("new").y, top(making.at("new").x, making.at("new").z) + 0.5));
    });

    const std::string field = "environment = 3D\n[block grass]\ncolor = green\n[block wood]\ncolor = brown\n[landscape]\nhills = 0\ncaves = no\nview = 32\n\n[object box]\nposition = 9, 0, 9\non ground = yes\nbody = still\n";
    test("blocks are built and dug by hand, and every drag is one step", [&] {
        Making making(field);
        SceneView& view = *making.view;
        making.run(20);
        const BlockGrid* grid = view.kernel().get<Blocks>().find("one");
        const auto things = view.thingsToBuild();
        const auto thing = [&](const std::string& title) { return *std::find_if(things.begin(), things.end(), [&](const NewThing& each) { return each.title == title; }); };
        const BlockId wood = *grid->kinds().find("wood"), grass = *grid->kinds().find("grass");
        CHECK(things.size() == 4);
        const auto on = [&](double x, double y, double z) { return view.onScreen({x, y, z}); };

        view.place(thing("wood"));
        making.drag(on(-2, 0, 3), on(3, 0, 3));
        for (int x = -2; x <= 3; ++x) CHECK(grid->at({x, 0, 3}) == wood);
        CHECK(view.text().get(view.text().find("built", ""), "1") == "wood at -2..3 0 3" && view.project().problem().empty());
        CHECK(view.kernel().get<Blocks>().find("one") == grid); // was not made again
        view.undo();
        making.run();
        CHECK(grid->at({0, 0, 3}) == air && view.text().text() == field);
        view.redo();
        making.run();
        CHECK(grid->at({0, 0, 3}) == wood);

        // A box, three high.
        view.buildShape = BuildShape::walls;
        making.mouse(MouseButton::left, true, on(-3, 0, 5));
        making.move(on(1, 0, 8));
        for (int i = 0; i < 2; ++i) view.kernel().messages().publish(MouseWheelTurned{1});
        making.mouse(MouseButton::left, false, on(1, 0, 8));
        making.run();
        CHECK(grid->at({-3, 2, 5}) == wood && grid->at({1, 0, 8}) == wood && grid->at({-1, 1, 6}) == air && grid->at({-3, 3, 5}) == air);

        // Stopping halfway puts everything back.
        const std::string before = view.text().text();
        view.buildShape = BuildShape::ball;
        view.place(thing("Dig"));
        making.mouse(MouseButton::left, true, on(6, 0, 0));
        CHECK(grid->at({6, -1, 0}) == air && grid->at({6, -2, 0}) == air && view.busy());
        view.key("escape", false, false);
        making.run();
        CHECK(grid->at({6, -1, 0}) == grass && view.text().text() == before);
        making.click(on(9, 0, 6));
        CHECK(grid->at({9, -1, 6}) == air);
        view.undo();
        making.run();
        CHECK(grid->at({9, -1, 6}) == grass && view.text().text() == before);

        // What was built is there again when the scene opens.
        view.save();
        making.view = std::make_unique<SceneView>(making.folder.folder, "one", nullptr, nullptr, false);
        making.run();
        CHECK(making.view->kernel().get<Blocks>().find("one")->at({-3, 2, 5}) == wood);
    });

    test("something that was built becomes a building to use again", [&] {
        Making making(field + "[built]\n1 = wood at 0..2 0..1 4, 0 2 4\n2 = nothing at 5 -1 5\n");
        SceneView& view = *making.view;
        making.run(20);
        const auto thing = [&](const std::string& title) {
            const auto things = view.thingsToBuild();
            const auto found = std::find_if(things.begin(), things.end(), [&](const NewThing& each) { return each.title == title; });
            return found == things.end() ? NewThing{} : *found;
        };
        view.onTake = [&](const BuiltBlocks& blocks) { making.folder.write("structures/wall.txt", structureText(blocks)); };
        view.place(thing("Save what I built..."));
        making.drag(view.onScreen({-1, 0, 6}), view.onScreen({7, 0, 1}));
        view.refresh();
        making.run();
        CHECK(thing("wall").kind == "build structure" && view.text().text().ends_with("5 -1 5\n"));
        view.place(thing("wall"));
        view.key("r", false, false);
        making.click(view.onScreen({-5, 0, 2}));
        const BlockGrid* grid = view.kernel().get<Blocks>().find("one");
        int count = 0, across = 0;
        for (int x = -9; x < -1; ++x) {
            for (int z = -2; z < 7; ++z) {
                for (int y = 0; y < 4; ++y) count += grid->at({x, y, z}) != air;
                across += grid->at({x, 0, z}) != air && x == -5;
            }
        }
        CHECK(count == 7 && across == 3); // turned a quarter
        view.undo();
        making.run();
        CHECK(view.kernel().get<Blocks>().find("one")->at({-5, 0, 2}) == air);
    });

    test("tiles are built and dug in 2D", [] {
        Making making("environment = 2D\n[tile grass]\ncolor = green\n[landscape]\nhills = 0\ncaves = no\n");
        SceneView& view = *making.view;
        making.run(10);
        const auto things = view.thingsToBuild();
        view.place(things.at(1));
        view.buildShape = BuildShape::box;
        making.drag(view.onScreen({2, 3.5, 0}), view.onScreen({5, 5.5, 0}));
        const BlockGrid* grid = view.kernel().get<Blocks>().find("one");
        CHECK(grid->at({2, 3, 0}) != air && grid->at({5, 5, 0}) != air && grid->at({6, 5, 0}) == air);
        view.buildShape = BuildShape::blocks;
        view.place(things.at(0));
        making.click(view.onScreen({3, 4.5, 0}));
        CHECK(grid->at({3, 4, 0}) == air && view.text().text().find("[built]") != std::string::npos);
    });

    test("it works for 2D and both kinds of 2.5D", [] {
        for (const std::string start : {"environment = 2D\n", "environment = 2.5D\n", "environment = 2.5D\nstyle = angled-view\n"}) {
            Making making(start + "[object box]\nposition = 1, 1\nbody = still\n");
            SceneView& view = *making.view;
            const Vec3 on = view.onScreen(making.at("box"));
            CHECK(view.under(static_cast<int>(on.x), static_cast<int>(on.y)) == making.line("box"));
            making.drag(on, view.onScreen({4, 3, making.at("box").z}));
            CHECK(close(making.at("box").x, 4, 0.51) && close(making.at("box").y, 3, 0.51));
            view.place(NewThing{"", "Box", "object", "new", {{"size", "1, 1, 1"}}, {1, 1, 1}});
            making.click(view.onScreen({-3, 1, 0.5}));
            CHECK(close(making.at("new").x, -3, 0.51) && close(making.at("new").y, 1, 0.51));
        }
    });

    test("a model can be made larger in a scene", [] {
        TestFolder folder;
        folder.write("game.txt", "title = Test\nstart = one\n").write("models/item/post.txt", "[part body]\nposition = 0, 1, 0\nsize = 1, 2, 1\n");
        folder.write("scenes/one.txt", "environment = 3D\n[object post]\nmodel = item/post\nposition = 0, 1, 0\nbody = still\n");
        SceneView view(folder.folder, "one", nullptr, nullptr, false);
        view.select(view.text().find("object", "post"));
        view.set("scale", "1.5");
        for (int i = 0; i < 3; ++i) view.update(1.0 / 60);
        CHECK(view.project().problem().empty() && view.size() == (Vec3{1.5, 3, 1.5}));
        CHECK(view.kernel().get<Physics>().body("one", view.project().find("post")->id).size == (Vec3{1.5, 3, 1.5}));
    });

    test("new games and scenes of every kind work right away", [] {
        TestFolder folder;
        for (std::size_t i = 0; i < sceneStarts().size(); ++i) {
            const fs::path game = makeGame(folder.folder, "Game " + std::to_string(i), i, i % 2 == 0);
            makeScene(game, "second", i);
            CHECK_FAILS(makeScene(game, "second", i), "already");
            Playing playing(game);
            playing.run(0.5);
            CHECK(playing.kernel.get<MainMenu>().isOpen() == (i % 2 == 0));
            if (i % 2 == 0) playing.kernel.get<MainMenu>().make({"One", "", "", {}});
            playing.run(1);
            CHECK(playing.project().player() != 0 && playing.failed.empty());
            const Vec3 at = playing.scene().placement(playing.project().player()).position;
            playing.run(0.5);
            const Vec3 later = playing.scene().placement(playing.project().player()).position;
            CHECK(close(at.y, later.y, 0.01) && close(at.z, later.z, 0.01)); // stands on something
        }
        CHECK_FAILS((void)makeGame(folder.folder, "Game 1", 0, false), "already");
        CHECK(problemWithName("a:b") != "" && problemWithName("") != "" && problemWithName("con") != "" && problemWithName("My game 2").empty());
    });

    test("the main menu of a game can be set up, and the rest stays", [] {
        const std::string start = "title = Test\nstart = one\n# mine\n[world type two]\ntitle = Second\n\n[template x]\nsize = 1, 1, 1\n";
        SceneText text(start);
        MainMenuSettings settings = mainMenuOf(text);
        CHECK(!settings.there && settings.types == std::vector<std::string>{"two"});
        settings.there = true;
        settings.text = "Hello";
        settings.types = {"two", "one"};
        setMainMenu(text, settings);
        CHECK(text.get(text.find("main", "menu"), "text") == "Hello" && text.get(text.find("world", "type two"), "title") == "Second");
        CHECK(text.find("world", "type one") > 0 && text.get(text.find("saves", ""), "autosave") == "60");
        const MainMenuSettings again = mainMenuOf(text);
        CHECK(again.there && again.worlds && again.autosave && again.types.size() == 2);
        const std::string before = text.text();
        setMainMenu(text, again);
        CHECK(text.text() == before);
        MainMenuSettings none = again;
        none.there = false;
        setMainMenu(text, none);
        CHECK(text.find("main", "menu") < 0 && text.find("world", "type two") < 0 && text.find("template", "x") > 0 && text.text().find("# mine") != std::string::npos);
    });

    if (count > 1) {
        test("the sample games can be edited, and changes are quick", [&] {
            for (const char* name : {"block-worlds/blocks", "block-worlds/tiles", "village/village"}) {
                const std::string both = name;
                const fs::path game = fs::path(arguments[1]) / "games" / both.substr(0, both.find('/'));
                const std::string scene = both.substr(both.find('/') + 1);
                if (!fs::exists(game / "scenes" / (scene + ".txt"))) continue;
                SceneView view(game, scene, nullptr, nullptr, false);
                for (int i = 0; i < 30; ++i) view.update(1.0 / 60);
                CHECK(thingsToPlace(game, false).size() > 5);
                const auto begin = std::chrono::steady_clock::now();
                SceneText text = view.text();
                text.add("object", "test box", {{"position", "0, 3, 0"}});
                view.change(text);
                view.update(1.0 / 60);
                std::printf("      %s: a change takes %.0f ms\n", name, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count());
                CHECK(view.project().find("test box") && view.project().problem().empty());
            }
        });
    }
    return failures == 0 ? 0 : 1;
}
