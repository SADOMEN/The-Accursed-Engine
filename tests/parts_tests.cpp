// Made by AI
// Commands, and parts that add something to games.

#include "playing.hpp"

using namespace accursed;

namespace {

// What a modder would write: a [greeting] section, a setting for objects and one for scenes.
class Greeter final : public Module, public GamePart {
public:
    ModuleInfo info() const override { return {"greeter", {1, 0}, {}, {{"game parts", {1, 0}}}}; }
    void start(Kernel& kernel) override {
        parts_ = &kernel.get<GameParts>();
        parts_->add(*this);
    }
    void stop() noexcept override { parts_->remove(*this); }

    std::vector<std::string> sections() const override { return {"greeting"}; }
    std::vector<std::string> objectSettings() const override { return {"greets"}; }
    std::vector<std::string> sceneSettings() const override { return {"mood"}; }
    void load(const GameData& game) override {
        words.clear();
        for (const auto& [scene, section] : game.others) {
            if (section.kind != "greeting") continue;
            Fields fields(section);
            words[section.name] = fields.text("words", "Hello");
            fields.finish();
        }
    }
    void enter(Project&, const RunningScene& scene) override {
        ++entered;
        const Section own = othersOf(*scene.data);
        mood = Fields(own).text("mood", "calm");
        for (const auto& object : scene.objects) {
            const Section settings = othersOf(*object.data);
            if (const auto* greets = Fields(settings).find("greets")) greeters[object.name] = greets->value;
        }
    }
    void leave() override { greeters.clear(); }
    void tick(double seconds) override { time += seconds; }
    void save(SaveData& to) const override { to["greeter"]["time"] = textOf(time); }
    void restore(const SaveData& from) override { time = numberIn(from.at("greeter").at("time")).value_or(0); }

    std::map<std::string, std::string> words, greeters;
    std::string mood;
    int entered = 0;
    double time = 0;

private:
    GameParts* parts_ = nullptr;
};

} // namespace

