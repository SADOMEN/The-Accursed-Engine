// Made by AI
// The rig and animate layers of the editor, used with a mouse.

#include <cmath>
#include <filesystem>
#include <memory>
#include <string>

#include "accursed/editor/viewport.hpp"
#include "accursed/project/joints.hpp"
#include "accursed/rigging/rigging.hpp"
#include "accursed/world/geometry.hpp"
#include "check.hpp"

using namespace accursed;
using namespace accursed::geometry;
namespace fs = std::filesystem;

namespace {

fs::path root;

bool close(double a, double b, double off) { return std::abs(a - b) < off; }

struct Editing {
    Kernel kernel;
    ModelEditor editor;
    std::unique_ptr<Viewport> view;
    Editing() {
        kernel.add(makeWindowsPlatform({.width = 400, .height = 400, .visible = false}));
        kernel.add(std::make_unique<WorldModule>(EnvironmentChoice{.environment = "3D"}));
        kernel.add(makeRendering());
        kernel.start();
        editor.start(loadModel(root / "base-models/player/AI_Block_Base_Model_6.txt", "six"));
        view = std::make_unique<Viewport>(kernel, editor);
        view->turnTo(0, 0); // straight from the front
        view->frame();
    }
    ~Editing() { view.reset(); }
    std::size_t index(const std::string& name) {
        for (std::size_t i = 0; i < editor.model().parts.size(); ++i) {
            if (editor.model().parts[i].name == name) return i;
        }
        throw std::runtime_error("no part " + name);
    }
    const ModelPart& part(const std::string& name) { return editor.model().parts[index(name)]; }
    Vec3 joint(const std::string& name) { return jointOf(withJoints(editor.model()).parts[index(name)]); }
    void press(const Vec3& at, bool down) { kernel.messages().publish(MouseButtonChanged{MouseButton::left, down, static_cast<int>(at.x), static_cast<int>(at.y)}); }
    void move(const Vec3& at) { kernel.messages().publish(MouseMoved{static_cast<int>(at.x), static_cast<int>(at.y)}); }
    void drag(const Vec3& from, const Vec3& to) {
        press(from, true);
        for (int i = 1; i <= 10; ++i) move(plus(from, times(minus(to, from), i / 10.0)));
        press(to, false);
    }
    // From the hand end of an arm to straight out from its shoulder.
    void raise(const std::string& name) {
        const Vec3 at = part(name).position, shoulder = joint(name);
        const double reach = shoulder.y - at.y, side = at.x < 0 ? -1 : 1;
        drag(view->onScreen(at), view->onScreen({shoulder.x + side * reach, shoulder.y, at.z}));
    }
};

} // namespace

