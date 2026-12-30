// Made by AI
// Input: actions and their keys, telling keyboards apart, controllers, and the menu for changing keys.

#include <cmath>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "accursed/animation/animation.hpp"
#include "accursed/captions/captions.hpp"
#include "accursed/controls/player_settings.hpp"
#include "accursed/input/input.hpp"
#include "accursed/ai/ai.hpp"
#include "accursed/commands/commands.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/physics/physics.hpp"
#include "accursed/platform/platform.hpp"
#include "accursed/project/game_files.hpp"
#include "accursed/project/project.hpp"
#include "accursed/rendering/rendering.hpp"
#include "accursed/rigging/rigging.hpp"
#include "accursed/world/world_module.hpp"
#include "check.hpp"

using namespace accursed;
namespace fs = std::filesystem;

namespace {

// Pretends to be Windows, with two keyboards.
class TwoKeyboards final : public Module, public Platform {
public:
    ModuleInfo info() const override { return {"two-keyboards", {0, 1}, {{"platform", {1, 6}}}, {}}; }
    void start(Kernel& kernel) override { kernel.provide<Platform>(*this); }
    WindowSize windowSize() const override { return {800, 600}; }
    bool closeRequested() const override { return false; }
    bool focused() const override { return focus; }
    std::vector<std::string> attachedKeyboards() const override { return attached; }
    std::vector<std::string> attached{"first", "second"};
    std::vector<Device> devices() const override { return {{1, "keyboard 1", "first"}, {2, "keyboard 2", "second"}, {3, "mouse 1", "mouse"}}; }
    void setTitle(const std::string&) override {}
    double secondsSinceStart() const override { return 0; }
    void* nativeWindow() const override { return nullptr; }
    bool focus = true;
};

class NoGraphics final : public GraphicsBackend {
public:
    void start(void*) override {}
    Image draw(const Frame&, bool) override { return {}; }
};

using Pads = std::vector<ControllerState>;
class FakePads final : public ControllerReader {
public:
    explicit FakePads(std::shared_ptr<Pads> pads) : pads_(std::move(pads)) {}
    std::vector<ControllerState> read() override { return *pads_; }

private:
    std::shared_ptr<Pads> pads_;
};

std::unique_ptr<Module> inputWith(const std::shared_ptr<Pads>& pads) {
    auto module = makeInput();
    dynamic_cast<Input&>(*module).controllers().add("fake", [pads] { return std::make_unique<FakePads>(pads); });
    return module;
}

struct Desk {
    Kernel kernel;
    TwoKeyboards* platform = nullptr;
    std::shared_ptr<Pads> pads = std::make_shared<Pads>();
    std::string heard; // such as "+jump(kb_1-space) -jump(kb_1-space) "
    Subscription actions;
    Desk() {
        auto own = std::make_unique<TwoKeyboards>();
        platform = own.get();
        kernel.add(std::move(own));
        kernel.add(inputWith(pads));
        kernel.start();
        actions = kernel.messages().subscribe<ActionChanged>([this](const ActionChanged& change) {
            heard += (change.down ? "+" : "-") + change.action + "(" + change.key + ") ";
        });
        input().setAction({"jump", "Jump", {"space", "pad a"}});
        input().setAction({"walk down", "Walk down", {"s", "pad left stick down"}});
        input().setAction({"dig", "Dig", {"mouse left"}});
    }
    Input& input() { return kernel.get<Input>(); }
    void key(const std::string& name, bool down, DeviceId device = 1) { kernel.messages().publish(KeyChanged{name, down, device}); }
    void tap(const std::string& name, DeviceId device = 1) {
        key(name, true, device);
        key(name, false, device);
    }
    std::string told() { return std::exchange(heard, {}); }
};

void write(const fs::path& file, const std::string& text) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
}

