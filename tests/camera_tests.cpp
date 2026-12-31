// Made by AI
// The camera that players turn and zoom in 3D, up to first person.

#include <cmath>

#include "accursed/platform/platform.hpp"
#include "accursed/project/project.hpp"
#include "accursed/rendering/rendering.hpp"
#include "accursed/rigging/rigging.hpp"
#include "accursed/blocks/blocks.hpp"
#include "accursed/world/geometry.hpp"
#include "playing.hpp"

using namespace accursed;

namespace {

const std::string field = "environment = 3D\n[landscape]\nsurface = grass\nunder = stone\nhills = 0\ncaves = no\ndepth = 20\n[object hero]\nmodel = player/a\nposition = 0, 3, 0\ncontrols = player\n";
const std::string blocks = "title = Turning\nstart = field\n[block grass]\ncolor = green\n[block stone]\ncolor = gray\n";

struct Game {
    explicit Game(const std::string& scene = field, bool draws = false) {
        files.write("game.txt", blocks).write("scenes/field.txt", scene).write("models/player/a.txt", "[part body]\nsize = 0.5, 1.2, 0.3\nposition = 0, 0.6, 0\n[part head]\nsize = 0.4, 0.4, 0.4\nposition = 0, 1.4, 0\n");
        game = std::make_unique<Playing>(files.folder, std::function<void(Kernel&)>{}, draws);
        game->run(1.5);
    }
    TestFolder files;
    std::unique_ptr<Playing> game;

    Playing* operator->() { return game.get(); }
    Rendering& rendering() { return game->kernel.get<Rendering>(); }
    Input& input() { return game->kernel.get<Input>(); }
    void wheel(int steps) {
        for (int i = 0; i < std::abs(steps); ++i) game->kernel.messages().publish(MouseWheelTurned{steps > 0 ? 1.0 : -1.0});
        game->run(1);
    }
    void mouse(double x, double y) {
        game->kernel.messages().publish(MouseTurned{x, y});
        game->run(1.0 / 60);
    }
    void button(MouseButton which, bool down) {
        game->kernel.messages().publish(MouseButtonChanged{which, down, 100, 100});
        game->run(1.0 / 60);
    }
    Sight middle() {
        const WindowSize size = game->kernel.get<Platform>().windowSize();
        return rendering().sightAt(size.width / 2.0, size.height / 2.0);
    }
    double distance() { return rendering().orbit()->away; }
};

bool near(double a, double b, double most = 0.02) { return std::abs(a - b) <= most; }

} // namespace