int main(int count, char** arguments) {
    if (count != 2) return 2;
    root = arguments[1];

    test("a part bends around its joint, and only to try it", [] {
        Editing e;
        e.view->editRig(true);
        CHECK(e.view->editingRig() && !e.view->animating() && e.view->rigTool() == RigTool::bend);
        const Model before = e.editor.model();
        e.raise("left arm");
        const Turn turn = e.view->poseNow().at("left arm").turn;
        CHECK(close(std::abs(turn.z), 90, 5) && close(turn.x, 0, 1) && close(turn.y, 0, 1));
        CHECK(e.view->bent() && !e.editor.changed() && e.editor.model().parts[0].position == before.parts[0].position);
        CHECK(e.view->status().find("left arm is turned") == 0);
        // The part can be taken hold of where it is seen now.
        const Vec3 shoulder = e.joint("left arm");
        const double side = e.part("left arm").position.x < 0 ? -1 : 1, reach = shoulder.y - e.part("left arm").position.y;
        e.editor.select(e.index("torso"));
        e.drag(e.view->onScreen({shoulder.x + side * reach, shoulder.y, 0}), e.view->onScreen(e.part("left arm").position));
        CHECK(e.editor.selectedPart()->name == "left arm" && close(e.view->poseNow().at("left arm").turn.z, 0, 8));
        e.raise("right arm");
        e.view->straighten();
        CHECK(!e.view->bent() && e.view->poseNow().empty());
        // From the side, an arm swings forwards instead.
        e.view->turnTo(-90, 0);
        const Vec3 at = e.view->onScreen(e.part("left arm").position);
        e.drag(at, plus(at, {40, -10, 0}));
        const Turn swung = e.view->poseNow().begin()->second.turn;
        CHECK(std::abs(swung.x) > 10 && close(swung.z, 0, 1));
        // Nothing is left of it in another layer.
        e.view->editRig(false);
        CHECK(!e.view->bent());
    });

    test("joints are moved, and parts attached, with the mouse", [] {
        Editing e;
        e.editor.step = 0;
        e.view->editRig(true);
        e.view->setRigTool(RigTool::joint);
        const Vec3 before = e.joint("left arm"), dot = e.view->onScreen(before);
        e.drag(dot, plus(dot, {0, 20, 0}));
        CHECK(e.joint("left arm").y < before.y - 0.05 && close(e.joint("left arm").x, before.x, 0.02));
        e.editor.undo();
        CHECK(close(e.joint("left arm").y, before.y, 1e-6));

        e.view->setRigTool(RigTool::attach);
        e.drag(e.view->onScreen(e.part("left arm").position), e.view->onScreen(e.part("head").position));
        CHECK(e.part("left arm").attachedTo == "head" && e.view->status() == "left arm now goes along with head.");
        // Not in a circle, and not to nothing.
        e.drag(e.view->onScreen(e.part("head").position), e.view->onScreen(e.part("left arm").position));
        CHECK(e.part("head").attachedTo != "left arm" && e.view->status().find("cannot") != std::string::npos);
        e.drag(e.view->onScreen(e.part("left arm").position), {3, 3, 0});
        CHECK(e.part("left arm").attachedTo == "head");
        e.view->guessJoints();
        CHECK(e.part("left arm").attachedTo == "torso");
    });

    test("saying what a part is names it, and gives it a joint", [] {
        Editing e;
        Model model = e.editor.model();
        for (auto& part : model.parts) {
            if (part.name == "left arm") part.name = "cube 7";
        }
        e.editor.start(model);
        e.view->editRig(true);
        const Clip walk = [] {
            for (const auto& clip : usualClips()) {
                if (clip.name == "walk") return clip;
            }
            return Clip{};
        }();
        CHECK(e.view->movedBy(walk) + 1 == [&] { Editing other; return other.view->movedBy(walk); }());
        e.editor.select(e.index("cube 7"));
        CHECK(e.view->setRole("right arm").find("already") != std::string::npos);
        CHECK(e.view->setRole("left arm").empty() && e.part("left arm").attachedTo == "torso");
        Editing usual;
        CHECK(close(e.joint("left arm").y, usual.joint("left arm").y, 1e-6));
        e.view->placeJoint(JointSpot::bottom);
        const double low = e.joint("left arm").y;
        e.view->placeJoint(JointSpot::middle);
        const double middle = e.joint("left arm").y;
        e.view->placeJoint(JointSpot::top);
        CHECK(low < middle && middle < e.joint("left arm").y);
        e.view->placeJoint(JointSpot::usual);
        CHECK(close(e.joint("left arm").y, usual.joint("left arm").y, 1e-6));
    });

    test("bending a part in the animate layer makes a key", [] {
        Editing e;
        e.view->animate(true);
        CHECK(e.view->animating() && !e.view->editingRig());
        e.view->clips.start({.name = "wave twice", .length = 1});
        e.view->goTo(0.5);
        e.raise("left arm");
        const Clip& clip = e.view->clips.clip();
        // Straight at the start and the end, because it repeats.
        CHECK(clip.joints.size() == 1 && clip.joints.at("left arm").size() == 3 && problemOf(clip).empty());
        CHECK(close(std::abs(poseAt(clip, 0.5).at("left arm").turn.z), 90, 5) && poseAt(clip, 0).at("left arm") .turn == Turn{});
        CHECK(!e.editor.changed() && e.view->clips.changed());
        // A whole drag is one step.
        e.view->clips.undo();
        CHECK(e.view->clips.clip().joints.empty() && !e.view->clips.canUndo());
        e.view->clips.redo();
        CHECK(e.view->clips.times().size() == 3);

        e.view->goTo(0);
        CHECK(e.view->key("space", false, false, false) && e.view->playing());
        e.view->advance(0.25);
        CHECK(close(e.view->time(), 0.25, 1e-6));
        e.view->advance(1);
        CHECK(close(e.view->time(), 0.25, 1e-6)); // around again
        e.view->clips.setRepeat(false);
        e.view->advance(2);
        CHECK(!e.view->playing() && close(e.view->time(), 1, 1e-6));
        e.view->animate(false);
        CHECK(!e.view->animating());
    });

    test("keys can be changed, deleted and squeezed", [] {
        ClipEditor clips;
        clips.start({.name = "x", .length = 2});
        clips.setPose("tail", {{10, 0, 0}, {}}, 0);
        CHECK(clips.times().size() == 1);
        clips.setPose("tail", {{50, 0, 0}, {}}, 1);
        CHECK(clips.times().size() == 3 && close(poseAt(clips.clip(), 1.999).at("tail").turn.x, 10, 0.1));
        clips.setPose("tail", {{20, 0, 0}, {}}, 2); // the end is the start
        CHECK(close(poseAt(clips.clip(), 0).at("tail").turn.x, 20, 1e-9));
        clips.setLength(3);
        CHECK(clips.times() == (std::vector<double>{0, 1, 3}));
        clips.setLength(0.5);
        CHECK(problemOf(clips.clip()).empty() && close(clips.times()[1], 1 / 6.0, 1e-9) && clips.times().size() == 3);
        clips.removeKeys(0.5);
        CHECK(clips.times().size() == 1);
        clips.removeKeys(0.4); // nothing there
        clips.removeKeys(1 / 6.0);
        CHECK(clips.clip().joints.empty() && problemOf(clips.clip()).empty());
        clips.start({.name = "once", .length = 1, .repeat = false});
        clips.setPose("tail", {{50, 0, 0}, {}}, 1);
        CHECK(clips.times() == (std::vector<double>{0, 1}) && close(poseAt(clips.clip(), 1).at("tail").turn.x, 50, 1e-9));
        clips.setLength(0.5);
        CHECK(problemOf(clips.clip()).empty() && clips.times() == (std::vector<double>{0, 0.5}));
    });

    test("an animation is the same after saving", [] {
        const fs::path folder = fs::temp_directory_path() / ("accursed-layer-test-" + std::to_string(reinterpret_cast<std::uintptr_t>(&root)));
        for (Clip clip : usualClips()) {
            const std::string name = clip.name;
            saveClip(clip, folder / "animations" / (name + ".txt"));
        }
        const auto read = loadClips(folder);
        CHECK(read.size() == usualClips().size());
        for (const auto& clip : usualClips()) {
            for (const auto& each : read) {
                if (each.name != clip.name) continue;
                CHECK(close(each.length, clip.length, 0.001) && each.repeat == clip.repeat && each.joints.size() == clip.joints.size());
                for (const auto& [joint, keys] : clip.joints) {
                    CHECK(each.joints.at(joint).size() == keys.size());
                    CHECK(close(each.joints.at(joint).back().pose.turn.x, keys.back().pose.turn.x, 0.001) && close(each.joints.at(joint).front().pose.move.y, keys.front().pose.move.y, 0.001));
                }
            }
        }
        CHECK_FAILS(saveClip({.name = "bad", .length = 0}, folder / "bad.txt"), "more than 0");
        std::error_code ignored;
        fs::remove_all(folder, ignored);
    });

    return failures == 0 ? 0 : 1;
}
