// Made by AI
// The rig and animate layers of the editor, used with a mouse.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <memory>
#include <string>

#include "accursed/editor/chain_tools.hpp"
#include "accursed/editor/viewport.hpp"
#include "accursed/project/joints.hpp"
#include "accursed/rigging/rigging.hpp"
#include "accursed/world/geometry.hpp"
#include "check.hpp"
#include "mesh_checks.hpp"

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
        kernel.add(makePlatform({.width = 400, .height = 400, .visible = false}));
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
        const fs::path folder = fs::temp_directory_path() / ("accursed-layer-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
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

    test("one part is split into a chain of joints", [] {
        Model model;
        model.parts.push_back({.name = "torso", .position = {0, 1, 0}, .size = {0.5, 0.75, 0.25}});
        model.parts.push_back({.name = "tail", .position = {0, 0.7, 0.725}, .size = {0.1, 0.1, 1.2}});
        model.parts.push_back({.name = "tuft", .position = {0, 0.7, 1.35}, .size = {0.2, 0.2, 0.1}, .attachedTo = "tail"});
        const Vec3 base = jointOf(withJoints(model).parts[1]);
        const Chain chain = splitInChain(model, 1, 4);
        const auto& parts = chain.model.parts;
        CHECK(parts.size() == 6 && chain.parts == (std::vector<std::size_t>{1, 2, 3, 4}));
        CHECK(parts[1].name == "tail" && parts[1].attachedTo == "torso" && close(jointOf(parts[1]).z, base.z, 1e-9) && base.z < 0.3);
        for (std::size_t i = 2; i <= 4; ++i) {
            CHECK(parts[i].name == "tail joint " + std::to_string(i) && parts[i].attachedTo == parts[i - 1].name);
            CHECK(close(parts[i].size.z, 0.3, 1e-9) && close(jointOf(parts[i]).z, 0.125 + 0.3 * static_cast<double>(i - 1), 1e-9) && close(jointOf(parts[i]).y, 0.7, 1e-9));
        }
        CHECK(parts[5].attachedTo == "tail joint 4"); // the tip carries it
        // A joint moves the ones after it, and none before it.
        const auto places = placesOf(rigOf(chain.model, {}), Pose{{"tail joint 3", {{0, 90, 0}, {}}}});
        CHECK(places[1].of(parts[1].position) == parts[1].position && places[2].of(parts[2].position) == parts[2].position);
        CHECK(std::abs(places[4].of(parts[4].position).x) > 0.4 && std::abs(places[5].of(parts[5].position).x) > 0.5);
        // The names are enough to find the chain again.
        Model names = chain.model;
        for (auto& part : names.parts) part.joint.reset(), part.attachedTo.clear();
        names = withJoints(names);
        for (std::size_t i = 1; i <= 4; ++i) CHECK(names.parts[i].attachedTo == parts[i].attachedTo && close(jointOf(names.parts[i]).z, jointOf(parts[i]).z, 1e-6));
        CHECK_FAILS((void)splitInChain(chain.model, 1, 2), "already a part named tail joint 2");
    });

    test("a turned shape is split without holes, and keeps its skin", [] {
        for (const auto& shape : shapeKinds()) {
            Model model;
            model.parts.push_back({.name = "body", .size = {1, 1, 1}});
            ModelPart part{.name = "tentacle", .position = {0, 1.6, 0}, .size = {0.3, 1.4, 0.3}, .turn = {20, 30, 0}, .mesh = shape.mesh};
            Image skin = clearSkin(part, detailOf(part));
            for (std::size_t i = 0; i < skin.pixels.size(); i += 4) skin.pixels[i] = 200, skin.pixels[i + 3] = 255;
            part.skin = std::make_shared<const Image>(std::move(skin));
            model.parts.push_back(part);
            const Chain chain = splitInChain(model, 1, 5);
            double sum = 0;
            for (const auto i : chain.parts) {
                const Mesh piece = meshOf(chain.model.parts[i]);
                CHECK(closed(piece));
                sum += volume(piece);
                CHECK(chain.model.parts[i].skin);
            }
            CHECK(close(sum, volume(meshOf(part)), 1e-6));
            CHECK(jointOf(chain.model.parts[chain.parts[1]]).y < jointOf(chain.model.parts[chain.parts[4]]).y); // it grows upwards
        }
    });

    test("parts that are there already become a chain", [] {
        Model model;
        model.parts.push_back({.name = "c", .position = {2.5, 0, 0}});
        model.parts.push_back({.name = "body", .position = {0, 0, 0}});
        model.parts.push_back({.name = "a", .position = {1, 0, 0}});
        model.parts.push_back({.name = "b", .position = {1.9, 0, 0}});
        const Chain chain = joinInChain(model, {2, 3, 0});
        const auto& parts = chain.model.parts;
        CHECK(parts[2].attachedTo == "body" && parts[3].attachedTo == "a" && parts[0].attachedTo == "b");
        CHECK(close(jointOf(parts[3]).x, 1.4, 1e-9) && close(jointOf(parts[0]).x, 2, 1e-9));
        // The other way round, without going in a circle.
        const Chain back = joinInChain(chain.model, {0, 3, 2});
        CHECK(back.model.parts[2].attachedTo == "b" && back.model.parts[3].attachedTo == "c" && parentOf(back.model, 0) < 0);
        CHECK_FAILS((void)joinInChain(model, {1}), "at least 2");
    });

    test("parts are chosen for a chain with Shift", [] {
        Editing e;
        e.view->editRig(true);
        const auto click = [&](const std::string& name, bool shift) {
            const Vec3 at = e.view->onScreen(e.part(name).position);
            MouseButtonChanged button{MouseButton::left, true, static_cast<int>(at.x), static_cast<int>(at.y)};
            button.shift = shift;
            e.kernel.messages().publish(button);
            button.down = false;
            e.kernel.messages().publish(button);
        };
        click("left arm", false);
        click("right leg", true);
        click("left leg", true);
        CHECK(e.editor.selection() == (ModelEditor::Selection{e.index("left arm"), e.index("right leg"), e.index("left leg")}));
        click("left leg", true); // and out again
        CHECK(e.editor.selection().size() == 2);
        e.view->chainSelected();
        CHECK(e.part("right leg").attachedTo == "left arm" && e.part("left arm").attachedTo == "torso");
        e.editor.undo();
        CHECK(e.part("right leg").attachedTo != "left arm");
    });

    test("a tail curls with the mouse", [] {
        Editing e;
        Model model = e.editor.model();
        model.parts.push_back({.name = "tail", .position = {1.2, 0.8, 0}, .size = {1.6, 0.1, 0.1}});
        e.editor.start(model);
        e.view->frame();
        e.view->editRig(true);
        e.editor.select(e.index("tail"));
        e.view->splitPart(4);
        CHECK(e.editor.model().parts.size() == 10 && e.editor.selection().size() == 4 && e.view->bending() == Bending::wave); // a tail flows
        // One further on only bends by itself, and carries the ones after it.
        const Vec3 at = e.part("tail joint 2").position, joint = e.joint("tail joint 2");
        const Vec3 up = plus(joint, times(Vec3{std::cos(0.5), std::sin(0.5), 0}, at.x - joint.x));
        e.drag(e.view->onScreen(at), e.view->onScreen(up));
        CHECK(e.view->shownPose().size() == 1 && close(std::abs(e.view->poseNow().at("tail joint 2").turn.z), 28.6, 4));
        // The base bends the others along with it, some the other way, as an S.
        const auto dragBase = [&] {
            const Vec3 middle = e.part("tail").position, base = e.joint("tail");
            e.drag(e.view->onScreen(middle), e.view->onScreen(plus(base, times(Vec3{std::cos(0.5), std::sin(0.5), 0}, middle.x - base.x))));
        };
        e.view->straighten();
        dragBase();
        Pose pose = e.view->shownPose();
        const double turn = pose.at("tail").turn.z;
        CHECK(e.view->poseNow().size() == 1 && pose.size() == 4 && std::abs(turn) > 20);
        CHECK(pose.at("tail joint 2").turn.z * turn > 0 && pose.at("tail joint 4").turn.z * turn < 0);
        // Together, they all turn as far.
        e.editor.select(ModelEditor::Selection{e.index("tail"), e.index("tail joint 2"), e.index("tail joint 3")});
        CHECK(e.view->setBending(Bending::together).empty() && e.view->bending() == Bending::together);
        dragBase();
        pose = e.view->shownPose();
        CHECK(close(pose.at("tail joint 3").turn.z, pose.at("tail").turn.z, 1e-9));
        // On its own, nothing copies it anymore.
        e.editor.select(e.index("tail"));
        CHECK(e.view->setBending(Bending::alone).empty());
        CHECK(e.part("tail joint 2").bendsWith.empty() && e.part("tail joint 3").bendsWith.empty());
        CHECK(!e.view->setBending(Bending::wave).empty()); // there is no other joint to bend with
        e.editor.undo();
        CHECK(e.part("tail joint 2").bendsWith == "tail" && !e.part("tail joint 2").wave);
        // A key for the first one is enough.
        e.view->animate(true);
        e.view->clips.start({.name = "curl", .length = 1});
        e.view->goTo(0.5);
        dragBase();
        CHECK(e.view->clips.clip().joints.size() == 1 && e.view->shownPose().size() == 4);
    });

    test("a joint that copies another one can still be bent by itself", [] {
        Editing e;
        e.view->editRig(true);
        e.editor.select(ModelEditor::Selection{e.index("left arm"), e.index("head")});
        CHECK(e.view->setBending(Bending::together).empty());
        e.raise("left arm");
        const double turn = e.view->poseNow().at("left arm").turn.z;
        CHECK(std::abs(turn) > 80 && close(e.view->shownPose().at("head").turn.z, turn, 1e-9));
        // Now the head lies on its side. Take it from there, and turn it back up.
        const Vec3 neck = e.joint("head");
        const double side = turn < 0 ? 1 : -1;
        e.drag(e.view->onScreen({neck.x + side * 0.33, neck.y + 0.12, 0}), e.view->onScreen({neck.x - side * 0.12, neck.y + 0.33, 0}));
        CHECK(close(e.view->shownPose().at("head").turn.z, turn - std::copysign(90, turn), 6) && close(e.view->poseNow().at("head").turn.z, -std::copysign(90, turn), 6));
        CHECK(e.view->poseNow().at("left arm").turn.z == turn);
    });

    test("names, copies and removing keep the joints that bend together", [] {
        ModelEditor editor;
        editor.start(loadModel(root / "base-models/enemy/AI_Block_Base_Hand_15.txt", "hand"));
        const auto at = [&](const std::string& name) {
            const auto& parts = editor.model().parts;
            return static_cast<std::size_t>(std::find_if(parts.begin(), parts.end(), [&](const ModelPart& part) { return part.name == name; }) - parts.begin());
        };
        const auto followers = [&](const std::string& name) {
            const auto& parts = editor.model().parts;
            return std::count_if(parts.begin(), parts.end(), [&](const ModelPart& part) { return part.bendsWith == name; });
        };
        CHECK(followers("index finger") == 11 && followers("thumb") == 1);
        editor.select(at("index finger"));
        ModelPart part = *editor.selectedPart();
        part.name = "first";
        editor.change(part);
        CHECK(followers("first") == 11);
        editor.remove();
        CHECK(followers("first") == 0 && followers("index finger joint 2") == 10 && editor.model().parts[at("index finger joint 2")].bendsWith.empty());
        editor.select(ModelEditor::Selection{at("thumb"), at("thumb joint 2")});
        editor.copy();
        CHECK(followers("thumb") == 1 && followers(editor.model().parts[editor.selection().front()].name) == 1);
        // A fist: every joint of every finger turns as far as the first one.
        const Model hand = loadModel(root / "base-models/enemy/AI_Block_Base_Hand_15.txt", "hand");
        const Rig rig = rigOf(hand, {});
        const Pose fist = withFollowers(Pose{{"index finger", {{-85, 0, 0}, {}}}}, rig);
        CHECK(fist.size() == 12);
        const auto places = placesOf(rig, fist);
        for (const char* finger : {"index", "middle", "ring", "little"}) {
            const auto tip = *rig.find(std::string(finger) + " finger joint 3");
            const Vec3 end = places[tip].of(hand.parts[tip].position);
            CHECK(end.z < -0.08 && end.y < 0.55); // in front of the palm, and down again
        }
    });

    test("the blank scene leaves the model alone, and the model's view comes back", [] {
        Editing e;
        const Model before = e.editor.model();
        const Orbit view = e.view->orbit();
        const Image shown = e.kernel.get<Rendering>().capture();
        const Vec3 body = e.view->onScreen(e.part("torso").position);
        e.view->showBlank(true);
        CHECK(e.view->blank() && e.view->orbit().distance != view.distance);
        const Image blank = e.kernel.get<Rendering>().capture();
        CHECK(blank.pixels != shown.pixels);
        // Neither the mouse nor the keys of the model do anything but look around.
        const double across = e.view->orbit().across;
        e.drag(body, {body.x + 60, body.y, 0});
        CHECK(e.view->orbit().across != across && e.editor.selection().empty());
        CHECK(!e.view->key("a", false, false, false) && !e.view->key("x", false, false, false) && !e.view->selectAt(static_cast<int>(body.x), static_cast<int>(body.y)));
        e.view->editRig(true);
        e.drag(body, {body.x + 60, body.y, 0});
        CHECK(!e.view->bent());
        e.view->editRig(false);
        e.view->paintSkins(true);
        e.drag(body, {body.x + 60, body.y, 0});
        e.view->paintSkins(false);
        e.editor.select(std::nullopt);
        CHECK(e.view->key("home", false, false, false) && e.view->orbit().across == across);
        CHECK(writeModel(e.editor.model()) == writeModel(before));
        e.view->showBlank(false);
        CHECK(e.view->orbit().distance == view.distance && e.view->orbit().across == view.across);
        e.view->refresh();
        CHECK(e.kernel.get<Rendering>().capture().pixels == shown.pixels);
    });

    test("physics in the animate layer can be shown at any moment, and undone", [] {
        Editing e;
        const auto seen = [&](double seconds) {
            e.view->goTo(seconds);
            e.view->refresh();
            return e.kernel.get<Rendering>().capture().pixels;
        };
        e.view->animate(true);
        e.view->clips.start({.name = "drop", .length = 2});
        e.view->showPhysics(true);
        CHECK(e.view->physicsShown() && e.view->previewing());
        CHECK(seen(0) == seen(1)); // all hard and stiff, so nothing happens
        // What the parts are made of.
        e.editor.select(e.index("left arm"));
        const Substance jelly{.softness = 70, .springsBack = 100, .wobble = 80, .hold = Hold::loose};
        e.view->setSubstance(jelly);
        CHECK(e.part("left arm").substance == jelly && e.part("head").substance == Substance{});
        CHECK(e.editor.canUndo());
        // A fall and a ball. Going back shows the same moment again.
        e.view->clips.setHappening({.fall = 1, .hit = Happening::Hit::left, .hitTime = 0.6});
        const auto start = seen(0), middle = seen(0.4), late = seen(1.5);
        CHECK(start != middle && middle != late);
        CHECK(seen(0.4) == middle && seen(0) == start);
        // Playing shows the same as the slider.
        e.view->goTo(0);
        e.view->play(true);
        for (int i = 0; i < 24; ++i) e.view->advance(1.0 / 60);
        e.view->refresh();
        CHECK(e.kernel.get<Rendering>().capture().pixels == middle);
        // The model itself does not move, and everything can be undone.
        e.view->clips.undo();
        CHECK(!e.view->clips.clip().happening.any());
        e.editor.undo();
        e.view->refresh();
        CHECK(e.part("left arm").substance == Substance{} && seen(0) == seen(1));
        e.view->showPhysics(false);
        CHECK(!e.view->physicsShown() && !e.view->previewing());
    });

    test("physics is painted with a brush, on both sides, and undone", [] {
        Editing e;
        int changes = 0;
        e.view->onSoftChange = [&] { ++changes; };
        e.view->animate(true);
        e.view->paintPhysics(true);
        CHECK(!e.view->paintingPhysics()); // only on the physics page
        e.view->showPhysics(true);
        e.view->paintPhysics(true);
        const auto seen = [&] {
            e.view->refresh();
            return e.kernel.get<Rendering>().capture().pixels;
        };
        const auto bare = seen();
        e.view->softBrush = {.value = 60, .strength = 100};
        e.view->softSize = 12;
        const Vec3 at = e.part("torso").position, half = times(e.part("torso").size, 0.5);
        const Vec3 from{at.x - half.x * 0.5, at.y - half.y * 0.4, at.z - half.z}, to{at.x - half.x * 0.5, at.y - half.y * 0.6, at.z - half.z};
        const auto softAt = [&](const std::string& name, double x, double y, double z) { return SoftPaint::at(softPaintOf(e.part(name).substance).softness, {x, y, z}); };
        e.drag(e.view->onScreen(from), e.view->onScreen(to));
        CHECK(changes == 1 && e.part("torso").substance.paint && e.editor.selectedPart()->name == "torso");
        CHECK(close(softAt("torso", -0.25, -0.25, -0.5), 60, 1) && close(softAt("torso", 0.25, -0.25, -0.5), 60, 1)); // the other side too
        CHECK(softAt("torso", 0, 0.5, -0.5) == 0 && softAt("torso", -0.25, 0.4, 0.5) == 0);
        const auto painted = seen();
        CHECK(painted != bare);
        // Side by side parts, and only one side.
        e.drag(e.view->onScreen(e.part("left arm").position), e.view->onScreen(e.part("left arm").position));
        CHECK(e.part("left arm").substance.paint && e.part("right arm").substance.paint && changes == 2);
        e.editor.undo();
        CHECK(!e.part("left arm").substance.paint && !e.part("right arm").substance.paint && e.part("torso").substance.paint);
        e.view->softBothSides = false;
        e.drag(e.view->onScreen(e.part("left arm").position), e.view->onScreen(e.part("left arm").position));
        CHECK(e.part("left arm").substance.paint && !e.part("right arm").substance.paint);
        e.editor.undo();
        // Wobble has its own paint, and its own picture.
        e.view->softBrush.what = SoftBrush::What::wobble;
        CHECK(seen() != painted);
        const auto softness = e.part("torso").substance.paint->softness;
        e.view->softBrush.value = 90;
        e.drag(e.view->onScreen(from), e.view->onScreen(from));
        CHECK(e.part("torso").substance.paint->softness == softness && close(SoftPaint::at(e.part("torso").substance.paint->jiggle, {-0.25, -0.2, -0.5}), 90, 25));
        // Smoothing makes it more even.
        e.view->softBrush = {.strength = 100, .smooth = true};
        const double most = *std::max_element(softness.begin(), softness.end());
        for (int i = 0; i < 6; ++i) e.drag(e.view->onScreen(from), e.view->onScreen(to));
        CHECK(softAt("torso", -0.25, -0.25, -0.5) < most - 5);
        // Playing shows the physics, and a press goes back to the paint.
        e.view->play(true);
        CHECK(!e.view->clips.clip().happening.any() && e.view->playing());
        e.press(e.view->onScreen(from), true);
        e.press(e.view->onScreen(from), false);
        CHECK(!e.view->playing() && e.view->paintingPhysics());
        // The whole part at once, and files keep all of it.
        e.view->softBrush = {.value = 35};
        e.view->fillPhysics();
        CHECK(softAt("torso", 0.5, 0.5, 0.5) == 35);
        const Model again = parseModel(writeModel(e.editor.model()), "test");
        const auto &kept = again.parts[e.index("torso")].substance.paint, &had = e.part("torso").substance.paint;
        CHECK(kept && kept->softness == had->softness);
        e.view->clearPhysics();
        CHECK(!e.part("torso").substance.paint);
        e.view->showPhysics(false);
        CHECK(!e.view->paintingPhysics());
    });

    test("a wave goes along a tail as time goes by", [] {
        const Model lizard = loadModel(root / "base-models/enemy/AI_Block_Base_Lizard_11.txt", "lizard");
        const Rig rig = rigOf(lizard, {});
        const auto& walk = *std::find_if(usualClips().begin(), usualClips().end(), [](const Clip& clip) { return clip.name == "walk"; });
        // When each joint is bent furthest to one side.
        std::vector<double> peaks;
        for (const char* name : {"tail", "tail joint 2", "tail joint 3", "tail joint 4", "tail joint 5"}) {
            double most = -1000, when = 0;
            for (int i = 0; i < 200; ++i) {
                const double time = 0.3 + walk.length * i / 200;
                if (const double turn = poseAt(walk, time, rig).at(name).turn.y; turn > most) most = turn, when = time;
            }
            CHECK(close(most, 14, 0.1));
            peaks.push_back(when);
        }
        for (std::size_t i = 1; i < peaks.size(); ++i) CHECK(close(peaks[i] - peaks[i - 1], walk.length * 0.6 / 4, 0.01));
        // It repeats without a jump.
        for (const char* name : {"tail joint 3", "tail joint 5"}) CHECK(close(poseAt(walk, walk.length - 1e-6, rig).at(name).turn.y, poseAt(walk, walk.length, rig).at(name).turn.y, 0.01));
        // What is written in a file comes back.
        const Model again = parseModel(writeModel(withJoints(lizard)), "again");
        CHECK(again.parts.back().bendsWith == "tail" && again.parts.back().wave);
    });

    return failures == 0 ? 0 : 1;
}
