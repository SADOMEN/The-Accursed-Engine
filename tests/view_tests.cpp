// Made by AI
// Viewing a game in the editor: the test world, and the game that really runs there.

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <memory>
#include <string>

#include "accursed/editor/model_editor.hpp"
#include "accursed/editor/test_view.hpp"
#include "accursed/physics/physics.hpp"
#include "check.hpp"

using namespace accursed;
namespace fs = std::filesystem;

namespace {

const std::string name = "test world";

GameExtras extrasFor(const fs::path& game, const TestWorld& world, const std::string& open = "", std::shared_ptr<const Model> model = nullptr) {
    GameExtras extras;
    extras.start = name;
    if (model) extras.models[open] = std::move(model);
    extras.scenes[name] = testWorldText(game, world, open, extras);
    return extras;
}

bool has(const SceneData& scene, const std::string& object) {
    return std::any_of(scene.objects.begin(), scene.objects.end(), [&](const ObjectData& each) { return each.name == object; });
}

const ObjectData& playerOf(const SceneData& scene) {
    return *std::find_if(scene.objects.begin(), scene.objects.end(), [](const ObjectData& each) { return each.player; });
}

} // namespace

int main(int count, char** arguments) {
    if (count < 2) return 2;
    const fs::path root = arguments[1], sample = root / "games" / "block-worlds";

    test("the test world has one of everything", [&] {
        const GameData game = loadGame(sample, extrasFor(sample, {}));
        CHECK(game.start == name);
        const SceneData& scene = game.scenes.at(name);
        for (const char* each : {"player", "villager", "wendigo", "door", "AI_stairs", "AI_lamp", "ball", "coin", "crate 1", "shows walk", "shows AI_lurk"}) CHECK(has(scene, each));
        CHECK(!has(scene, "red light"));
        CHECK(std::count_if(scene.objects.begin(), scene.objects.end(), [](const ObjectData& each) { return each.player; }) == 1);
        CHECK(!fs::exists(sample / "scenes" / (name + ".txt")));
        CHECK(!loadGame(sample).scenes.contains(name));
    });
    test("every kind of test world works for every sample game", [&] {
        for (const char* folder : {"first-game", "block-worlds"}) {
            const fs::path game = root / "games" / folder;
            for (const TestWorld world : {TestWorld{}, TestWorld{.night = true}, TestWorld{.flat = true}, TestWorld{.flat = true, .night = true}}) {
                const GameData data = loadGame(game, extrasFor(game, world));
                CHECK(data.scenes.at(name).environment.environment == (world.flat ? "2D" : "3D"));
                CHECK(has(data.scenes.at(name), "red light") == world.night);
            }
        }
    });
    test("the open model is used without saving it", [&] {
        auto model = std::make_shared<Model>(loadModel(root / "base-models" / "player" / "AI_Block_Base_Model_2.txt", "base"));
        const GameData played = loadGame(sample, extrasFor(sample, {}, "player/new model", model));
        CHECK(playerOf(played.scenes.at(name)).model == model);
        const GameData changed = loadGame(sample, extrasFor(sample, {}, "enemy/AI_wendigo", model));
        const SceneData& scene = changed.scenes.at(name);
        CHECK(has(scene, "AI_wendigo to look at"));
        for (const auto& each : scene.objects) {
            if (each.name == "wendigo") CHECK(each.model == model);
        }
        const GameData shown = loadGame(sample, extrasFor(sample, {.flat = true}, "item/new model", model));
        CHECK(has(shown.scenes.at(name), "new model to look at"));
    });
    test("the test sound can be heard near its box, and its range is drawn", [&] {
        TestView view(sample, nullptr, [&] { return extrasFor(sample, {}); }, false);
        for (int i = 0; i < 3; ++i) view.update(0.02);
        const auto loudness = [&] {
            for (const auto& heard : view.audio().heard()) {
                if (heard.sound == testSound) return heard.loudness;
            }
            return -1.0;
        };
        CHECK(loudness() > 0.2 && loudness() < 0.5);
        Scene& scene = *view.kernel().get<World>().findScene(name);
        const std::size_t before = scene.objectCount();
        view.showRange(testSound);
        view.audio().setVolume(testSound, 4);
        view.update(0.02);
        CHECK(loudness() == 0);
        CHECK(scene.objectCount() == before + 1);
        view.showRange("");
        view.update(0.02);
        CHECK(scene.objectCount() == before);
    });
    test("a missing scene is a mistake, and an extra scene replaces one with its name", [&] {
        CHECK_FAILS((void)loadGame(sample, {.models = {}, .scenes = {}, .start = "nowhere"}), "nowhere");
        const GameData game = loadGame(sample, {.models = {}, .scenes = {{"tiles", "environment = 3D\n"}}, .start = "tiles"});
        CHECK(game.scenes.at("tiles").environment.environment == "3D");
    });
    test("up walks away from the camera, whichever way it looks", [&] {
        TestView view(sample, nullptr, [&] { return extrasFor(sample, {}); }, false);
        Kernel& kernel = view.kernel();
        const auto run = [&](int steps) { for (int i = 0; i < steps; ++i) view.update(1.0 / 30); };
        CHECK(view.project().currentScene() == name);
        run(5);
        Scene& scene = *kernel.get<World>().findScene(name);
        // The player starts in the middle, standing on the ground.
        ObjectId player = 0;
        for (ObjectId id = 1; id < 5000 && player == 0; ++id) {
            if (!scene.has(id)) continue;
            const Vec3 at = scene.placement(id).position;
            if (std::abs(at.x) < 0.01 && std::abs(at.z) < 0.01 && at.y > 0.5 && at.y < 3) player = id;
        }
        CHECK(player != 0);
        const auto walk = [&](const char* key) {
            const Vec3 before = scene.placement(player).position;
            kernel.messages().publish(KeyChanged{key, true});
            run(9);
            kernel.messages().publish(KeyChanged{key, false});
            run(3);
            const Vec3 after = scene.placement(player).position;
            return Vec3{after.x - before.x, 0, after.z - before.z};
        };
        const Vec3 back = walk("s");
        CHECK(back.z < -1 && std::abs(back.x) < 0.01);
        view.turnCamera(90, 0); // now it looks to the right
        run(1);
        const Vec3 right = walk("w");
        CHECK(right.x > 1 && std::abs(right.z) < 0.01);
        const Vec3 near_ = walk("d");
        CHECK(near_.z < -1 && std::abs(near_.x) < 0.01);
    });
    test("quitting in the settings ends it, and a scene can be viewed too", [&] {
        TestView view(sample, nullptr, [] { return GameExtras{.models = {}, .scenes = {}, .start = "tiles"}; }, false);
        CHECK(view.project().currentScene() == "tiles");
        view.zoomCamera(2);
        view.update(0.02);
        CHECK(!view.finished());
        const auto tap = [&](const char* key) {
            view.kernel().messages().publish(KeyChanged{key, true});
            view.kernel().messages().publish(KeyChanged{key, false});
            view.update(0.02);
        };
        tap("escape");
        CHECK(view.controls().isOpen() && !view.finished());
        tap("escape");
        CHECK(!view.controls().isOpen() && !view.finished());
        tap("escape");
        tap("down");
        tap("enter");
        CHECK(!view.controls().isOpen() && view.finished());
    });

    return failures == 0 ? 0 : 1;
}