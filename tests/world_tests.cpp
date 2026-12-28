// Made by AI
#include <cmath>
#include <limits>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "accursed/world/world_module.hpp"
#include "check.hpp"

using namespace accursed;

namespace {

// Starts a kernel with the World module and the given project environment.
struct Running {
    Kernel kernel;
    explicit Running(EnvironmentChoice choice) {
        kernel.add(std::make_unique<WorldModule>(std::move(choice)));
        kernel.start();
    }
    World& world() { return kernel.get<World>(); }
};

// A six-sided tile grid, the kind of sub-module a mod might add.
class HexTiles final : public Layout {
public:
    Vec3 snap(Vec3 position) const override {
        const double row = std::round(position.y / 0.75);
        const double shift = std::fmod(std::abs(row), 2.0) * 0.5;
        return {std::round(position.x - shift) + shift, row * 0.75, 0};
    }
};

} // namespace

int main() {
    test("each environment limits positions and turns in its own way", [] {
        Running engine({.environment = "3D"});
        const Placement asked{{3, 7, 40}, {10, 20, 30}};
        const auto result = [&](const char* environment) {
            Scene& scene = engine.world().createScene(environment, {.environment = environment});
            return scene.placement(scene.add(asked));
        };
        const auto flat = result("2D");
        CHECK((flat.position == Vec3{3, 7, 0}));
        CHECK((flat.turn == Turn{0, 0, 30}));
        const auto depth = result("2.5D");
        CHECK((depth.position == Vec3{3, 7, 16}));
        CHECK((depth.turn == Turn{0, 20, 0}));
        const auto full = result("3D");
        CHECK((full.position == asked.position));
        CHECK((full.turn == asked.turn));
    });

    test("2.5D uses the side view unless another style is picked", [] {
        Running engine({.environment = "2.5D"});
        CHECK(engine.world().createScene("a").environment().style->name == "side-view");
        Scene& angled = engine.world().createScene("b", {.style = "angled-view"});
        CHECK(angled.environment().style->thirdDirection == "height");
        const auto turned = angled.add(Placement{Vec3{}, Turn{10, 20, 30}});
        CHECK((angled.placement(turned).turn == Turn{0, 0, 30}));
        CHECK_FAILS(engine.world().createScene("c", {.environment = "3D", .style = "side-view"}), "has no styles");
    });

    test("a 3D project can contain a 2D scene", [] {
        Running engine({.environment = "3D", .layout = "tiles"});
        CHECK(engine.world().createScene("main").environment().names.layout == "tiles");
        Scene& minigame = engine.world().createScene("minigame", {.environment = "2D"});
        CHECK(minigame.environment().names.name == "2D");
        CHECK(engine.world().createScene("cave", {.environment = "3D"}).environment().names.layout == "tiles");
    });

    test("a mod can swap one sub-module or add an environment", [] {
        Running engine({.environment = "2D"});
        auto& catalog = engine.world().environments();
        catalog.layouts.add("hex", [] { return std::make_unique<HexTiles>(); });
        Scene& swapped = engine.world().createScene("swapped", {.layout = "hex"});
        CHECK((swapped.snap({0.4, 0.8, 0}) == Vec3{0.5, 0.75, 0}));
        CHECK(swapped.environment().names.lookup == "grid");

        catalog.addEnvironment({"Hex", "flat", "hex", "rectangles", "grid", "", "flat-camera", "flat-shapes"});
        CHECK(engine.world().createScene("added", {.environment = "Hex"}).environment().names.layout == "hex");
        CHECK_FAILS(catalog.addEnvironment({"Bad", "flat", "nope", "rectangles", "grid", "", "", ""}), "'nope'");
        CHECK_FAILS(engine.world().createScene("x", {.environment = "4D"}), "The choices are: 2.5D, 2D, 3D, Hex");
    });

    test("tiles and regions work on both sides of zero", [] {
        Running engine({.environment = "2.5D"});
        Scene& scene = engine.world().createScene("a");
        CHECK((scene.snap({-0.2, 1.9, 2.7}) == Vec3{-0.5, 1.5, 2}));
        CHECK((scene.regionOf(scene.add(Placement{Vec3{-1, 33, 2.5}, Turn{}})) == RegionId{-1, 1, 2}));
        Scene& solid = engine.world().createScene("b", {.environment = "3D"});
        CHECK((solid.regionOf(solid.add(Placement{Vec3{0, 31, -33}, Turn{}})) == RegionId{0, 0, -2}));
    });

    test("nearby searches match a full check of every object", [] {
        for (const std::string environment : {"2D", "2.5D", "3D"}) {
            Running engine({.environment = environment});
            Scene& scene = engine.world().createScene("a");
            std::mt19937 random(7);
            std::uniform_real_distribution<double> spread(-150, 150);
            std::uniform_int_distribution<int> choice(0, 9);
            const auto anywhere = [&] {
                // Some land on whole numbers or the same spot, where box edges are easy to get wrong.
                const int kind = choice(random);
                if (kind == 0) return Vec3{8, 8, 8};
                Vec3 p{spread(random), spread(random), spread(random) / 9};
                if (kind < 4) p = {std::round(p.x / 8) * 8, std::round(p.y / 8) * 8, std::round(p.z)};
                return p;
            };
            std::map<ObjectId, Vec3> expected;
            for (int step = 0; step < 6000; ++step) {
                const int action = choice(random);
                if (action < 5 || expected.empty()) {
                    const auto id = scene.add({anywhere(), {}});
                    expected[id] = scene.placement(id).position;
                } else {
                    auto target = expected.lower_bound(random() % (expected.rbegin()->first + 1));
                    if (target == expected.end()) target = expected.begin();
                    if (action < 8) {
                        scene.place(target->first, {anywhere(), {}});
                        target->second = scene.placement(target->first).position;
                    } else {
                        scene.remove(target->first);
                        expected.erase(target);
                    }
                }
                if (step % 20 != 0) continue;
                const Vec3 asked = anywhere();
                const Vec3 centre = scene.environment().space->limit(asked);
                const double radius = std::vector<double>{0, 1, 8, 60, 1000}.at(static_cast<std::size_t>(step / 20 % 5));
                std::vector<ObjectId> wanted;
                for (const auto& [id, p] : expected) {
                    const double x = p.x - centre.x, y = p.y - centre.y, z = p.z - centre.z;
                    if (x * x + y * y + z * z <= radius * radius) wanted.push_back(id);
                }
                CHECK(scene.nearby(asked, radius) == wanted);
            }
            CHECK(scene.objectCount() == expected.size());
        }
    });

    test("very distant objects work and impossible ones are refused", [] {
        for (const std::string environment : {"2D", "2.5D", "3D"}) {
            Running engine({.environment = environment});
            Scene& scene = engine.world().createScene("a");
            const auto near = scene.add({{1, 1, 1}, {}});
            const auto far = scene.add({{-1e9, 1e9, 0}, {}});
            CHECK((scene.nearby({-1e9, 1e9, 0}, 5) == std::vector{far}));
            CHECK((scene.nearby({0, 0, 0}, 5) == std::vector{near}));
            CHECK_FAILS(scene.add(Placement{Vec3{2e9, 0, 0}, Turn{}}), "too far away");
            CHECK_FAILS(scene.add(Placement{Vec3{std::numeric_limits<double>::quiet_NaN(), 0, 0}, Turn{}}), "not a number");
            CHECK_FAILS((void)scene.nearby(Vec3{}, -1), "radius");
            CHECK(scene.objectCount() == 2);
        }
    });

    test("scenes are announced and cleaned up", [] {
        Running engine({.environment = "2D"});
        std::string heard;
        const auto created = engine.kernel.messages().subscribe<SceneCreated>(
            [&](const SceneCreated& message) { heard += "+" + message.scene + ":" + message.environment; });
        const auto removed = engine.kernel.messages().subscribe<SceneRemoved>(
            [&](const SceneRemoved& message) { heard += "-" + message.scene; });
        Scene& scene = engine.world().createScene("a");
        CHECK_FAILS(engine.world().createScene("a"), "already a scene");
        engine.world().removeScene(scene.name());
        CHECK(heard == "+a:2D-a");
        CHECK(engine.world().findScene("a") == nullptr);
    });

    return failures == 0 ? 0 : 1;
}