struct Game {
    fs::path folder = ownFolder("accursed-input-test");
    Kernel kernel;
    std::shared_ptr<Pads> pads = std::make_shared<Pads>();
    Game() { fs::remove_all(folder); }
    ~Game() {
        std::error_code ignored;
        fs::remove_all(folder, ignored);
    }
    void start() {
        kernel.add(makePlatform({.width = 640, .height = 480, .visible = false}));
        kernel.add(std::make_unique<WorldModule>(EnvironmentChoice{.environment = "3D"}));
        kernel.add(makePhysics());
        kernel.add(makeRendering());
        kernel.add(makeRigging());
        kernel.add(makeAnimation());
        kernel.add(makeBlocks());
        kernel.add(makeAudio("silent"));
        kernel.add(inputWith(pads));
        kernel.add(makeControlsMenu());
        kernel.add(makeCaptions());
        kernel.add(makeAi());
        kernel.add(makeAssets());
        kernel.add(makeCommands());
        kernel.add(makeGameParts());
        kernel.add(makeProject(folder));
        kernel.start();
    }
    void tap(const std::string& name) {
        kernel.messages().publish(KeyChanged{name, true});
        kernel.messages().publish(KeyChanged{name, false});
        kernel.update(0.02);
    }
};

int differences(const Image& a, const Image& b) {
    int count = 0;
    for (std::size_t i = 0; i < a.pixels.size(); i += 4) count += std::abs(a.pixels[i] - b.pixels[i]) > 20;
    return count;
}

} // namespace