int main() {
    test("commands follow each other, wait and depend on values", [] {
        Kernel kernel;
        kernel.add(makeCommands());
        kernel.start();
        auto& commands = kernel.get<Commands>();
        std::string log, failed;
        double coins = 2;
        const auto listens = kernel.messages().subscribe<CommandFailed>([&](const CommandFailed& message) { failed = message.problem; });
        commands.add({"say", "say <words>", [&](const std::string& rest, const Doer&) { log += rest + "|"; }, [](const std::string& rest) { if (rest.empty()) throw CommandError("say what?"); }});
        commands.add({"say twice", "", [&](const std::string& rest, const Doer& doer) { commands.run("say " + rest + "; say " + rest, doer); }});
        commands.add({"loop", "", [&](const std::string&, const Doer& doer) { commands.run("loop", doer); }});
        commands.addReader([&](const std::string& name, const Doer&) { return name == "coins" ? std::optional(textOf(coins)) : std::nullopt; });
        CHECK(commands.run("say a; Say b", {}) && log == "a|b|");
        CHECK(commands.run("say twice c", {}) && log == "a|b|c|c|");
        log.clear();
        commands.run("if coins >= 3: say rich; say very", {});
        CHECK(log.empty());
        coins = 3;
        commands.run("if coins >= 3 and coins < 10: say rich; say very", {});
        CHECK(log == "rich|very|");
        log.clear();
        commands.run("say now; wait 0.5; say later", {"cave"});
        kernel.update(0.4);
        CHECK(log == "now|");
        kernel.update(0.2);
        CHECK(log == "now|later|");
        commands.run("wait 1; say never", {"cave"});
        commands.forget("cave");
        kernel.update(2);
        CHECK(log == "now|later|");
        CHECK(!commands.run("dance", {}) && failed.find("no command 'dance'") != std::string::npos);
        commands.run("loop", {});
        CHECK(failed.find("without an end") != std::string::npos);
        CHECK_FAILS(commands.check("say"), "say what?");
        CHECK_FAILS(commands.check("if coins: say a"), "should compare");
        CHECK_FAILS(commands.check("if coins > 1 say a"), "needs a :");
        CHECK_FAILS(commands.check("wait long; say a"), "number of seconds");
        CHECK(commands.fill("You have {coins} of {gold}.", {}) == "You have 3 of {gold}.");
        CHECK(commands.isSo("coins != 4 and red = Red", {}) && !commands.isSo("coins = 4", {}));
        CHECK(commands.isSo("coins = 4 or coins = 3", {}) && commands.isSo("coins = 3 and red = blue or red = red", {}) && !commands.isSo("coins = 4 and red = red or red = blue", {}));
        CHECK_FAILS(commands.check("if coins = 3 or coins: say a"), "should compare");
    });

    test("a part adds sections and settings, and others are still mistakes", [] {
        TestFolder game;
        game.write("game.txt", "title = x\n[greeting elf]\nwords = Good day\n").write("scenes/a.txt", "environment = 2D\nmood = happy\n[object elf]\ngreets = elf\ncopies = 2, 1\n");
        CHECK_FAILS(Playing(game.folder), "There is no [greeting]");
        auto own = std::make_unique<Greeter>();
        Greeter& greeter = *own;
        Playing playing(game.folder, [&](Kernel& kernel) { kernel.add(std::move(own)); });
        playing.run(0.5);
        CHECK(greeter.words["elf"] == "Good day" && greeter.mood == "happy" && greeter.entered == 1);
        CHECK(greeter.greeters.size() == 2 && greeter.greeters.contains("elf 2"));
        CHECK(greeter.time > 0.4);
        // A mistake keeps what there was.
        game.write("game.txt", "title = x\n[greeting elf]\nword = Good day\n");
        playing.run(0.6);
        CHECK(playing.project().problem().find("no setting named 'word'") != std::string::npos && greeter.words["elf"] == "Good day");
        game.write("game.txt", "title = x\n[greeting elf]\nwords = Bye\n");
        playing.run(0.6);
        CHECK(playing.project().problem().empty() && greeter.words["elf"] == "Bye" && greeter.entered == 2);
    });

    test("objects are used, made and removed with commands", [] {
        TestFolder game;
        game.write("game.txt", "start = a\n")
            .write("scenes/a.txt", flatScene + "[object lever]\nposition = 2, 0\nwhen used = make box; if left box = 2: disappear\n[object box]\nposition = -5, 3\nstarts = no\nbody = moving\n[object far]\nposition = 20, 0\nwhen used = remove floor\n")
            .write("scenes/b.txt", flatScene);
        Playing playing(game.folder);
        playing.run(0.1);
        CHECK(!playing.project().find("box") && playing.value("left box") == "0");
        playing.press("x");
        CHECK(playing.project().find("box") && playing.project().find("lever"));
        playing.press("x");
        CHECK(playing.value("left box") == "2" && !playing.project().find("lever") && playing.project().find("floor"));
        CHECK(playing.failed.empty());
        CHECK(playing.say("push 0, 10"));
        playing.run(0.2);
        CHECK(playing.at("hero").y > 1);
        CHECK(playing.say("pause"));
        const double height = playing.at("hero").y;
        playing.run(0.3);
        CHECK(playing.at("hero").y == height);
        CHECK(playing.say("go on; go to b"));
        playing.run(0.1);
        CHECK(playing.project().currentScene() == "b" && playing.value("scene") == "b");
        CHECK(!playing.say("make box") && playing.failed.find("no object named 'box'") != std::string::npos);
    });

    test("the whole game can be saved and brought back", [] {
        TestFolder game;
        game.write("game.txt", "start = a\n[block rock]\n[block dirt]\n")
            .write("scenes/a.txt", "environment = 3D\nkeeps = yes\n[landscape]\nshape = level\nsurface = rock\n[object hero]\ncontrols = player\n[object coin]\ncopies = 3, 1\nspacing = 5, 0\nposition = 5, 0, 5\n[object box]\nstarts = no\nbody = moving\n")
            .write("scenes/b.txt", flatScene);
        Playing playing(game.folder);
        auto& blocks = playing.kernel.get<Blocks>();
        playing.key("d", true);
        playing.run(1);
        playing.key("d", false);
        playing.run(0.2);
        const Vec3 at = playing.at("hero");
        CHECK(at.x > 3);
        blocks.setBlock("a", {3, 5, 3}, 2, blockTurn(Turn{0, 90, 0}));
        blocks.setBlock("a", {2, -1, 2}, air);
        playing.say("make box; make box");
        playing.scene().remove(playing.project().find("coin 2")->id);
        const std::string text = writeSave(playing.project().save());
        playing.say("restart");
        playing.run(0.1);
        CHECK(playing.at("hero").x < 0.1 && playing.project().find("coin 2") && blocks.find("a")->changes().empty());
        playing.project().restore(readSave(text, "test"));
        playing.run(1.0 / 60);
        CHECK(std::abs(playing.at("hero").x - at.x) < 0.01);
        CHECK(!playing.project().find("coin 2") && playing.project().find("coin 3") && playing.project().find("box 2"));
        CHECK(blocks.find("a")->at({3, 5, 3}) == 2 && blocks.find("a")->turnAt({3, 5, 3}) == blockTurn(Turn{0, 90, 0}) && blocks.find("a")->at({2, -1, 2}) == air);
        // A scene that keeps is the same after a visit somewhere else, except for where the player is.
        playing.say("go to b");
        playing.run(0.1);
        const std::string away = writeSave(playing.project().save());
        playing.say("go to a");
        playing.run(0.1);
        CHECK(!playing.project().find("coin 2") && playing.project().find("box 2") && playing.at("hero").x < 0.1);
        CHECK(blocks.find("a")->at({3, 5, 3}) == 2);
        // Also through a saved game.
        playing.say("restart");
        playing.run(0.1);
        CHECK(playing.project().find("coin 2"));
        playing.project().restore(readSave(away, "test"));
        playing.run(0.1);
        CHECK(playing.project().currentScene() == "b");
        playing.say("go to a");
        playing.run(0.1);
        CHECK(!playing.project().find("coin 2"));
        CHECK_FAILS((void)readSave("[a]\nnonsense\n", "one"), "one, line 2: This saved game is damaged");
        const SaveData odd{{"a", {{"x", "two\nlines \\ \"quoted\""}}}};
        CHECK(readSave(writeSave(odd), "x") == odd);
    });

    return failures == 0 ? 0 : 1;
}
