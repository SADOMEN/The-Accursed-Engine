// Made by AI
// Turning blocks, turning players and NPCs, joints and animations.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <set>
#include <string>

#include "accursed/animation/animation.hpp"
#include "accursed/blocks/blocks.hpp"
#include "accursed/editor/model_editor.hpp"
#include "accursed/ai/ai.hpp"
#include "accursed/commands/commands.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/platform/platform.hpp"
#include "accursed/project/joints.hpp"
#include "accursed/project/project.hpp"
#include "accursed/rigging/rigging.hpp"
#include "accursed/world/world_module.hpp"
#include "check.hpp"

using namespace accursed;
using namespace accursed::geometry;
namespace fs = std::filesystem;

namespace {

fs::path root;

bool close(const Vec3& a, const Vec3& b, double off = 1e-6) { return std::abs(a.x - b.x) < off && std::abs(a.y - b.y) < off && std::abs(a.z - b.z) < off; }
bool close(double a, double b, double off = 1e-6) { return std::abs(a - b) < off; }

Facing way(double across, double up = 0, double lean = 0, bool wholeBody = false) {
    Facing facing;
    facing.across = across;
    facing.up = up;
    facing.lean = lean;
    facing.wholeBody = wholeBody;
    return facing;
}

Model base(const std::string& name) { return loadModel(root / "base-models" / (name + ".txt"), name); }
const ModelPart& partOf(const Model& model, const std::string& name) {
    for (const auto& part : model.parts) {
        if (part.name == name) return part;
    }
    throw std::runtime_error("no part " + name);
}

// A game in a temporary folder that is removed afterwards.
// A window waits for the screen with each picture, so only tests that look at pictures draw them.
class NoPictures final : public GraphicsBackend {
public:
    void start(void*) override {}
    Image draw(const Frame&, bool) override { return {}; }
};

struct Game {
    bool draws = false;
    fs::path folder;
    std::unique_ptr<Kernel> kernel;
    explicit Game(const std::string& scene, const std::string& top = "") {
        static int number = 0;
        folder = fs::temp_directory_path() / ("accursed-rig-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + "-" + std::to_string(++number));
        fs::create_directories(folder / "scenes");
        fs::create_directories(folder / "models");
        fs::create_directories(folder / "animations");
        fs::copy_file(root / "base-models/player/AI_Block_Base_Model_6.txt", folder / "models/six.txt");
        std::ofstream(folder / "game.txt") << "title = x\n" << top;
        std::ofstream(folder / "scenes/a.txt") << scene;
    }
    ~Game() {
        kernel.reset();
        std::error_code ignored;
        fs::remove_all(folder, ignored);
    }
    Game(const Game&) = delete;
    Game& operator=(const Game&) = delete;
    Game& start() {
        kernel = std::make_unique<Kernel>();
        kernel->add(makePlatform({.width = 320, .height = 240, .visible = false}));
        kernel->add(std::make_unique<WorldModule>(EnvironmentChoice{.environment = "3D"}));
        kernel->add(makePhysics());
        kernel->add(draws ? makeRendering() : makeRendering([] { return std::make_unique<NoPictures>(); }));
        kernel->add(makeBlocks());
        kernel->add(makeRigging());
        kernel->add(makeAnimation());
        kernel->add(makeAudio("silent"));
        kernel->add(makeInput());
        kernel->add(makeAi());
        kernel->add(makeAssets());
        kernel->add(makeCommands());
        kernel->add(makeGameParts());
        kernel->add(makeProject(folder));
        kernel->start();
        return *this;
    }
    void run(double seconds) {
        for (int i = 0; i < static_cast<int>(std::lround(seconds * 60)); ++i) kernel->update(1.0 / 60);
    }
    void key(const std::string& name, bool down) { kernel->messages().publish(KeyChanged{name, down}); }
    Facing facing(ObjectId id) { return kernel->get<Rigging>().facing("a", id); }
    std::string playing(ObjectId id) { return kernel->get<Animation>().playing("a", id); }
};

const std::string ground = "[object floor]\nposition = 0, -1\nsize = 60, 1, 60\nbody = still\n";

} // namespace

int main(int count, char** arguments) {
    if (count != 2) return 2;
    root = arguments[1];

    test("blocks turn in 24 ways, around any direction", [] {
        std::set<std::string> seen;
        for (std::uint8_t i = 0; i < BlockTurn::ways; ++i) {
            const BlockTurn turn{i};
            const Turn degrees = degreesOf(turn);
            CHECK(blockTurn(degrees) == turn);
            const Rotation& r = rotationOf(turn);
            CHECK(close(cross(r.x, r.y), r.z)); // never a mirror image
            seen.insert(std::to_string(turnedSide(1, turn)) + std::to_string(turnedSide(3, turn)));
            for (int side = 0; side < 6; ++side) CHECK(sideBefore(turnedSide(side, turn), turn) == side && turnedSide(side ^ 1, turn) == (turnedSide(side, turn) ^ 1));
            CHECK(after(turn, BlockTurn{}) == turn && after(BlockTurn{}, turn) == turn);
        }
        CHECK(seen.size() == 24 && BlockTurn{} == blockTurn(Turn{}));
        CHECK(blockTurn(Turn{0, 360, 0}) == BlockTurn{} && blockTurn(Turn{3, 91, -2}) == blockTurn(Turn{0, 90, 0}));
        // First around, and then forwards, in the directions of the world.
        const BlockTurn both = after(blockTurn(Turn{0, 90, 0}), blockTurn(Turn{90, 0, 0}));
        CHECK(close(apply(rotationOf(both), {1, 2, 3}), apply(rotation(Turn{90, 0, 0}), apply(rotation(Turn{0, 90, 0}), {1, 2, 3}))));
        CHECK(close(turned({0, 0.5, 0}, both), {0, 0.5, 0}) && close(turnedSize({1, 0.5, 0.25}, blockTurn(Turn{0, 0, 90})), {0.5, 1, 0.25}));
    });

    test("a turned block looks, blocks and shines the way it is turned", [] {
        auto kinds = std::make_shared<BlockKinds>();
        BlockKind slab = plainBlock("slab", {1, 0, 0});
        slab.parts[0].position.y = 0.25;
        slab.parts[0].size.y = 0.5;
        slab.glow.push_back(Light{.position = {0, 0.51, 0}, .towards = Vec3{0, 1, 0}});
        kinds->add(slab);
        kinds->add(plainBlock("full", {1, 1, 1}));
        kinds->add(turned(slab, blockTurn(Turn{0, 0, 180})));
        LandscapeSettings settings;
        settings.shape = "level";
        settings.ground = -50;
        for (std::uint8_t i = 0; i < BlockTurn::ways; ++i) {
            const BlockTurn turn{i};
            BlockGrid grid(kinds, makeLandscape(settings), false);
            const BlockPlace at{5, 5, 5};
            grid.set(at, 1, turn);
            CHECK(grid.turnAt(at) == turn && grid.at(at) == 1);
            const auto mesh = grid.chunkMesh({0, 0, 0}, false);
            CHECK(mesh->faces.size() == 6);
            Vec3 low{99, 99, 99}, high{-99, -99, -99};
            for (const auto& p : mesh->points) {
                const Vec3 place = plus(times(p, chunkSize), grid.chunkMiddle({0, 0, 0}));
                for (int d = 0; d < 3; ++d) part(low, d) = std::min(part(low, d), part(place, d)), part(high, d) = std::max(part(high, d), part(place, d));
            }
            // The full side was at the bottom.
            const int bottom = turnedSide(2, turn), d = bottom / 2;
            const double middle = 5 + (d == 1 ? 0.5 : 0), out = bottom % 2 == 0 ? -1 : 1;
            CHECK(close(minus(high, low), turnedSize({1, 0.5, 1}, turn)));
            CHECK(close(part(bottom % 2 == 0 ? low : high, d), middle + out * 0.5));
            for (int side = 0; side < 6; ++side) CHECK(kinds->covers(1, side, turn) == (side == bottom));
            // It shines away from its bottom, unless something is in the way there.
            auto lights = grid.chunkLights({0, 0, 0});
            CHECK(lights.size() == 1 && close(part(*lights[0].towards, d), -out));
            BlockPlace next = at;
            *std::array<int*, 3>{&next.x, &next.y, &next.z}[static_cast<std::size_t>(d)] += static_cast<int>(out);
            grid.set(next, 2);
            CHECK(grid.chunkMesh({0, 0, 0}, false)->faces.size() == 5 + 5); // neither side between them is drawn
        }
        // Taking it away forgets how it was turned.
        BlockGrid grid(kinds, makeLandscape(settings), false);
        grid.set({1, 1, 1}, 1, BlockTurn{5});
        grid.set({1, 1, 1}, air);
        grid.set({1, 1, 1}, 2);
        CHECK(grid.turnAt({1, 1, 1}) == BlockTurn{});
        CHECK(kinds->covers(3, 3) && !kinds->covers(3, 2) && close(kinds->boxes(3)[0].middle, {0, 0.75, 0}));
    });

    test("players and NPCs face any way in steps of 1.5 degrees, but never past straight up or down", [] {
        const auto up = [](double degrees) { return allowed(way(0, degrees)).up; };
        CHECK(up(0) == 0 && up(45) == 45 && up(90) == 90 && up(91) == 90 && up(120) == 90 && up(179) == 90);
        CHECK(up(270) == -90 && up(269) == -90 && up(200) == -90 && up(315) == -45 && up(-90) == -90 && up(-100) == -90 && up(360) == 0);
        CHECK(canLook(90) && canLook(270) && canLook(-90) && canLook(359) && !canLook(91) && !canLook(269) && !canLook(180));
        CHECK(allowed(way(10)).across == 10.5 && allowed(way(-1.5)).across == 358.5 && allowed(way(0, 0, 361)).lean == 1.5);
        // The short way around, one step at a time, and up and down never over the top.
        Facing now = way(351, -90, 0);
        const Facing wanted = way(9, 90, 270);
        int steps = 0;
        for (; now != wanted && steps < 1000; ++steps) {
            const Facing next = closer(now, wanted, facingStep);
            for (const auto& [a, b] : {std::pair{now.across, next.across}, {now.up, next.up}, {now.lean, next.lean}}) {
                const double moved = std::abs(std::remainder(a - b, 360));
                CHECK(close(moved, 0) || close(moved, 1.5));
                CHECK(close(std::remainder(b, 1.5), 0));
            }
            CHECK(next.up >= now.up && next.up <= 90);
            now = next;
        }
        CHECK(steps == 120);
        CHECK(close(towards({1, 0, 0}).across, -90) && close(towards({0, 0, -5}).across, 0) && close(towards({0, 3, 0}, way(30)).up, 90));
        CHECK(towards({0, 3, 0}, way(30)).across == 30 && close(towards({0, -1, -1}).up, -45));
    });

    test("joints are found from the names, for every base model", [] {
        for (const char* folder : {"player", "enemy"}) {
            for (const auto& name : modelNames(root / "base-models" / folder)) {
                const Model model = withJoints(base(std::string(folder) + "/" + name));
                int roots = 0;
                for (std::size_t i = 0; i < model.parts.size(); ++i) {
                    CHECK(model.parts[i].joint.has_value());
                    roots += parentOf(model, i) < 0;
                    const Bounds box = boundsOf(Model{"", {model.parts[i]}});
                    const Vec3 at = jointOf(model.parts[i]);
                    for (int d = 0; d < 3; ++d) CHECK(part(at, d) >= part(box.low, d) - 1e-9 && part(at, d) <= part(box.high, d) + 1e-9);
                }
                CHECK(roots == 1 && problemOf(rigOf(model, {})).empty());
            }
        }
        const Model six = withJoints(base("player/AI_Block_Base_Model_6"));
        CHECK(close(jointOf(partOf(six, "left arm")), {-0.375, 1.375, 0}) && partOf(six, "left arm").attachedTo == "torso");
        CHECK(close(jointOf(partOf(six, "head")), {0, 1.5, 0}) && close(jointOf(partOf(six, "right leg")), {0.125, 0.625, 0}));
        const Model many = withJoints(base("player/AI_Block_Base_Model_14"));
        CHECK(partOf(many, "left hand").attachedTo == "left lower arm" && partOf(many, "left lower arm").attachedTo == "left upper arm");
        CHECK(partOf(many, "right foot").attachedTo == "right lower leg" && close(jointOf(partOf(many, "right foot")), {0.125, 0.125, 0}));
        Model hat = base("player/AI_Block_Base_Model_6");
        hat.parts.push_back({.name = "hat", .position = {0, 2.1, 0}, .size = {0.6, 0.2, 0.6}});
        CHECK(partOf(withJoints(hat), "hat").attachedTo == "head");
    });

    test("a rig moves the pieces around their joints, and children go along", [] {
        const Model model = base("player/AI_Block_Base_Model_14");
        const Rig rig = rigOf(model, {});
        const auto at = [&](const std::string& name) { return *rig.find(name); };
        // Nothing moves without a pose.
        const Posed still = posed(rig, {});
        CHECK(still.parts.size() == model.parts.size());
        const Pose pose{{"left upper arm", {{90, 0, 0}, {}}}, {"left lower arm", {{90, 0, 0}, {}}}};
        const auto places = placesOf(rig, pose);
        // The upper arm points forwards, and the elbow bends the rest up.
        const Vec3 upper = places[at("left upper arm")].of(partOf(model, "left upper arm").position);
        const Vec3 hand = places[at("left hand")].of(partOf(model, "left hand").position);
        CHECK(close(upper, {-0.375, 1.375, -0.03125}) && hand.y > 1.6 && hand.z < -0.15);
        CHECK(close(places[at("right hand")].of({1, 2, 3}), {1, 2, 3}));
        // Looking up only turns the head, and leaning turns everything.
        const auto up = placesOf(rig, {}, way(0, 90));
        CHECK(close(apply(up[*rig.head()].turn, {0, 0, -1}), {0, 1, 0}) && close(up[*rig.find("torso")].of({1, 2, 3}), {1, 2, 3}));
        CHECK(close(up[*rig.head()].of({0, 1.5, 0}), {0, 1.5, 0}));
        const auto whole = placesOf(rig, {}, way(0, 270, 0, true));
        CHECK(close(apply(whole[*rig.find("torso")].turn, {0, 0, -1}), {0, -1, 0}));
        const auto around = placesOf(rig, {}, way(270, 0, 90));
        CHECK(close(apply(around[*rig.find("torso")].turn, {0, 0, -1}), {1, 0, 0}) && close(around[*rig.find("torso")].of({0, 1, 0}), {0, 0, -1}));
        // The same pose where z is height.
        const Posed usual = posed(rig, pose, way(30, 20)), high = posed(swapUp(rig), pose, way(30, 20));
        for (const auto& part : usual.parts) {
            const bool found = std::any_of(high.parts.begin(), high.parts.end(), [&](const LookPart& each) { return close(each.position, geometry::swapUp(part.position)); });
            CHECK(found);
        }
        Rig loop = rig;
        loop.joints[1].parent = 0;
        loop.joints[0].parent = 1;
        CHECK(problemOf(loop).find("belongs to itself") != std::string::npos);
    });

    test("joints are saved with the model, and mistakes are found", [] {
        Model model = withJoints(base("player/AI_Block_Base_Model_10"));
        model.parts[2].joint = Vec3{0.1, 0.2, 0.3};
        const Model again = parseModel(writeModel(model), "x");
        for (std::size_t i = 0; i < model.parts.size(); ++i) CHECK(close(*again.parts[i].joint, *model.parts[i].joint, 1e-4) && again.parts[i].attachedTo == model.parts[i].attachedTo);
        CHECK(writeModel(base("player/AI_Block_Base_Model_6")).find("joint") == std::string::npos);
        CHECK_FAILS((void)parseModel("[part a]\nattached to = b\n", "x"), "not another part");
        CHECK_FAILS((void)parseModel("[part a]\nattached to = b\n[part b]\nattached to = a\n", "x"), "attached to itself");

        // Renaming, copying, mirroring and deleting keep everything attached.
        ModelEditor editor;
        editor.start(withJoints(base("player/AI_Block_Base_Model_10")));
        const auto number = [&](const std::string& name) { return static_cast<std::size_t>(&partOf(editor.model(), name) - editor.model().parts.data()); };
        editor.select(number("left upper arm"));
        ModelPart renamed = *editor.selectedPart();
        renamed.name = "left sleeve";
        editor.change(renamed);
        CHECK(partOf(editor.model(), "left lower arm").attachedTo == "left sleeve");
        editor.undo();
        editor.select({number("left upper arm"), number("left lower arm")});
        editor.copy();
        CHECK(partOf(editor.model(), "left lower arm 2").attachedTo == "left upper arm 2" && partOf(editor.model(), "left upper arm 2").attachedTo == "torso");
        editor.undo();
        editor.select({number("right upper arm"), number("right lower arm")});
        editor.remove();
        editor.select({number("left upper arm"), number("left lower arm")});
        editor.mirror();
        CHECK(partOf(editor.model(), "right lower arm").attachedTo == "right upper arm");
        CHECK(close(jointOf(partOf(editor.model(), "right upper arm")), {0.375, 1.375, 0}));
        editor.select(number("left upper arm"));
        editor.remove();
        CHECK(partOf(editor.model(), "left lower arm").attachedTo == "torso");
    });

    test("animations go smoothly from key to key, and are read from files", [] {
        const Clip clip = parseClip("length = 2\n[joint left arm]\n0 = 0, 0, 0\n1 = 90, 0, 0\n1 move = 0, 0.5, 0\n2 = 0, 0, 0\n[joint head]\n0.5 = 0, 10, 0\n", "nod", "nod.txt");
        CHECK(clip.name == "nod" && clip.length == 2 && clip.repeat && clip.joints.at("left arm").size() == 3);
        CHECK(close(poseAt(clip, 0.5).at("left arm").turn.x, 45) && close(poseAt(clip, 1).at("left arm").move.y, 0.5));
        CHECK(close(poseAt(clip, 3).at("left arm").turn.x, 90) && close(poseAt(clip, 0).at("head").turn.y, 10));
        CHECK(close(mixed({}, poseAt(clip, 1), 0.5).at("left arm").turn.x, 45) && mixed(poseAt(clip, 1), {}, 1).empty());
        Clip once = clip;
        once.repeat = false;
        CHECK(close(poseAt(once, 5).at("left arm").turn.x, 0));
        CHECK(parseClip("[joint a]\n3 = 0, 0, 0\n", "x", "x").length == 3);
        CHECK_FAILS((void)parseClip("[joint a]\nsoon = 0, 0, 0\n", "x", "x.txt"), "x.txt, line 2: Expected a number of seconds");
        CHECK_FAILS((void)parseClip("length = 1\n[joint a]\n3 = 0, 0, 0\n", "x", "x"), "outside the animation");
        CHECK_FAILS((void)parseClip("[part a]\n", "x", "x"), "only have [joint");
        for (const auto& usual : usualClips()) {
            CHECK(problemOf(usual).empty());
            if (!usual.repeat) continue;
            // No jump where it starts again.
            for (const auto& [joint, keys] : usual.joints) CHECK(close(keys.front().pose.turn.x, keys.back().pose.turn.x) && close(keys.front().pose.turn.z, keys.back().pose.turn.z));
        }
    });

    test("players turn the way they walk, with an animation for everything", [] {
        for (const std::string world : {"environment = 2D", "environment = 2.5D\nstyle = angled-view", "environment = 3D"}) {
            const bool angled = world.find("angled") != std::string::npos, flat = world == "environment = 2D";
            Game game(world + "\n" + (angled ? "" : ground) + "[object p]\nmodel = six\ncontrols = player\nposition = 0, " + (angled ? "0" : "0.6") + "\n");
            game.start().run(0.5);
            const ObjectId player = angled ? 1 : 2;
            CHECK(game.facing(player) == Facing{} && game.playing(player) == "stand");
            game.key("right", true);
            game.run(1.0 / 60);
            game.run(1.0 / 60);
            const double first = std::abs(std::remainder(game.facing(player).across, 360));
            CHECK(first > 0 && first < 30 && close(std::remainder(first, 1.5), 0)); // not all at once
            game.run(0.5);
            CHECK(game.facing(player).across == 270 && game.playing(player) == "walk");
            game.key("right", false);
            game.key("up", true);
            game.run(0.6);
            CHECK(game.facing(player).across == (flat ? 270 : angled ? 180 : 180));
            game.key("up", false);
            game.run(0.5);
            CHECK(game.playing(player) == "stand" && game.facing(player).across == (flat ? 270 : 180));
            game.key("space", true);
            game.run(0.1);
            CHECK(game.playing(player) == "jump");
            game.key("space", false);
            game.run(0.55);
            CHECK(game.playing(player) == "fall");
            // It takes up as much room each way.
            const Vec3 size = game.kernel->get<Physics>().body("a", player).size;
            CHECK(close(size.x, angled ? size.y : size.z) && close(angled ? size.z : size.y, 2));
        }
    });

    test("players look at the mouse, up to straight up and down", [] {
        Game game("environment = 2D\n" + ground + "[object p]\nmodel = six\ncontrols = player\nposition = 0, 0.5\n");
        game.start().run(0.3);
        const auto point = [&](int x, int y) {
            game.kernel->messages().publish(MouseMoved{x, y});
            game.run(0.6);
            return game.facing(2);
        };
        // The player is in the middle of the picture, which is 320 x 240 pixels.
        const Facing right = point(310, 100), left = point(10, 60), above = point(160, 2), below = point(160, 238);
        CHECK(right.across == 270 && std::abs(right.up) < 15);
        CHECK(left.across == 90 && left.up > 10 && left.up < 40);
        CHECK(above.up > 80 && above.up <= 90 && below.up < -80 && below.up >= -90);
    });

    test("NPCs turn to a player who is near, and back again", [] {
        Game game("environment = 3D\n" + ground + "[object n]\nmodel = six\ncontrols = npc\nposition = 0, 0.5, 0\nturn = 0, 180, 0\nwatches = 5\nanimation = nod\n"
                  "[object p]\nmodel = six\ncontrols = player\nposition = -3, 2, 0\nturn = 270, 0, 0\nspeed = 10\n");
        std::ofstream(game.folder / "animations/nod.txt") << "[joint head]\n0 = 0, 0, 0\n1 = 20, 0, 0\n";
        game.start();
        CHECK(game.facing(2).across == 180 && game.facing(3).up == -90 && game.playing(2) == "nod");
        game.run(1.2);
        CHECK(game.facing(2).across == 90);
        game.key("left", true);
        game.run(1.5);
        CHECK(game.facing(2).across == 180);
        CHECK_FAILS(game.kernel->get<Animation>().play("a", 2, "dance"), "no animation named 'dance'");
        CHECK_FAILS(game.kernel->get<Animation>().play("a", 1, "walk"), "has no rig");
        CHECK_FAILS(game.kernel->get<Rigging>().face("a", 1, {}), "has no rig");
        game.kernel->get<World>().findScene("a")->remove(2);
        game.run(0.1);
        CHECK(!game.kernel->get<Rigging>().rig("a", 2));
    });

    test("NPCs walk around where they started, and stay off cliffs", [] {
        for (const std::string world : {"environment = 2D", "environment = 2.5D\nstyle = angled-view", "environment = 3D", "environment = 3D\n[block dirt]\n[landscape]\nseed = 7"}) {
            const bool angled = world.find("angled") != std::string::npos, land = world.find("landscape") != std::string::npos;
            // Without a landscape, the floor ends before the place it may walk to does.
            Game game(world + "\n" + (angled || land ? "" : "[object floor]\nposition = 0, -1\nsize = 8, 1, 8\nbody = still\n") +
                      "[object n]\nmodel = six\ncontrols = npc\nwanders = 6\nspeed = 6\n" + (land ? "" : "position = 0, " + std::string(angled ? "0" : "0.6") + "\n"));
            game.start();
            const Scene& scene = *game.kernel->get<World>().findScene("a");
            const ObjectId npc = angled || land ? 1 : 2;
            const Vec3 start = scene.placement(npc).position;
            double furthest = 0;
            bool walked = false, rested = false;
            for (int i = 0; i < 80; ++i) {
                for (int k = 0; k < 8; ++k) game.kernel->update(1.0 / 20);
                const Vec3 at = scene.placement(npc).position;
                furthest = std::max(furthest, std::hypot(at.x - start.x, angled ? at.y - start.y : at.z - start.z));
                walked = walked || game.playing(npc) == "walk";
                rested = rested || game.playing(npc) == "stand";
                CHECK((angled ? at.z : at.y) > -1 || land);
            }
            CHECK(furthest > 1.5 && furthest < 7 && walked && rested);
        }
    });

    test("NPCs with hops get around through the air, rest in between, and stay off cliffs", [] {
        for (const std::string world : {"environment = 2D", "environment = 3D"}) {
            Game game(world + "\n[object floor]\nposition = 0, -1\nsize = 8, 1, 8\nbody = still\n"
                      "[object n]\nmodel = six\ncontrols = npc\nwanders = 6\nspeed = 5\nhops = 5\nposition = 0, 0.6\n");
            game.start().run(1);
            const Scene& scene = *game.kernel->get<World>().findScene("a");
            const auto& physics = game.kernel->get<Physics>();
            const double floor = scene.placement(2).position.y;
            double furthest = 0, highest = 0;
            int hops = 0;
            bool before = true;
            for (int i = 0; i < 900; ++i) {
                const Vec3 from = scene.placement(2).position;
                game.kernel->update(1.0 / 60);
                const Vec3 at = scene.placement(2).position;
                const bool grounded = physics.onGround("a", 2);
                if (before && grounded) CHECK(std::hypot(at.x - from.x, at.z - from.z) < 0.1); // it never slides
                hops += before && !grounded;
                before = grounded;
                furthest = std::max(furthest, std::hypot(at.x, at.z));
                highest = std::max(highest, at.y - floor);
                CHECK(at.y > -1);
            }
            CHECK(furthest > 1.5 && furthest < 7 && hops > 2 && highest > 0.3 && highest < 0.8);
        }
    });

    test("enemies chase a player who comes near, climb a block, and send them back", [] {
        Game game("environment = 3D\n" + ground + "[object step]\nposition = 4, 0, 0\nsize = 1, 1, 20\nbody = still\n"
                  "[object e]\nmodel = six\ncontrols = npc\nposition = 9, 0.5, 0\nchases = 7\nspeed = 5\nwhen touched = send back\n"
                  "[object p]\nmodel = six\ncontrols = player\nposition = 0, 0.5, 0\n");
        game.start().run(1);
        const Scene& scene = *game.kernel->get<World>().findScene("a");
        const auto x = [&](ObjectId id) { return scene.placement(id).position.x; };
        CHECK(close(x(3), 9)); // too far away to notice
        game.key("right", true);
        game.run(0.45);
        game.key("right", false);
        game.run(0.3);
        CHECK(x(4) > 2 && x(3) < 9 && game.facing(3).across == 90);
        double least = 9;
        for (int i = 0; i < 180; ++i) {
            game.run(1.0 / 60);
            least = std::min(least, x(3));
        }
        CHECK(least < 3.5 && x(4) < 0.01 && x(4) > -0.01); // over the step, and the player is back at the start
        CHECK(game.kernel->get<Project>().currentScene() == "a");
    });

    test("soft and loose parts move by themselves in a game, and an animation can make a model fall", [] {
        for (const std::string world : {"environment = 2D", "environment = 2.5D\nstyle = angled-view", "environment = 3D"}) {
            Game game(world + "\n[object n]\nmodel = six\nposition = 0, 0\nanimation = drop\n[object still]\nmodel = hard\nposition = 3, 0\n");
            game.draws = true;
            fs::copy_file(root / "base-models/player/AI_Block_Base_Model_6.txt", game.folder / "models/hard.txt");
            Model model = loadModel(game.folder / "models/six.txt", "six");
            for (auto& part : model.parts) {
                if (part.name == "left arm") part.substance.hold = Hold::loose;
                if (part.name == "head") part.substance.softness = 70;
            }
            std::ofstream(game.folder / "models/six.txt") << writeModel(model);
            std::ofstream(game.folder / "animations/drop.txt") << "length = 2\nrepeat = no\nfall = 1\n[joint head]\n0 = 0, 0, 0\n";
            game.start();
            const Rig* rig = game.kernel->get<Rigging>().rig("a", 1);
            CHECK(rig && hasPhysics(*rig) && game.playing(1) == "drop");
            const auto picture = [&] { return game.kernel->get<Rendering>().capture().pixels; };
            game.run(1.0 / 60);
            const auto high = picture();
            game.run(0.3);
            const auto lower = picture();
            CHECK(high != lower);
            game.run(12);
            const auto rest = picture();
            CHECK(rest != lower);
            game.run(0.5);
            CHECK(picture() == rest); // it lies still, and then costs nothing
        }
        // Someone else's solver can be used in its place.
        Game game("environment = 3D\n[object n]\nmodel = six\nposition = 0, 0\nanimation = stand\n");
        game.start();
        auto& rigging = game.kernel->get<Rigging>();
        int made = 0;
        rigging.softSolvers().add("counting", [&made] { ++made; return makeSoftSolver(); });
        CHECK_FAILS(rigging.useSoftSolver("nobody's"), "no soft solver named");
        rigging.useSoftSolver("counting");
        rigging.happen("a", 1, {.fall = 2});
        CHECK(made == 1);
        for (int i = 0; i < 120; ++i) rigging.happen("a", 1, {});
        CHECK(made == 1); // nothing to do for a hard model that does not fall
        CHECK_FAILS(rigging.happen("a", 9, {.fall = 2}), "");
    });

    test("only the parts that are meant to jiggle do, and all others follow the animation exactly", [] {
        const auto& walk = *std::find_if(usualClips().begin(), usualClips().end(), [](const Clip& clip) { return clip.name == "walk"; });
        struct Sample {
            std::string file;
            std::set<std::string> jiggle;
        };
        // The eyes and the mouth of the slime sit on its body, so they go along with it.
        for (const Sample& sample : {Sample{"enemy/AI_slime", {"body", "left eye", "right eye", "mouth"}}, Sample{"enemy/AI_brute", {"torso", "chin"}},
                                     Sample{"player/AI_villager_woman", {"torso", "left upper leg", "right upper leg"}}}) {
            Rig made = rigOf(loadModel(root / "games/block-worlds/models" / (sample.file + ".txt"), sample.file), {});
            for (std::size_t p = 0; p < made.pieces.size(); ++p) made.pieces[p].look.color.red = static_cast<float>(p); // to find them again, because they are sorted
            const auto rig = std::make_shared<const Rig>(std::move(made));
            const auto moved = [&] {
                std::map<std::string, double> most;
                const auto solver = makeSoftSolver();
                const auto poseThen = [&](double time) { return time < 2 ? poseAt(walk, time, *rig) : Pose{}; };
                solver->start(rig, {}, poseThen(0), {}, {});
                for (int i = 1; i <= 240; ++i) { // walks for 2 seconds, stops and turns around
                    const double time = i / 60.0;
                    const Facing facing = way(time < 2 ? 0 : std::min((time - 2) * 360, 180.0));
                    solver->step(poseThen(time), facing, {0, 0, -std::min(time, 2.0) * 2.5}, 1.0 / 60);
                    const Posed is = solver->shown(), plain = posed(*rig, poseThen(time), facing);
                    const auto points = [](const LookPart& part) {
                        std::vector<Vec3> all;
                        const Rotation turn = rotation(part.turn);
                        const Mesh box = boxMesh();
                        for (const auto& point : (part.mesh ? *part.mesh : box).points) all.push_back(plus(part.position, apply(turn, {point.x * part.size.x, point.y * part.size.y, point.z * part.size.z})));
                        return all;
                    };
                    // How far the ends of each piece are from where the animation alone would have them.
                    for (std::size_t p = 0; p < rig->pieces.size(); ++p) {
                        const auto find = [&](const Posed& all) { return points(*std::find_if(all.parts.begin(), all.parts.end(), [&](const LookPart& part) { return part.color.red == static_cast<float>(p); })); };
                        const auto a = find(is), b = find(plain);
                        double& off = most[rig->joints[static_cast<std::size_t>(rig->pieces[p].joint)].name];
                        for (const Vec3 along : {Vec3{1, 0, 0}, Vec3{0, 1, 0}, Vec3{0, 0, 1}, Vec3{-1, 0, 0}, Vec3{0, -1, 0}, Vec3{0, 0, -1}}) {
                            const auto end = [&](const std::vector<Vec3>& all) {
                                double best = -1e9;
                                for (const auto& point : all) best = std::max(best, dot(point, along));
                                return best;
                            };
                            off = std::max(off, std::abs(end(a) - end(b)));
                        }
                    }
                }
                return most;
            }();
            std::cout << sample.file << ":";
            for (const auto& [name, far_] : moved) {
                std::cout << " " << name << " " << std::round(far_ * 1000) / 10 << " cm,";
                if (sample.jiggle.contains(name)) CHECK(far_ > 0.01 && far_ < 0.8);
                else CHECK(far_ < 1e-6);
            }
            std::cout << "\n";
            CHECK(std::all_of(sample.jiggle.begin(), sample.jiggle.end(), [&](const std::string& name) { return moved.contains(name); }));
        }
    });

    test("soft parts feel it when something runs into them, and when a game asks for it", [] {
        static std::vector<Vec3> pushes;
        struct Noting : SoftSolver { // the engine's own, which also writes down each push
            std::unique_ptr<SoftSolver> own = makeSoftSolver();
            void start(std::shared_ptr<const Rig> rig, const Happening& happening, const Pose& pose, const Facing& facing, const Vec3& at) override { own->start(std::move(rig), happening, pose, facing, at); }
            void step(const Pose& pose, const Facing& facing, const Vec3& at, double seconds) override { own->step(pose, facing, at, seconds); }
            void push(const Vec3& speed) override { pushes.push_back(speed), own->push(speed); }
            Posed shown() const override { return own->shown(); }
            bool resting() const override { return own->resting(); }
            std::unique_ptr<SoftSolver> copy() const override {
                auto other = std::make_unique<Noting>();
                other->own = own->copy();
                return other;
            }
        };
        Game game("environment = 3D\n" + ground + "[object n]\nmodel = soft\nbody = still\nposition = 0, 0.5, 0\n"
                  "[object p]\nmodel = six\ncontrols = player\nposition = 0, 0.5, -4\nturn = 0, 0, 0\nspeed = 5\n");
        Model model = loadModel(game.folder / "models/six.txt", "six");
        for (auto& part : model.parts) {
            if (part.name == "torso") part.substance.softness = 60;
        }
        std::ofstream(game.folder / "models/soft.txt") << writeModel(model);
        // Before the scene starts, so that it is used for everything in it.
        game.start();
        auto& rigging = game.kernel->get<Rigging>();
        rigging.softSolvers().add("noting", [] { return std::make_unique<Noting>(); });
        rigging.useSoftSolver("noting");
        rigging.setRig("a", 2, *rigging.rig("a", 2), {});
        game.run(1);
        pushes.clear();
        game.key("up", true);
        game.run(1.5);
        game.key("up", false);
        Vec3 all;
        for (const auto& each : pushes) all = plus(all, each);
        CHECK(!pushes.empty() && all.z > 2 && std::abs(all.x) < 0.5);
        pushes.clear();
        auto& commands = game.kernel->get<Commands>();
        CHECK(commands.run("shake n 4", {"a", 0, 0}));
        CHECK(pushes.size() == 1 && close(std::hypot(pushes[0].x, pushes[0].y, pushes[0].z), 4) && pushes[0].z > 3); // away from the player
        CHECK(commands.run("shake p 4", {"a", 0, 0}) && pushes.size() == 1); // nothing soft there
        CHECK(!commands.run("shake n", {"a", 0, 0}) && !commands.run("shake nobody 4", {"a", 0, 0}));
    });

    test("in a painted part only the painted spots move", [] {
        const auto& walk = *std::find_if(usualClips().begin(), usualClips().end(), [](const Clip& clip) { return clip.name == "walk"; });
        for (const auto& [file, names] : {std::pair{std::string("enemy/AI_brute"), std::vector<std::string>{"torso"}}, {"player/AI_villager_woman", {"torso", "left upper leg", "right upper leg"}}}) {
            Rig made = rigOf(loadModel(root / "games/block-worlds/models" / (file + ".txt"), file), {});
            for (std::size_t p = 0; p < made.pieces.size(); ++p) made.pieces[p].look.color.red = static_cast<float>(p); // to find them again
            const auto rig = std::make_shared<const Rig>(std::move(made));
            for (const auto& name : names) {
                const auto joint = static_cast<std::size_t>(std::find_if(rig->joints.begin(), rig->joints.end(), [&](const Joint& each) { return each.name == name; }) - rig->joints.begin());
                const auto piece = std::find_if(rig->pieces.begin(), rig->pieces.end(), [&](const auto& each) { return each.joint == static_cast<int>(joint); });
                const auto& paint = rig->joints.at(joint).substance.paint;
                CHECK(paint && piece != rig->pieces.end());
                const LookPart& look = piece->look;
                const auto solver = makeSoftSolver();
                solver->start(rig, {}, poseAt(walk, 0, *rig), {}, {});
                // Its points by themselves: the solver draws painted parts with more of them, always in the same order.
                const auto points = [&] {
                    const Posed all = solver->shown();
                    std::vector<Vec3> result;
                    for (const auto& part : all.parts) {
                        if (part.color.red != look.color.red) continue;
                        const Rotation turn = rotation(part.turn);
                        for (const auto& point : part.mesh->points) result.push_back(plus(part.position, apply(turn, {point.x * part.size.x, point.y * part.size.y, point.z * part.size.z})));
                    }
                    return result;
                };
                const auto placeThen = [&](double time) { return placesOf(*rig, poseAt(walk, time, *rig)).at(joint); };
                const auto first = points();
                const auto placeFirst = placeThen(0);
                double painted = 0, bare = 0, shaken = 0;
                int bareSpots = 0;
                for (int i = 1; i <= 150; ++i) {
                    const double time = std::min(i / 60.0, 1.5);
                    if (i == 121) solver->push({0, 0, 3}); // a blow after standing still
                    solver->step(poseAt(walk, time, *rig), {}, {0, 0, -time * 2.5}, 1.0 / 60);
                    const auto now = points();
                    CHECK(now.size() == first.size());
                    const auto place = placeThen(time);
                    for (std::size_t p = 0; p < now.size(); ++p) {
                        const Vec3 own = undo(placeFirst.turn, minus(first[p], placeFirst.of({})));
                        const Vec3 in = undo(rotation(look.turn), minus(own, look.position));
                        const double reach = std::max({look.size.x, look.size.y, look.size.z}) / 7 * 1.5;
                        double most = 0; // paint nearby
                        for (int c = 0; c < 27; ++c) most = std::max(most, SoftPaint::at(paint->softness, {(in.x + (c % 3 - 1) * reach) / look.size.x, (in.y + (c / 3 % 3 - 1) * reach) / look.size.y, (in.z + (c / 9 - 1) * reach) / look.size.z}));
                        const double off = std::sqrt(dot(minus(now[p], place.of(own)), minus(now[p], place.of(own))));
                        if (most < 0.01) bare = std::max(bare, off), ++bareSpots;
                        else (i > 120 ? shaken : painted) = std::max(i > 120 ? shaken : painted, off);
                    }
                }
                std::cout << name << ": painted spots " << painted * 100 << " cm in a walk and " << shaken * 100 << " cm from a blow, others " << bare * 100 << " cm\n";
                CHECK(painted > 0.01 && painted < 0.2 && shaken > 0.01 && shaken < 0.3);
                CHECK(bareSpots > 0 && bare < 1e-6);
            }
        }
    });

    test("game files say what is wrong with a turn, an NPC or an animation", [] {
        const auto refused = [](const std::string& object, const std::string& words, const std::string& top = "") {
            Game game("environment = 3D\n[object x]\n" + object, top);
            return failsWith([&] { game.start(); }, words);
        };
        CHECK(refused("model = six\ncontrols = npc\nturn = 91, 0, 0\n", "line 5: Players and NPCs can look up to 90"));
        CHECK(refused("model = six\ncontrols = player\nturn = 269, 0, 0\n", "down to 270"));
        CHECK(refused("controls = npc\n", "An NPC needs a model"));
        CHECK(refused("wanders = 4\n", "Only an object with 'controls = npc'"));
        CHECK(refused("hops = 4\n", "can have 'hops'") && refused("model = six\ncontrols = npc\nhops = -1\n", "'hops' should be"));
        CHECK(refused("model = six\ncontrols = npc\nchases = -1\n", "'chases' should be"));
        CHECK(refused("controls = cat\n", "'controls' should be player or npc"));
        CHECK(refused("model = six\nanimation = dance\n", "There is no animation named 'dance'"));
        CHECK(refused("animation = walk\n", "Only an object with a model"));
        CHECK(refused("model = six\ncontrols = npc\ntilts = feet\n", "'tilts' should be head or body"));
        CHECK(refused("color = red\n", "Blocks turn in steps of 90 degrees", "[block b]\nturn = 0, 45, 0\n"));
        Game good("environment = 3D\n[object x]\nmodel = six\ncontrols = npc\nturn = 270, 361, -90\ntilts = body\n", "[block b]\nturn = 0, -90, 180\n");
        const ObjectData npc = loadGame(good.folder).scenes.at("a").objects.at(0);
        CHECK(npc.facing.up == -90 && npc.facing.across == 1.5 && npc.facing.lean == 270 && npc.facing.wholeBody);
    });

    test("blocks are built the way they were turned with the keys", [] {
        Game game("environment = 2D\n[landscape]\nshape = level\n[object p]\nmodel = six\ncontrols = player\n", "[block half]\nmodel = half\n");
        std::ofstream(game.folder / "models/half.txt") << "[part a]\nposition = 0, 0.25, 0\nsize = 1, 0.5, 1\n";
        game.start().run(0.3);
        auto& scene = *game.kernel->get<World>().findScene("a");
        const std::size_t before = scene.objectCount();
        for (const char* key : {"f", "f", "r"}) game.key(key, true), game.key(key, false);
        const BlockGrid& grid = *game.kernel->get<Blocks>().find("a");
        const BlockPlace place{2, 0, 0};
        CHECK(grid.at(place) == air && grid.at({2, -1, 0}) == 1);
        // The pixel in the middle of that block.
        const auto& rendering = game.kernel->get<Rendering>();
        const Vec3 corner = rendering.sightAt(0, 0).from, other = rendering.sightAt(100, 100).from;
        const int x = static_cast<int>((2 - corner.x) / (other.x - corner.x) * 100), y = static_cast<int>((0.5 - corner.y) / (other.y - corner.y) * 100);
        game.kernel->messages().publish(MouseMoved{x, y});
        game.run(0.1);
        CHECK(scene.objectCount() == before + 1); // the small block that shows how it will be turned
        game.kernel->messages().publish(MouseButtonChanged{MouseButton::right, true, x, y});
        CHECK(grid.at(place) == 1 && grid.turnAt(place) == after(blockTurn(Turn{0, 0, 180}), blockTurn(Turn{0, 90, 0})));
        CHECK(grid.kinds().covers(1, 3, grid.turnAt(place)));
        // It goes away again where nothing can be built.
        game.run(0.1);
        const std::size_t built = scene.objectCount();
        game.kernel->messages().publish(MouseMoved{x, 1});
        game.run(0.1);
        CHECK(scene.objectCount() <= built);
        CHECK(grid.turnAt(place) != BlockTurn{});
    });

    return failures == 0 ? 0 : 1;
}