int main() {
    test("the middle mouse button turns the camera", [] {
        Game game;
        const Sight before = game.middle();
        CHECK(near(before.direction.x, 0) && before.direction.z > 0);
        game.mouse(600, 0); // without the button nothing turns
        CHECK(near(game.middle().direction.x, 0));
        game.button(MouseButton::middle, true);
        game.mouse(600, 0); // 90 degrees
        CHECK(game.middle().direction.x > 0.8 && near(game.middle().direction.z, 0));
        CHECK(near(game.middle().direction.y, before.direction.y)); // as high as it was
        CHECK(game.input().pointer()->x == 100.5);                  // what is pointed at stays the same
        game.button(MouseButton::middle, false);
        game.mouse(600, 0);
        CHECK(game.middle().direction.x > 0.8);
        // Up walks away from the camera, whichever way it looks.
        const Vec3 from = game->at("hero");
        game->key("w", true);
        game->run(0.5);
        game->key("w", false);
        CHECK(game->at("hero").x > from.x + 1 && near(game->at("hero").z, from.z));
    });
    test("the wheel zooms, and past the closest is first person", [] {
        Game game;
        const double usual = game.distance();
        game.wheel(3);
        CHECK(game.distance() < usual * 0.7 && !game->project().firstPerson());
        game.wheel(-30);
        CHECK(near(game.distance(), 26, 0.1));
        game.wheel(16); // the closest it goes
        CHECK(!game->project().firstPerson() && near(game.distance(), 2, 0.1));
        game.wheel(1);
        CHECK(game->project().firstPerson() && game.distance() == 0);
        const Vec3 eye = game.middle().from, hero = game->at("hero");
        CHECK(std::abs(game.middle().direction.y) < 0.1); // straight ahead, and not at the ground
        CHECK(near(eye.x, hero.x) && near(eye.z, hero.z) && eye.y > hero.y + 0.3);
        game.wheel(2);
        CHECK(game->project().firstPerson());
        game.wheel(-1);
        CHECK(!game->project().firstPerson() && near(game.distance(), 2, 0.1));
    });
    test("in first person the mouse looks around, and everything is aimed with the middle", [] {
        Game game;
        game.wheel(20);
        CHECK(game->project().firstPerson());
        game.mouse(-600, 0);
        CHECK(game.middle().direction.x < -0.8);
        game.mouse(0, 100000); // no further than nearly straight down
        CHECK(game.middle().direction.y < -0.99);
        game.mouse(0, -100000);
        CHECK(game.middle().direction.y > 0.99);
        game->run(1);
        const Facing facing = game->kernel.get<Rigging>().facing("field", game->project().player());
        CHECK(near(std::remainder(facing.across - 90, 360), 0, 1) && std::remainder(facing.up, 360) > 60); // others see it
        const WindowSize size = game->kernel.get<Platform>().windowSize();
        game->kernel.messages().publish(MouseMoved{3, 3});
        game->run(0.1);
        CHECK(game.input().pointer()->x == size.width / 2.0 && game.input().pointer()->y == size.height / 2.0);
        // Digs the block under the middle, wherever the button says that the mouse is.
        game.mouse(0, 100000);
        const Blocks& all = game->kernel.get<Blocks>();
        const Vec3 at = game->at("hero");
        const BlockGrid& grid = *all.find("field");
        const auto hit = firstBlock(grid, game.middle().from, game.middle().direction, 5);
        CHECK(hit && near(hit->block.x, at.x, 1) && grid.at(hit->block) != air);
        game.button(MouseButton::left, true);
        game.button(MouseButton::left, false);
        CHECK(grid.at(hit->block) == air);
    });
    test("the reticle warns of who is hostile, and gets a box when they are close enough to hit", [] {
        const auto someone = [](const std::string& name, const std::string& more) { return "[object " + name + "]\nmodel = player/a\ncontrols = npc\nposition = 0, 3, -60\nspeed = 0.01\nwhen hit = say hit\n" + more; };
        Game game(field + someone("wolf", "chases = 1\n") + someone("deer", "") + someone("guard", "chases = 1\nchases when = 1 = 2\n"), true);
        const auto redAt = [&](int away) { // from the middle, straight up
            const Image image = game.rendering().capture();
            const auto* pixel = &image.pixels[static_cast<std::size_t>((image.height / 2 - away) * image.width + image.width / 2) * 4];
            return pixel[0] == 255 && pixel[1] == 60 && pixel[2] == 48;
        };
        const auto before = [&](const std::string& name, double meters) {
            for (const std::string one : {"wolf", "deer", "guard"}) {
                Placement at;
                const Sight sight = game.middle();
                at.position = one == name ? geometry::plus(sight.from, geometry::times(sight.direction, meters)) : Vec3{0, 3, -60};
                game->scene().place(game->project().find(one)->id, at);
            }
            game->run(1.0 / 30);
        };
        constexpr int cross = 6, box = 15;
        game.wheel(20);
        game.mouse(0, -100);
        CHECK(!redAt(cross) && !redAt(box));
        before("wolf", 9);
        CHECK(redAt(cross) && !redAt(box));
        before("wolf", 2);
        CHECK(redAt(cross) && redAt(box));
        before("deer", 2);
        CHECK(!redAt(cross) && !redAt(box));
        before("guard", 2); // not angry now
        CHECK(!redAt(cross) && !redAt(box));
    });
    test("menus get the mouse back", [] {
        Game game;
        game.wheel(20);
        game.input().onlyPresses(true);
        const Sight before = game.middle();
        game.mouse(300, 0);
        CHECK(near(game.middle().direction.x, before.direction.x));
        game->kernel.messages().publish(MouseMoved{3, 3});
        CHECK(game.input().pointer()->x == 3.5);
        game.input().onlyPresses(false);
        game.mouse(300, 0);
        CHECK(!near(game.middle().direction.x, before.direction.x));
        CHECK(game->project().firstPerson());
    });
    test("keys and sticks turn it too", [] {
        Game game;
        game.input().setKeys("look right", {"l"});
        game->key("l", true);
        game->run(0.5);
        CHECK(near(game.middle().direction.x, 0)); // this moves the pointer
        game->key("l", false);
        game.wheel(20);
        game->key("l", true);
        game->run(0.5);
        game->key("l", false);
        CHECK(game.middle().direction.x > 0.8); // 75 degrees
    });
    test("a scene can keep its own camera", [] {
        Game still("camera turns = no\n" + field);
        const double usual = still.distance();
        still.wheel(20);
        CHECK(!still->project().cameraTurns() && !still->project().firstPerson() && still.distance() == usual);
        Game flat(flatScene);
        flat.wheel(20);
        CHECK(!flat->project().cameraTurns() && !flat.rendering().orbit());
    });
    return failures == 0 ? 0 : 1;
}