int main() {
    test("keys are read from text", [] {
        CHECK((parseKeys(" Space, pad a ,KB_2-S") == std::vector<std::string>{"space", "pad a", "kb_2-s"}));
        CHECK(parseKeys("none").empty() && textOfKeys({}) == "none");
        CHECK(textOfKeys({"space", "kb_2-s"}) == "space, kb_2-s");
        CHECK((keyboardOf("kb_12-page up") == std::pair<int, std::string>{12, "page up"}));
        CHECK(isKey("kb_1-f5") && !isKey("kb_0-s") && !isKey("kb_-s") && !isKey("kb_1-mouse left") && !isKey("kb_1-"));
        CHECK_FAILS((void)parseKeys("space, jumpy"), "no key named 'jumpy'");
        CHECK_FAILS((void)parseKeys("space,"), "no key named ''");
        CHECK(titleOfKey("kb_2-s") == "KB_2-S" && titleOfKey("pad left bumper") == "Left bumper" && titleOfKey("left") == "Left arrow");
    });
    test("an action happens with any of its keys, and says which", [] {
        Desk desk;
        desk.key("space", true);
        CHECK(desk.input().held("jump") && desk.input().amount("jump") == 1);
        CHECK(desk.input().held("jump", 1) && !desk.input().held("jump", 2));
        desk.key("space", false);
        CHECK(!desk.input().held("jump"));
        CHECK(desk.told() == "+jump(kb_1-space) -jump(kb_1-space) ");
        desk.kernel.messages().publish(MouseButtonChanged{MouseButton::left, true, 30, 40, false, 3});
        CHECK(desk.told() == "+dig(mouse left) ");
        CHECK(desk.input().pointer() && desk.input().pointer()->x == 30.5 && desk.input().pointer()->y == 40.5);
        desk.input().setAction({"zoom", "Zoom", {"wheel up"}});
        desk.kernel.messages().publish(MouseWheelTurned{1});
        CHECK(desk.told() == "+zoom(wheel up) -zoom(wheel up) ");
        CHECK(desk.input().amount("fly") == 0);
        CHECK_FAILS(desk.input().setAction({"fly", "Fly", {"wings"}}), "no key named 'wings'");
        CHECK_FAILS(desk.input().setKeys("fly", {"x"}), "no action named 'fly'");
    });
    test("the same key on another keyboard can do something else", [] {
        Desk desk;
        desk.input().setAction({"lamp", "Lamp", {"kb_2-s"}});
        desk.tap("space", 1);
        (void)desk.told();
        desk.tap("s", 1);
        CHECK(desk.told() == "+walk down(kb_1-s) -walk down(kb_1-s) ");
        desk.tap("s", 2);
        CHECK(desk.told() == "+lamp(kb_2-s) -lamp(kb_2-s) "); // and not walking as well
        desk.tap("space", 2); // plain keys still work on both
        CHECK(desk.told() == "+jump(kb_2-space) -jump(kb_2-space) ");
        desk.key("s", true, 1);
        desk.key("s", true, 2);
        CHECK(desk.input().held("lamp") && desk.input().held("walk down", 1) && !desk.input().held("walk down", 2));
        desk.key("s", false, 1);
        CHECK(desk.input().held("lamp") && !desk.input().held("walk down"));
    });
    test("keyboards keep their numbers when those are saved", [] {
        Desk first;
        first.tap("x", 2);
        first.tap("x", 1);
        CHECK((first.input().keyboards() == std::vector<std::string>{"second", "first"})); // in the order they were used
        Desk later;
        later.input().setKeyboards(first.input().keyboards());
        later.input().setAction({"lamp", "Lamp", {"kb_1-s"}});
        later.tap("s", 1);
        CHECK(later.told() == "+walk down(kb_2-s) -walk down(kb_2-s) ");
        later.tap("s", 2);
        CHECK(later.told() == "+lamp(kb_1-s) -lamp(kb_1-s) ");
        CHECK(later.input().devices()[0].name == "keyboard 2");
        later.key("s", true, unknownDevice);
        CHECK(later.told() == "+walk down(s) "); // a key that a program presses
        CHECK(later.input().keyboards().size() == 2);
    });
    test("players change keys, and get the usual ones back", [] {
        Desk desk;
        desk.input().setKeys("jump", {"j"});
        desk.tap("space");
        CHECK(desk.told().empty());
        desk.tap("j");
        CHECK(desk.told() == "+jump(kb_1-j) -jump(kb_1-j) ");
        CHECK(desk.input().changes().size() == 1);
        desk.input().setAction({"jump", "Jump", {"enter"}}); // the game was saved with other keys
        CHECK(desk.input().actions()[0].keys == std::vector<std::string>{"j"});
        desk.input().resetKeys("jump");
        CHECK(desk.input().actions()[0].keys == std::vector<std::string>{"enter"} && desk.input().changes().empty());
    });
    test("a menu can have every key for itself", [] {
        Desk desk;
        std::string pressed;
        const auto presses = desk.kernel.messages().subscribe<InputPress>([&](const InputPress& press) { pressed += (press.down ? "+" : "-") + press.exact + " "; });
        desk.key("s", true);
        desk.input().onlyPresses(true);
        CHECK(desk.told() == "+walk down(kb_1-s) -walk down(kb_1-s) ");
        desk.key("space", true);
        CHECK(desk.told().empty() && !desk.input().held("jump"));
        desk.input().onlyPresses(false);
        CHECK(!desk.input().held("jump")); // only once it is pressed again
        desk.key("space", false);
        CHECK(desk.told().empty());
        desk.key("space", true);
        CHECK(desk.input().held("jump"));
        CHECK(pressed == "+kb_1-s +kb_1-space -kb_1-space +kb_1-space ");
    });
    test("controllers have buttons that are pressed and sticks that go part of the way", [] {
        Desk desk;
        *desk.pads = {{0, {{"pad a", 1}, {"pad left stick down", 0.3}}}, {1, {}}};
        desk.kernel.update(0.02);
        CHECK(desk.told() == "+jump(pad a) ");
        CHECK(std::abs(desk.input().amount("walk down") - 0.3) < 1e-9 && !desk.input().held("walk down"));
        *desk.pads = {{0, {{"pad left stick down", 0.6}}}, {1, {{"pad a", 1}}}};
        desk.kernel.update(0.02);
        CHECK(desk.input().held("walk down"));
        CHECK(desk.input().held("jump"));
        (void)desk.told();
        *desk.pads = {{0, {{"pad left stick down", 0.45}}}};
        desk.kernel.update(0.02);
        CHECK(desk.told() == "-jump(pad a) "); // the stick is still far enough
        desk.platform->focus = false; // someone is using another program
        desk.kernel.update(0.02);
        CHECK(desk.told() == "-walk down(pad left stick down) " && desk.input().amount("walk down") == 0);
        CHECK(desk.input().devices().size() == 5);
    });
    test("Xbox controllers can be looked for", [] { CHECK(makeControllerReader()->read().size() <= 4); });
    test("a game chooses its keys in game.txt", [] {
        Game game;
        const std::string scene = "environment = 3D\n[object p]\ncontrols = player\n";
        write(game.folder / "scenes/a.txt", scene);
        write(game.folder / "game.txt", "title = T\n[controls]\njump = J, pad b\ncaptions = none\n");
        const auto actions = loadGame(game.folder).actions;
        const auto keysOf = [&](const std::string& name) {
            for (const auto& action : actions) {
                if (action.name == name) return textOfKeys(action.keys);
            }
            return std::string("missing");
        };
        CHECK(keysOf("jump") == "j, pad b" && keysOf("captions") == "none" && keysOf("settings") == "escape, pad start");
        for (const auto& action : usualActions()) {
            for (const auto& key : action.keys) CHECK(isKey(key));
        }
        write(game.folder / "game.txt", "title = T\n[controls]\nfly = j\n");
        CHECK_FAILS((void)loadGame(game.folder), "game.txt, line 3: Players cannot 'fly'. The choices are: walk left");
        write(game.folder / "game.txt", "title = T\n[controls]\njump = jumpy\n");
        CHECK_FAILS((void)loadGame(game.folder), "line 3: There is no key named 'jumpy'");
    });
    test("a controller plays the game, and the menu changes keys", [] {
        Game game;
        write(game.folder / "scenes/a.txt", "environment = 3D\n[object floor]\nposition = 0, -1, 0\nsize = 90, 1, 90\nbody = still\n[object p]\ncontrols = player\nspeed = 6\n");
        write(game.folder / "game.txt", "title = T\n");
        game.start();
        auto& input = game.kernel.get<Input>();
        auto& menu = game.kernel.get<ControlsMenu>();
        const Scene& scene = *game.kernel.get<World>().findScene("a");
        const auto at = [&] { return scene.placement(2).position; };
        const auto run = [&](int steps) { for (int i = 0; i < steps; ++i) game.kernel.update(1.0 / 60); };
        run(90);
        const Vec3 start = at();
        *game.pads = {{0, {{"pad left stick right", 0.5}, {"pad right stick up", 1}}}};
        run(60);
        CHECK(std::abs(at().x - start.x - 3) < 0.2); // half speed
        CHECK(input.pointer() && input.pointer()->byController && input.pointer()->y < 1 && std::abs(input.pointer()->x - 320) < 1);
        *game.pads = {{0, {{"pad a", 1}}}};
        run(10);
        CHECK(at().y > start.y + 0.3);
        *game.pads = {{0, {}}};
        run(90);

        const Image before = game.kernel.get<Rendering>().capture();
        *game.pads = {{0, {{"pad start", 1}}}};
        run(2);
        CHECK(menu.isOpen());
        CHECK(differences(before, game.kernel.get<Rendering>().capture()) > 20000);
        *game.pads = {{0, {}}};
        run(1);
        for (int i = 0; i < 8; ++i) game.tap("down"); // to Jump
        game.tap("enter");
        game.tap("j");
        const auto keysOf = [&](const std::string& name) {
            for (const auto& action : input.actions()) {
                if (action.name == name) return textOfKeys(action.keys);
            }
            return std::string("missing");
        };
        CHECK(keysOf("jump") == "j, pad a");
        game.tap("enter");
        *game.pads = {{0, {{"pad x", 1}}}};
        run(1);
        *game.pads = {{0, {}}};
        run(1);
        CHECK(keysOf("jump") == "j, pad x");
        game.tap("enter");
        game.tap("c"); // was for captions
        CHECK(keysOf("jump") == "c, pad x" && keysOf("captions") == "pad back");
        game.tap("enter");
        game.tap("escape"); // nothing changes, and the settings stay
        CHECK(menu.isOpen() && keysOf("jump") == "c, pad x");
        game.tap("backspace");
        CHECK(keysOf("jump") == "space, pad a");

        // The mouse: each row is where it is drawn, and the first one goes back to the game.
        for (int y = 1; y < 480 && menu.isOpen(); y += 6) {
            game.kernel.messages().publish(MouseButtonChanged{MouseButton::left, true, 320, y});
            game.kernel.messages().publish(MouseButtonChanged{MouseButton::left, false, 320, y});
        }
        CHECK(!menu.isOpen() && keysOf("captions") == "pad back");
        run(3);
        CHECK(differences(before, game.kernel.get<Rendering>().capture()) < 20000);
        game.tap("escape");
        CHECK(menu.isOpen());
        game.tap("up"); // around to the end, which resets everything
        game.tap("enter");
        CHECK(input.changes().empty() && keysOf("captions") == "c, pad back");
        bool quit = false;
        const auto quits = game.kernel.messages().subscribe<ActionChanged>([&](const ActionChanged& change) { quit = quit || change.action == "quit"; });
        game.tap("down");
        game.tap("enter");
        CHECK(!menu.isOpen() && !quit);
        game.tap("escape");
        game.tap("down");
        game.tap("enter");
        CHECK(!menu.isOpen() && quit);
    });
    test("the default keyboard is asked for when there are more", [] {
        struct Start {
            Kernel kernel;
            TwoKeyboards* platform = nullptr;
            Start(std::vector<std::string> attached, const PlayerSettings& settings) {
                auto own = std::make_unique<TwoKeyboards>();
                platform = own.get();
                platform->attached = std::move(attached);
                kernel.add(std::move(own));
                kernel.add(std::make_unique<WorldModule>(EnvironmentChoice{.environment = "3D"}));
                kernel.add(makeRendering([] { return std::make_unique<NoGraphics>(); }));
                kernel.add(makeInput());
                kernel.add(makeControlsMenu());
                kernel.start();
                for (const auto& action : usualActions()) input().setAction(action);
                useSettings(settings, input(), menu(), *platform);
            }
            Input& input() { return kernel.get<Input>(); }
            ControlsMenu& menu() { return kernel.get<ControlsMenu>(); }
            void tap(const std::string& name, DeviceId device) {
                kernel.messages().publish(KeyChanged{name, true, device});
                kernel.messages().publish(KeyChanged{name, false, device});
                kernel.update(0.02);
            }
        };
        using Marks = std::vector<std::string>;
        Start one({"first"}, {});
        CHECK(!one.menu().isOpen() && one.input().keyboards() == Marks{"first"});

        Start two({"first", "second"}, {});
        CHECK(two.menu().isOpen());
        two.tap("escape", 2); // any key will do
        CHECK(!two.menu().isOpen() && two.input().keyboards() == Marks{"second"});
        two.tap("s", 1);
        CHECK((two.input().keyboards() == Marks{"second", "first"}));

        // Later in the settings, which open with Escape on any keyboard.
        two.tap("escape", 1);
        CHECK(two.menu().isOpen());
        two.tap("down", 1);
        two.tap("down", 1);
        two.tap("enter", 1);
        two.tap("x", 1);
        CHECK((two.input().keyboards() == Marks{"first", "second"}));
        // With two keyboards, a new key is only for the one it was pressed on.
        for (int i = 0; i < 6; ++i) two.tap("down", 1);
        two.tap("enter", 1);
        two.tap("s", 2);
        for (const auto& action : two.input().actions()) {
            if (action.name == "jump") CHECK(textOfKeys(action.keys) == "kb_2-s, pad a");
            if (action.name == "walk down") CHECK(textOfKeys(action.keys) == "s, down, pad left stick down");
        }

        const fs::path file = ownFolder("accursed-input-settings");
        const PlayerSettings chosen{false, true, two.input().changes(), two.input().keyboards()};
        savePlayerSettings(chosen, file);
        CHECK(loadPlayerSettings(file) == chosen);
        Start again({"second", "first"}, loadPlayerSettings(file));
        CHECK(!again.menu().isOpen());
        again.kernel.messages().publish(KeyChanged{"s", true, 2});
        CHECK(again.input().held("jump") && !again.input().held("walk down"));
        Start moved({"third", "fourth"}, loadPlayerSettings(file));
        CHECK(moved.menu().isOpen()); // none of the keyboards from before
        write(file, "captions = no\nkeys for jump = wings\nhello\n");
        CHECK(loadPlayerSettings(file).keys.empty() && !loadPlayerSettings(file).captions);
        fs::remove(file);
        CHECK(loadPlayerSettings(file) == PlayerSettings{});
    });
    return failures == 0 ? 0 : 1;
}