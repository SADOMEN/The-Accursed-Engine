// Made by AI
#include <algorithm>
#include <cmath>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "accursed/kernel/kernel.hpp"
#include "accursed/physics/physics.hpp"
#include "accursed/world/world_module.hpp"
#include "check.hpp"

using namespace accursed;

namespace {

struct Running {
    Kernel kernel;
    explicit Running(EnvironmentChoice choice) {
        kernel.add(std::make_unique<WorldModule>(std::move(choice)));
        kernel.add(makePhysics());
        kernel.start();
        kernel.get<World>().createScene("a");
    }
    Scene& scene() { return *kernel.get<World>().findScene("a"); }
    Physics& physics() { return kernel.get<Physics>(); }
    ObjectId add(Vec3 position, const Body& body) {
        const auto id = scene().add(Placement{position, Turn{}});
        physics().setBody("a", id, body);
        return id;
    }
    Vec3 at(ObjectId id) { return scene().placement(id).position; }
    void run(double seconds) {
        for (int i = 0; i < static_cast<int>(std::lround(seconds * 60)); ++i) kernel.update(1.0 / 60);
    }
};

bool close(double a, double b) { return std::abs(a - b) < 0.01; }

const Body mover{.kind = BodyKind::moving};

} // namespace

int main() {
    test("things fall and land in every environment", [] {
        for (const char* environment : {"2D", "2.5D", "3D"}) {
            Running engine({.environment = environment});
            engine.add({0, 0, 3}, {.size = {10, 1, 4}});
            const auto id = engine.add({0, 5, 3}, mover);
            engine.run(0.2);
            CHECK(engine.at(id).y < 5 && !engine.physics().onGround("a", id));
            engine.run(2);
            CHECK(close(engine.at(id).y, 1));
            CHECK(engine.physics().onGround("a", id));
            CHECK(engine.physics().body("a", id).velocity.y == 0);
        }
    });

    test("bodies that pass walk through each other, and still touch", [] {
        for (const bool passes : {true, false}) {
            Running engine({.environment = "3D"});
            int touched = 0;
            const auto listening = engine.kernel.messages().subscribe<Touched>([&](const Touched&) { ++touched; });
            Body body{.kind = BodyKind::moving, .gravity = 0, .passes = true};
            const auto still = engine.add({3, 5, 0}, body);
            body.velocity.x = 6;
            body.passes = passes;
            const auto walker = engine.add({0, 5, 0}, body);
            engine.run(1);
            CHECK(touched == 1 && close(engine.at(walker).x, 6) == passes && close(engine.at(still).x, 3) == passes);
        }
    });

    test("solid things can be looked for", [] {
        Running engine({.environment = "3D"});
        CHECK(!engine.physics().solidIn("a", {-1, -1, -1}, {1, 1, 1}));
        engine.add({0, 0, 0}, {.size = {40, 1, 40}});
        engine.add({0, 3, 0}, mover);
        CHECK(engine.physics().solidIn("a", {18, -1, 18}, {19, 0, 19}) && !engine.physics().solidIn("a", {18, 0.5, 18}, {19, 2, 19}));
        CHECK(!engine.physics().solidIn("a", {-0.2, 2.8, -0.2}, {0.2, 3.2, 0.2})); // that one moves
    });

    test("the angled view falls along height and lands on the ground", [] {
        Running engine({.environment = "2.5D", .style = "angled-view"});
        const auto id = engine.add({0, 5, 8}, mover);
        engine.run(2);
        CHECK(engine.at(id).z == 0 && engine.at(id).y == 5);
        CHECK(engine.physics().onGround("a", id));
    });

    test("depth matters in 2.5D but not in 2D", [] {
        for (const bool flat : {true, false}) {
            Running engine({.environment = flat ? "2D" : "2.5D"});
            engine.add({0, 0, 10}, {});
            const auto id = engine.add({0, 5, 2}, mover);
            engine.run(1);
            CHECK((engine.at(id).y > 0) == flat);
        }
    });

    test("fast bodies do not skip through thin walls", [] {
        Running engine({.environment = "3D"});
        engine.add({5, 0, 0}, {.size = {0.01, 4, 4}});
        const auto id = engine.add({0, 0, 0}, {.kind = BodyKind::moving, .velocity = {200, 0, 0}, .gravity = 0});
        engine.run(1);
        CHECK(close(engine.at(id).x, 5 - 0.505));
    });

    test("sliding over a floor of tiles does not catch on the seams", [] {
        Running engine({.environment = "2D"});
        for (int x = -2; x <= 40; ++x) engine.add({x + 0.1, 0.3, 0}, {});
        const auto id = engine.add({0, 1.3, 0}, {.kind = BodyKind::moving, .friction = 0});
        engine.physics().setVelocity("a", id, {6, 0, 0});
        engine.run(5);
        CHECK(std::abs(engine.at(id).x - 30) < 0.1);
        CHECK(close(engine.at(id).y, 1.3));
    });

    test("a body that climbs walks up low steps, and not up high ones", [] {
        for (const char* environment : {"2D", "2.5D", "3D"}) {
            for (const double climbs : {0.0, 0.5}) {
                Running engine({.environment = environment});
                engine.add({0, 0, 0}, {.size = {30, 1, 4}});
                engine.add({4, 0.75, 0}, {.size = {4, 0.5, 4}}); // its left side is at 2
                engine.add({5, 1.25, 0}, {.size = {2, 0.5, 4}}); // at 4
                engine.add({8, 1, 0}, {.size = {1, 5, 4}});       // a wall at 7.5
                Body walker = mover;
                walker.climbs = climbs;
                const auto id = engine.add({0, 1, 0}, walker);
                engine.run(0.2);
                double highest = 0;
                for (int i = 0; i < 240; ++i) {
                    engine.physics().setVelocity("a", id, {3, engine.physics().body("a", id).velocity.y, 0});
                    engine.run(1.0 / 60);
                    highest = std::max(highest, engine.at(id).y);
                }
                CHECK(climbs > 0 ? close(highest, 2) && close(engine.at(id).x, 7) : close(engine.at(id).x, 1.5) && close(highest, 1));
            }
        }
    });

    test("friction stops a slide and bounce sends things back up", [] {
        Running engine({.environment = "2D"});
        engine.add({0, 0, 0}, {.size = {100, 1, 1}});
        const auto slider = engine.add({0, 1, 0}, {.kind = BodyKind::moving, .velocity = {5, 0, 0}});
        const auto ball = engine.add({20, 5, 0}, {.kind = BodyKind::moving, .bounce = 0.8});
        double highest = 0;
        bool landed = false;
        for (int i = 0; i < 90; ++i) {
            engine.run(1.0 / 60);
            landed = landed || engine.physics().body("a", ball).velocity.y > 0;
            if (landed) highest = std::max(highest, engine.at(ball).y);
        }
        CHECK(engine.physics().body("a", slider).velocity.x == 0);
        CHECK(engine.at(slider).x > 1 && engine.at(slider).x < 1.6);
        CHECK(highest > 3 && highest < 4); // 0.8 of the speed is 0.64 of the height
        engine.run(10);
        CHECK(close(engine.at(ball).y, 1));
    });

    test("a pushed crate moves, stacks stay up and nothing overlaps", [] {
        Running engine({.environment = "3D"});
        engine.add({0, 0, 0}, {.size = {40, 1, 40}});
        const auto pusher = engine.add({0, 1, 0}, mover);
        const auto crate = engine.add({2, 1, 0}, mover);
        for (int i = 0; i < 60; ++i) {
            engine.physics().setVelocity("a", pusher, {4, 0, 0});
            engine.run(1.0 / 60);
        }
        CHECK(engine.at(crate).x > 3);
        CHECK(engine.at(crate).x - engine.at(pusher).x > 0.999);

        std::vector<ObjectId> stack;
        for (int i = 0; i < 5; ++i) stack.push_back(engine.add({-8, 1.5 + i * 1.5, 0}, mover));
        engine.run(4);
        for (std::size_t i = 0; i < stack.size(); ++i) CHECK(close(engine.at(stack[i]).y, 1.0 + static_cast<double>(i)));
    });

    test("a crowd of falling boxes never ends up overlapping", [] {
        for (const char* environment : {"2D", "3D"}) {
            Running engine({.environment = environment});
            engine.add({0, 0, 0}, {.size = {60, 1, 60}});
            std::mt19937 random(3);
            std::uniform_real_distribution<double> speed(-8, 8);
            std::vector<ObjectId> crowd;
            for (int i = 0; i < 40; ++i) {
                crowd.push_back(engine.add({(i % 5) * 1.5, 2 + (i / 5) * 1.5, 0},
                                           {.kind = BodyKind::moving, .velocity = {speed(random), 0, speed(random)}, .bounce = 0.4}));
            }
            engine.run(6);
            const bool flat = std::string(environment) == "2D";
            for (std::size_t i = 0; i < crowd.size(); ++i) {
                CHECK(engine.at(crowd[i]).y > 0.999);
                for (std::size_t j = 0; j < i; ++j) {
                    const Vec3 a = engine.at(crowd[i]), b = engine.at(crowd[j]);
                    const bool apart = std::abs(a.x - b.x) > 0.999 || std::abs(a.y - b.y) > 0.999 ||
                                       (!flat && std::abs(a.z - b.z) > 0.999);
                    CHECK(apart);
                }
            }
        }
    });

    test("touching is reported once, and sensors do not block", [] {
        Running engine({.environment = "2D"});
        const auto floor = engine.add({0, 0, 0}, {.size = {10, 1, 1}});
        const auto coin = engine.add({0, 3, 0}, {.kind = BodyKind::sensor});
        const auto faller = engine.add({0, 6, 0}, mover);
        std::string heard;
        const auto name = [&](ObjectId id) { return id == floor ? "floor" : id == coin ? "coin" : id == faller ? "faller" : "?"; };
        const auto touched = engine.kernel.messages().subscribe<Touched>(
            [&](const Touched& m) { heard += std::string("+") + name(m.first) + "/" + name(m.second) + " "; });
        const auto parted = engine.kernel.messages().subscribe<Parted>(
            [&](const Parted& m) { heard += std::string("-") + name(m.first) + "/" + name(m.second) + " "; });
        engine.run(3);
        CHECK(heard == "+coin/faller -coin/faller +floor/faller " || heard == "+coin/faller +floor/faller -coin/faller ");
        CHECK(close(engine.at(faller).y, 1));
        engine.scene().remove(floor);
        engine.run(0.5);
        CHECK(heard.ends_with("-floor/faller "));
        CHECK(engine.at(faller).y < 0);
    });

    test("the result is the same however long each frame takes", [] {
        const auto play = [](double frame) {
            Running engine({.environment = "2D"});
            engine.add({0, 0, 0}, {.size = {50, 1, 1}});
            const auto id = engine.add({0, 9, 0}, {.kind = BodyKind::moving, .velocity = {3, 0, 0}, .bounce = 0.5});
            for (int i = 0; i < static_cast<int>(std::lround(2 / frame)); ++i) engine.kernel.update(frame);
            engine.kernel.update(1e-9); // finish a step held back by rounding
            return engine.at(id);
        };
        const Vec3 smooth = play(1.0 / 120), slow = play(1.0 / 8);
        CHECK(std::abs(smooth.x - slow.x) < 0.05 && std::abs(smooth.y - slow.y) < 0.2);
    });

    test("pausing, changing gravity and mistakes are handled", [] {
        Running engine({.environment = "3D"});
        const auto id = engine.add({0, 5, 0}, mover);
        engine.physics().setPaused("a", true);
        engine.run(1);
        CHECK(engine.at(id).y == 5);
        engine.physics().setPaused("a", false);
        engine.physics().setGravity("a", {0, 10, 0});
        engine.run(1);
        CHECK(engine.at(id).y > 8);
        CHECK_FAILS(engine.physics().setBody("a", 999, {}), "no object 999");
        CHECK_FAILS(engine.physics().setBody("a", id, {.size = {1, 0, 1}}), "more than zero");
        CHECK_FAILS(engine.physics().setBody("b", id, {}), "no scene named 'b'");
        CHECK_FAILS((void)engine.physics().onGround("a", 999), "has no body");
        engine.kernel.get<World>().removeScene("a");
        engine.run(0.1);
        CHECK_FAILS((void)engine.physics().body("a", id), "has no body");
    });

    test("only looking at what is near gives the same answers as looking at everything", [] {
        Running engine({.environment = "3D"});
        std::minstd_rand random(5);
        const auto between = [&](double a, double b) { return std::uniform_real_distribution<double>(a, b)(random); };
        std::vector<std::pair<ObjectId, Body>> all;
        const auto add = [&](Vec3 at, const Body& body) { all.push_back({engine.add(at, body), body}); };
        add({0, -10, 0}, {.size = {300, 1, 300}}); // in far more cells than the others
        for (int i = 0; i < 300; ++i) {
            add({between(-20, 20), between(-9, 20), between(-20, 20)}, {.kind = i % 3 == 0 ? BodyKind::moving : i % 3 == 1 ? BodyKind::still : BodyKind::sensor, .size = {between(0.2, 5), between(0.2, 5), between(0.2, 5)}});
        }
        const auto compare = [&] {
            for (int i = 0; i < 200; ++i) {
                const Vec3 low{between(-25, 20), between(-12, 20), between(-25, 20)}, high{low.x + between(0.1, 9), low.y + between(0.1, 9), low.z + between(0.1, 9)};
                std::vector<ObjectId> inside;
                bool solid = false;
                for (const auto& [id, body] : all) {
                    if (!engine.scene().has(id)) continue;
                    const Vec3 at = engine.at(id);
                    const auto meets = [](double a, double b, double middle, double size) { return a < middle + size / 2 - 1e-4 && b > middle - size / 2 + 1e-4; };
                    if (!meets(low.x, high.x, at.x, body.size.x) || !meets(low.y, high.y, at.y, body.size.y) || !meets(low.z, high.z, at.z, body.size.z)) continue;
                    inside.push_back(id);
                    solid = solid || body.kind == BodyKind::still;
                }
                CHECK(engine.physics().bodiesIn("a", low, high) == inside);
                CHECK(engine.physics().solidIn("a", low, high) == solid);
            }
        };
        compare();
        engine.run(0.5);
        compare();
        // Moved and taken away by something else than physics, and asked about at once.
        for (std::size_t i = 1; i < all.size(); i += 4) engine.scene().place(all[i].first, {{between(-20, 20), between(-9, 20), between(-20, 20)}, {}});
        for (std::size_t i = 2; i < all.size(); i += 5) engine.scene().remove(all[i].first);
        compare();
        engine.run(0.5);
        compare();
        // A body that is taken away right before an update too short to move anything.
        const auto last = engine.add({0, 50, 0}, mover);
        engine.run(0.1);
        engine.physics().removeBody("a", last);
        engine.kernel.update(0.0001);
        engine.run(0.1);
        CHECK(engine.at(last).y > 45);
    });

    test("a thousand crates come to rest on a large floor", [] {
        Running engine({.environment = "3D"});
        engine.add({0, -0.5, 0}, {.size = {200, 1, 200}});
        std::vector<ObjectId> crates;
        for (int i = 0; i < 1000; ++i) crates.push_back(engine.add({i % 25 * 1.5 - 18, 0.6 + i / 625 * 1.2, i / 25 % 25 * 1.5 - 18}, mover));
        engine.run(2);
        bool rest = true;
        for (std::size_t i = 0; i < crates.size(); ++i) rest = rest && close(engine.at(crates[i]).y, i < 625 ? 0.5 : 1.5) && engine.physics().onGround("a", crates[i]);
        CHECK(rest);
    });

    test("a mod can add rules for its own environment", [] {
        Running engine({.environment = "2D"});
        auto& world = engine.kernel.get<World>();
        world.environments().addEnvironment({"Space", "full", "free", "cubes", "tree", "", "perspective-camera", "no-gravity"});
        world.createScene("space", {.environment = "Space"});
        const auto id = world.findScene("space")->add(Placement{Vec3{0, 5, 0}, Turn{}});
        CHECK_FAILS(engine.physics().setBody("space", id, mover), "'no-gravity', which have not been added");
        engine.physics().addRules("no-gravity", [](const Environment&) { return PhysicsRules{.gravity = {0, 0, 0}}; });
        engine.physics().setBody("space", id, mover);
        engine.run(1);
        CHECK(world.findScene("space")->placement(id).position.y == 5);
    });

    return failures == 0 ? 0 : 1;
}
