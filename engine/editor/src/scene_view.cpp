// Made by AI
#include "accursed/editor/scene_view.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <numbers>
#include <utility>

#include "accursed/blocks/blocks.hpp"
#include "accursed/editor/model_editor.hpp"
#include "accursed/game/engine_modules.hpp"
#include "accursed/input/input.hpp"
#include "accursed/rigging/rigging.hpp"
#include "accursed/world/geometry.hpp"

namespace accursed {

namespace fs = std::filesystem;

namespace {

using namespace geometry;

// ---- Numbers worth changing ----
constexpr double turnPerPixel = 0.4;             // degrees
constexpr double closest = 1, furthest = 400;    // of the camera, in meters
constexpr double handleLength = 80;              // pixels
constexpr double pickReach = 9;                  // pixels
constexpr double groundPull = 0.4;               // meters. This close to the ground, something stands on it
constexpr double smallestSize = 0.05;            // meters
constexpr double noBody = 0.5;                   // how large lights and invisible things look
constexpr int dragStart = 3;                     // pixels before a click becomes a drag
constexpr std::size_t mostUndo = 200;
constexpr Color selectedColor{1.0f, 0.85f, 0.2f}, unseenColor{0.55f, 0.75f, 1.0f}, lightColor{1.0f, 0.95f, 0.6f}, placeColor{0.45f, 1.0f, 0.55f};
constexpr Color digColor{1.0f, 0.45f, 0.4f};
constexpr Color alsoColor{1.0f, 0.62f, 0.25f}; // selected, but not the last one
constexpr const char* groupKey = "group";
constexpr const char* lockedText = "This is locked. Uncheck Locked to change it";
constexpr std::array<Color, 3> axisColors{{{0.90f, 0.30f, 0.33f}, {0.50f, 0.80f, 0.25f}, {0.30f, 0.55f, 0.95f}}};
constexpr std::array<const char*, 3> axisNames{"x", "y", "z"};

Vec3 axisOf(int d) { return {d == 0 ? 1.0 : 0.0, d == 1 ? 1.0 : 0.0, d == 2 ? 1.0 : 0.0}; }
double length(const Vec3& v) { return std::sqrt(dot(v, v)); }

LookPart bar(const Vec3& a, const Vec3& b, double thick, const Color& color) {
    const Vec3 way = minus(b, a);
    const double long_ = length(way);
    Rotation turned;
    if (long_ > 1e-9) {
        turned.z = times(way, 1 / long_);
        turned.x = unit(cross(std::abs(turned.z.y) > 0.9 ? Vec3{1, 0, 0} : Vec3{0, 1, 0}, turned.z));
        turned.y = cross(turned.z, turned.x);
    }
    return {times(plus(a, b), 0.5), turnOf(turned), {thick, thick, long_ + thick}, color, nullptr, false};
}

// A name that no group has yet.
std::string freeGroup(const SceneText& text, const std::string& wanted) {
    std::string name = wanted;
    const auto taken = [&] {
        for (const auto& section : text.sections()) {
            if (text.get(section.line, groupKey) == name) return true;
        }
        return false;
    };
    for (int number = 2; taken(); ++number) name = wanted + " " + std::to_string(number);
    return name;
}

Rotation around(int axis, double degrees) {
    Turn turn;
    (axis == 0 ? turn.x : axis == 1 ? turn.y : turn.z) = degrees;
    return rotation(turn);
}

} // namespace

// ---- What can be placed. To add something to the list, add a line here. ----

std::vector<NewThing> thingsToPlace(const fs::path& game, bool flat) {
    std::vector<NewThing> all;
    all.push_back({"Shapes", "Box", "object", "box", {{"size", "1, 1, 1"}, {"color", "#A8ACB8"}, {"body", "still"}}, {1, 1, 1}});
    all.push_back({"Shapes", "Floor", "object", "floor", {{"size", flat ? "10, 1, 1" : "10, 0.5, 10"}, {"color", "#7C8A6E"}, {"body", "still"}}, flat ? Vec3{10, 1, 1} : Vec3{10, 0.5, 10}});
    all.push_back({"Shapes", "Crate to push", "object", "crate", {{"size", "0.9, 0.9, 0.9"}, {"color", "#B98A4B"}, {"body", "moving"}}, {0.9, 0.9, 0.9}});
    all.push_back({"Shapes", "Light", "light", "light", {{"color", "#FFE2B0"}, {"reach", "8"}}, {noBody, noBody, noBody}});

    std::vector<Section> shared;
    try {
        shared = parseText(readTextFile(game / "game.txt", "game.txt"), "game.txt");
    } catch (const std::exception&) {
        // The scene itself tells what is wrong.
    }
    const auto sizeOf = [&](const std::string& model) {
        try {
            return boundsOf(loadModel(game / "models" / toPath(model + ".txt"), model)).size();
        } catch (const std::exception&) {
            return Vec3{1, 1, 1};
        }
    };
    bool ownPlayer = false;
    for (const auto& section : shared) {
        if (section.kind != "template") continue;
        NewThing thing{"Templates", section.name, "object", section.name, {{"template", section.name}}, {1, 1, 1}};
        for (const auto& setting : section.settings) {
            if (setting.key == "controls" && lowercase(setting.value) == "player") ownPlayer = true;
            if (setting.key == "model") thing.size = sizeOf(setting.value);
        }
        Fields fields(section);
        if (fields.find("size")) thing.size = fields.vector("size", thing.size);
        all.push_back(std::move(thing));
    }
    for (const auto& saved : savedModels(game)) {
        const ModelKind& kind = modelKinds()[saved.kind];
        const std::string model = kind.folder + "/" + saved.name;
        NewThing thing{kind.title, saved.name, "object", saved.name, {{"model", model}}, sizeOf(model)};
        if (kind.folder == "player") thing.settings.insert(thing.settings.end(), {{"controls", "npc"}, {"wanders", "4"}});
        else if (kind.folder == "enemy") thing.settings.insert(thing.settings.end(), {{"controls", "npc"}, {"wanders", "6"}, {"chases", "8"}});
        else if (kind.folder != "item") thing.settings.emplace_back("body", "still");
        if (kind.folder == "player" && !std::exchange(ownPlayer, true)) {
            all.push_back({"Shapes", "Player", "object", "player", {{"model", model}, {"controls", "player"}}, thing.size});
        }
        all.push_back(std::move(thing));
    }
    if (!ownPlayer) all.push_back({"Shapes", "Player", "object", "player", {{"size", "0.8, 1.8, 0.8"}, {"color", "orange"}, {"controls", "player"}}, {0.8, 1.8, 0.8}});
    return all;
}

// ---- The camera ----

class SceneView::EditorCamera final : public Camera {
public:
    explicit EditorCamera(std::shared_ptr<const Sees> sees) : sees_(std::move(sees)) {}
    CameraView look(Vec3) const override {
        if (sees_->free || !sees_->usual) return viewFrom(sees_->orbit);
        CameraView view = sees_->usual->look(sees_->orbit.focus);
        if (view.heightShown > 0) view.heightShown *= sees_->zoom;
        else view.eye = plus(sees_->orbit.focus, times(minus(view.eye, sees_->orbit.focus), sees_->zoom));
        return view;
    }

private:
    std::shared_ptr<const Sees> sees_;
};

CameraView SceneView::view() const { return EditorCamera(sees_).look({}); }

Vec3 SceneView::onScreen(const Vec3& place) const {
    const CameraView seen = view();
    const WindowSize size = kernel_.get<Platform>().windowSize();
    const Vec3 from = minus(place, seen.eye);
    const double ahead = dot(from, seen.forward);
    const double scale = seen.heightShown > 0 ? size.height / seen.heightShown
                                              : size.height / 2.0 / std::tan(seen.angleShown * std::numbers::pi / 360) / std::max(ahead, 1e-6);
    return {size.width / 2.0 + dot(from, seen.right) * scale, size.height / 2.0 - dot(from, seen.up) * scale, seen.heightShown > 0 ? 1 : ahead};
}

double SceneView::unitsPerPixel(const Vec3& at) const {
    const CameraView seen = view();
    const double height = std::max(kernel_.get<Platform>().windowSize().height, 1);
    if (seen.heightShown > 0) return seen.heightShown / height;
    return std::max(dot(minus(at, seen.eye), seen.forward), 0.1) * std::tan(seen.angleShown * std::numbers::pi / 360) * 2 / height;
}

// ---- Opening ----

SceneView::SceneView(const fs::path& game, const std::string& scene, void* inside, std::function<GameExtras()> extras, bool visible) : game_(game), scene_(scene) {
    now_.text = saved_ = SceneText(readTextFile(file(), toText(file().filename())));
    addEngineModules(kernel_, {.game = game,
                               .window = {.title = scene, .width = 640, .height = 400, .visible = visible, .inside = inside},
                               .captions = false,
                               .sound = "silent",
                               .extras = [this, given = std::move(extras)] {
                                   GameExtras all = given ? given() : GameExtras{};
                                   all.start = scene_;
                                   all.scenes[scene_] = (next_ ? *next_ : now_).text.text();
                                   return all;
                               },
                               .still = true});
    chooseModules(kernel_, readGameInfo(game));
    auto& messages = kernel_.messages();
    enters_ = messages.subscribe<SceneEntered>([this](const SceneEntered&) { entered(); });
    buttons_ = messages.subscribe<MouseButtonChanged>([this](const MouseButtonChanged& button) { press(button); });
    moves_ = messages.subscribe<MouseMoved>([this](const MouseMoved& to) { moved(to.x, to.y); });
    wheel_ = messages.subscribe<MouseWheelTurned>([this](const MouseWheelTurned& wheel) {
        if (stroke_ && (buildShape == BuildShape::box || buildShape == BuildShape::walls)) {
            stroke_->tall = std::clamp(stroke_->tall + (wheel.steps > 0 ? 1 : -1), -63, 63);
            shapeStroke();
            return tell();
        }
        const double nearer = std::pow(0.88, wheel.steps);
        sees_->orbit.distance = std::clamp(sees_->orbit.distance * nearer, closest, furthest);
        sees_->zoom = std::clamp(sees_->zoom * nearer, 0.1, 20.0);
        dirty_ = true;
    });
    kernel_.start();
    kernel_.get<Input>().onlyPresses(true);
    entered();
}

fs::path SceneView::file() const { return game_ / "scenes" / toPath(scene_ + ".txt"); }

void SceneView::entered() {
    const Scene* scene = kernel_.get<World>().findScene(scene_);
    if (!scene || project().currentScene() != scene_) return;
    const Environment& environment = scene->environment();
    const bool height = environment.style && environment.style->thirdDirection == "height";
    const bool deep = environment.space->limit(Vec3{0, 0, 1}).z == 1;
    kind_ = height ? Kind::tall : environment.style ? Kind::deep : deep ? Kind::open : Kind::flat;
    const SceneData& data = project().game().scenes.at(scene_);
    auto& rendering = kernel_.get<Rendering>();
    sees_->free = kind_ == Kind::open;
    std::string usual = data.camera;
    if (usual.empty()) usual = environment.names.rendering == "style-camera" && environment.style ? environment.style->camera : environment.names.rendering;
    try {
        sees_->usual = rendering.cameras().make(usual);
    } catch (const std::exception&) {
        sees_->usual.reset(); // the free camera works for everything
    }
    if (!std::exchange(looked_, true)) {
        sees_->orbit = {.focus = data.lookAt, .across = 0, .down = 30, .distance = 16};
        if (const ObjectId player = project().player(); player != 0) sees_->orbit.focus = scene->placement(player).position;
        else if (const Landscape* ground = landscape(); ground && data.lookAt == Vec3{}) sees_->orbit.focus.y = ground->surface(0, 0);
    }
    if (!rendering.cameras().has("scene editor")) rendering.cameras().add("scene editor", [sees = sees_] { return std::make_unique<EditorCamera>(sees); });
    rendering.show(scene_, "scene editor");
    marks_ = marks_ != 0 && scene->has(marks_) ? marks_ : 0;
    dirty_ = true;
}

const Landscape* SceneView::landscape() const {
    const BlockGrid* grid = kernel_.get<Blocks>().find(scene_);
    return grid ? &grid->landscape() : nullptr;
}
bool SceneView::hasGround() const { return landscape() != nullptr; }

// ---- Changing the text ----

void SceneView::update() {
    const double now = kernel_.get<Platform>().secondsSinceStart();
    update(std::min(now - std::exchange(lastTime_, now), 0.1));
}

void SceneView::update(double seconds) {
    const Vec3 focus = sees_->orbit.focus;
    kernel_.get<Rendering>().lookAt(focus);
    if (hasGround()) kernel_.get<Blocks>().lookAt(scene_, focus);
    kernel_.update(seconds);
    if ((next_ || again_) && stroke_) cancelStroke();
    if (next_ || again_) {
        // Marks belong to the scene, and that is made again.
        if (Scene* scene = kernel_.get<World>().findScene(scene_); scene && marks_ != 0 && scene->has(marks_)) scene->remove(marks_);
        marks_ = 0;
        kernel_.get<Project>().reload();
        kernel_.update(0);
        again_ = false;
        const std::string problem = project().problem();
        if (next_ && problem.empty()) {
            now_ = *std::exchange(next_, std::nullopt);
            chosen_ = now_.chosen;
            std::erase_if(chosen_, [&](int heading) { return heading <= 0 || !now_.text.has(heading); });
            if (std::exchange(follow_, false) && selectedObject()) begin(SceneTool::move, -1, true, true);
        } else if (next_) {
            // The game does not work this way, so everything stays as it was.
            next_.reset();
            follow_ = false;
            if (!before_.empty() && before_.back().text == now_.text) before_.pop_back();
            kernel_.get<Project>().reload();
            kernel_.update(0);
            said_ = problem;
        } else if (!problem.empty()) said_ = problem;
        drag_ = drag_ && drag_->modal ? drag_ : std::nullopt;
        dirty_ = true;
        tell();
    }
    if (dirty_) drawMarks();
}

void SceneView::showNext(Step next) {
    next_ = std::move(next);
    said_.clear();
}

void SceneView::change(SceneText text, std::optional<int> select) { changeTo(std::move(text), select ? std::vector<int>{*select} : next_ ? next_->chosen : chosen_); }

void SceneView::changeTo(SceneText text, std::vector<int> chosen) {
    const SceneText& latest = next_ ? next_->text : now_.text;
    if (text == latest) return;
    Step last = next_ ? *next_ : Step{now_.text, chosen_};
    before_.push_back(std::move(last));
    if (before_.size() > mostUndo) before_.erase(before_.begin());
    after_.clear();
    showNext({std::move(text), std::move(chosen)});
}

void SceneView::undo() {
    if (stroke_) return cancelStroke();
    if (drag_) return cancel();
    if (before_.empty() || next_) return;
    after_.push_back({now_.text, chosen_});
    showNext(before_.back());
    before_.pop_back();
}

void SceneView::redo() {
    if (after_.empty() || next_ || drag_ || stroke_) return;
    before_.push_back({now_.text, chosen_});
    showNext(after_.back());
    after_.pop_back();
}

void SceneView::save() {
    saveText(file(), now_.text.text());
    saved_ = now_.text;
    tell();
}

void SceneView::lookAtDisk() {
    try {
        const SceneText there(readTextFile(file(), toText(file().filename())));
        if (there == saved_) return;
        if (changed()) {
            said_ = "This scene was also changed somewhere else. Saving here replaces that";
            return tell();
        }
        saved_ = there;
        before_.push_back({now_.text, chosen_});
        after_.clear();
        showNext({there, {}});
    } catch (const std::exception&) {
        // It is gone. Saving brings it back.
    }
}

void SceneView::refresh() { again_ = true; }

// ---- The selected thing ----

const PlacedObject* SceneView::object(int heading) const {
    const std::string kind = now_.text.kind(heading);
    if (kind != "object" && kind != "light") return nullptr;
    for (const auto& each : project().objects()) {
        // Parts that mods add come from files of their own.
        if (each.data->line == heading && each.data->file == project().game().scenes.at(scene_).file) return &each;
    }
    return nullptr;
}

void SceneView::select(std::vector<int> headings) {
    if (headings == chosen_) return;
    if (drag_) cancel();
    chosen_ = std::move(headings);
    said_.clear();
    dirty_ = true;
    tell();
}

std::vector<int> SceneView::withGroup(int heading) const {
    const auto group = now_.text.get(heading, groupKey);
    std::vector<int> all;
    if (group) {
        for (const auto& section : now_.text.sections()) {
            if (section.line != heading && (section.kind == "object" || section.kind == "light") && now_.text.get(section.line, groupKey) == group) all.push_back(section.line);
        }
    }
    all.push_back(heading);
    return all;
}

void SceneView::pick(int heading, bool more) {
    const auto all = withGroup(heading);
    if (!more) return select(all);
    std::vector<int> now = chosen_;
    const bool there = std::find(now.begin(), now.end(), heading) != now.end();
    std::erase_if(now, [&](int each) { return std::find(all.begin(), all.end(), each) != all.end(); });
    if (!there) now.insert(now.end(), all.begin(), all.end());
    select(std::move(now));
}

void SceneView::selectAll() {
    std::vector<int> all;
    for (const auto& section : now_.text.sections()) {
        if (object(section.line) && !locked(section.line)) all.push_back(section.line);
    }
    select(std::move(all));
}

void SceneView::boxSelect() {
    if (drag_) cancel();
    placing_.reset();
    boxing_.emplace();
    tell();
}

void SceneView::finishBox() {
    const BoxDrag box = *std::exchange(boxing_, std::nullopt);
    std::vector<int> all = box.more ? chosen_ : std::vector<int>{};
    for (const auto& each : project().objects()) {
        const int heading = each.data->line;
        if (object(heading) != &each || locked(heading)) continue;
        const Vec3 at = onScreen(boxOf(each).middle);
        if (at.z <= 0 || at.x < std::min(box.x, x_) || at.x > std::max(box.x, x_) || at.y < std::min(box.y, y_) || at.y > std::max(box.y, y_)) continue;
        for (const int one : withGroup(heading)) {
            if (std::find(all.begin(), all.end(), one) == all.end()) all.push_back(one);
        }
    }
    dirty_ = true;
    if (all == chosen_) tell();
    else select(std::move(all));
}

std::vector<int> SceneView::atEach(SceneText& text, const std::vector<int>& headings, const std::function<int(SceneText&, int)>& change) {
    // From the bottom up, so that a change never moves the ones that are still to come.
    std::vector<std::size_t> order(headings.size());
    for (std::size_t i = 0; i < order.size(); ++i) order[i] = i;
    std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) { return headings[a] > headings[b]; });
    std::vector<int> result(headings.size());
    for (std::size_t i = 0; i < order.size(); ++i) {
        const int lines = text.lines(), made = change(text, headings[order[i]]);
        for (std::size_t k = 0; k < i; ++k) {
            if (result[order[k]] > 0) result[order[k]] += text.lines() - lines;
        }
        result[order[i]] = made;
    }
    std::erase(result, 0);
    return result;
}

void SceneView::edit(const std::function<void(SceneText&, int)>& change) {
    if (chosen_.empty()) return;
    SceneText text = next_ ? next_->text : now_.text;
    auto now = atEach(text, next_ ? next_->chosen : chosen_, [&](SceneText& in, int heading) {
        change(in, heading);
        return heading;
    });
    changeTo(std::move(text), std::move(now));
}

void SceneView::set(const std::string& key, const std::string& value) {
    const auto last = next_ && !next_->chosen.empty() ? next_->chosen.back() : selected().value_or(0);
    edit([&](SceneText& text, int heading) {
        if (heading == last) text.set(heading, key, value);
    });
}

// Headings are the ones from before the change, because it starts at the bottom.
void SceneView::setAll(const std::string& key, const std::string& value, const std::function<bool(int)>& only) {
    edit([&](SceneText& text, int heading) {
        if (!locked(heading) && (!only || only(heading))) text.set(heading, key, value);
    });
}

void SceneView::moveTo(const std::string& position) {
    if (chosen_.size() < 2) return set("position", position);
    const PlacedObject* last = selectedObject();
    if (!last || next_) return;
    const Section one{.settings = {{"position", position, "", 0}}};
    Vec3 by;
    try {
        by = minus(Fields(one).vector("position", {}), last->data->placement.position);
    } catch (const std::exception& error) {
        said_ = error.what();
        return tell();
    }
    edit([&](SceneText& text, int heading) {
        const PlacedObject* thing = object(heading);
        if (thing && !locked(heading)) text.set(heading, "position", vectorText(plus(thing->data->placement.position, by), threeDirections()));
    });
}

void SceneView::stand(bool onGround) {
    if (next_) return;
    edit([&](SceneText& text, int heading) {
        const PlacedObject* thing = object(heading);
        if (!thing || locked(heading)) return;
        Vec3 at = thing->data->placement.position;
        at.y = onGround ? 0 : boxOf(*thing).middle.y;
        text.set(heading, "on ground", onGround ? "yes" : "no");
        text.set(heading, "position", vectorText(at, threeDirections()));
    });
}

void SceneView::lock(bool locks) {
    edit([&](SceneText& text, int heading) { text.set(heading, "locked", locks ? "yes" : ""); });
}

bool SceneView::isModel(int heading) const {
    const PlacedObject* thing = object(heading);
    return thing && thing->data->model;
}

void SceneView::group() {
    if (chosen_.size() < 2) {
        said_ = "Select more than one thing first. Shift and click adds one, and B draws a box around them";
        return tell();
    }
    const std::string name = freeGroup(now_.text, now_.text.name(chosen_.back()));
    edit([&](SceneText& text, int heading) { text.set(heading, groupKey, name); });
}

void SceneView::ungroup() {
    edit([](SceneText& text, int heading) { text.set(heading, groupKey, ""); });
}

bool SceneView::grouped() const {
    return std::any_of(chosen_.begin(), chosen_.end(), [&](int heading) { return now_.text.get(heading, groupKey).has_value(); });
}

void SceneView::rename(const std::string& name) {
    if (chosen_.empty() || name == now_.text.name(chosen_.back())) return;
    SceneText text = now_.text;
    text.rename(chosen_.back(), text.freeName(text.kind(chosen_.back()), name));
    change(std::move(text));
}

void SceneView::remove() {
    if (chosen_.empty()) return;
    drag_.reset();
    SceneText text = now_.text;
    auto left = atEach(text, chosen_, [&](SceneText& in, int heading) {
        if (locked(heading)) return heading;
        in.remove(heading);
        return 0;
    });
    if (left.size() == chosen_.size()) {
        said_ = lockedText;
        return tell();
    }
    changeTo(std::move(text), left);
    chosen_.clear();
    dirty_ = true;
}

void SceneView::duplicate() {
    if (chosen_.empty() || drag_) return;
    SceneText text = now_.text;
    std::map<std::string, std::string> groups; // the copies of a group are a group of their own
    auto made = atEach(text, chosen_, [&](SceneText& in, int heading) {
        const int copy = in.copy(heading, in.freeName(in.kind(heading), in.name(heading)));
        in.set(copy, "locked", "");
        if (const auto group = in.get(copy, groupKey)) {
            if (!groups.contains(*group)) groups[*group] = freeGroup(now_.text, *group);
            in.set(copy, groupKey, groups[*group]);
        }
        return copy;
    });
    changeTo(std::move(text), std::move(made));
    follow_ = true;
}

void SceneView::frameSelected() {
    std::optional<std::pair<Vec3, Vec3>> all;
    for (const int heading : chosen_) {
        const PlacedObject* one = object(heading);
        if (!one) continue;
        const Box box = boxOf(*one);
        const Vec3 half = times(box.size, 0.5), low = minus(box.middle, half), high = plus(box.middle, half);
        if (!all) all = {low, high};
        for (int d = 0; d < 3; ++d) {
            part(all->first, d) = std::min(part(all->first, d), part(low, d));
            part(all->second, d) = std::max(part(all->second, d), part(high, d));
        }
    }
    if (all) {
        sees_->orbit.focus = times(plus(all->first, all->second), 0.5);
        sees_->orbit.distance = std::clamp(length(minus(all->second, all->first)) * 2.5, 4.0, furthest);
    }
    dirty_ = true;
}

Vec3 SceneView::position() const {
    const PlacedObject* chosen = selectedObject();
    return drag_ && drag_->tool == SceneTool::move ? drag_->main().position : chosen ? chosen->data->placement.position : Vec3{};
}
Vec3 SceneView::middle() const {
    const PlacedObject* chosen = selectedObject();
    return chosen ? boxOf(*chosen).middle : Vec3{};
}
Vec3 SceneView::size() const {
    const PlacedObject* chosen = selectedObject();
    return chosen ? boxOf(*chosen).size : Vec3{};
}

SceneView::Box SceneView::boxOf(const PlacedObject& one) const {
    const Scene& scene = *kernel_.get<World>().findScene(scene_);
    Box box{{}, {noBody, noBody, noBody}, {}};
    if (!scene.has(one.id)) return box;
    const Placement& at = scene.placement(one.id);
    const ObjectData& data = *one.data;
    box.middle = at.position;
    box.turn = at.turn;
    if (data.model) {
        // A model stands on the bottom of its body, which can be another size.
        box.size = boundsOf(*data.model).size();
        const double body = data.look ? (kind_ == Kind::tall ? data.look->size.z : data.look->size.y) : box.size.y;
        const double lower = (box.size.y - body) / 2;
        if (kind_ == Kind::tall) box.size = swapUp(box.size);
        box.middle = plus(box.middle, apply(rotation(box.turn), times(up(), lower)));
        if (turnsAsCharacter(data)) {
            const Turn facing{0, data.facing.across, 0};
            box.turn = kind_ == Kind::tall ? swapUp(facing) : facing;
        }
    } else if (data.look) box.size = data.look->size;
    else if (data.body) box.size = data.body->size;
    return box;
}

int SceneView::turnAxis() const {
    const auto& style = kernel_.get<World>().findScene(scene_)->environment().style;
    if (style) return style->turnAxis == Axis::x ? 0 : style->turnAxis == Axis::y ? 1 : 2;
    return kind_ == Kind::flat ? 2 : 1;
}

double SceneView::snapped(double value) const {
    const double by = ctrl_ ? (step > 0 ? 0 : 0.5) : step;
    return by > 0 ? std::round(value / by) * by : value;
}

// ---- What is under the mouse ----

// How far along the sight a box begins, or nothing when it is missed.
std::optional<double> SceneView::hit(const Box& box, const Sight& sight, Vec3* normal) {
    const Rotation turned = rotation(box.turn);
    const Vec3 from = geometry::undo(turned, minus(sight.from, box.middle)), way = geometry::undo(turned, sight.direction);
    double first = -std::numeric_limits<double>::infinity(), last = -first;
    Vec3 side;
    for (int d = 0; d < 3; ++d) {
        const double half = std::max(part(box.size, d) / 2, 0.02), at = part(from, d), go = part(way, d);
        if (std::abs(go) < 1e-12) {
            if (std::abs(at) > half) return std::nullopt;
            continue;
        }
        const double in = (-half * (go > 0 ? 1 : -1) - at) / go, out = (half * (go > 0 ? 1 : -1) - at) / go;
        if (in > first) {
            first = in;
            side = times(axisOf(d), go > 0 ? -1 : 1);
        }
        last = std::min(last, out);
    }
    if (first > last) return std::nullopt;
    if (normal) *normal = apply(turned, side);
    return first;
}

std::optional<double> SceneView::hitGround(const Sight& sight) const {
    const BlockGrid* grid = kernel_.get<Blocks>().find(scene_);
    if (!grid || kind_ != Kind::open) return std::nullopt;
    const auto found = firstBlock(*grid, sight.from, sight.direction, 300);
    if (!found) return std::nullopt;
    const Box block{{static_cast<double>(found->block.x), found->block.y + 0.5, static_cast<double>(found->block.z)}, {1, 1, 1}, {}};
    return hit(block, sight);
}

std::optional<int> SceneView::under(int x, int y) const {
    const Sight sight = kernel_.get<Rendering>().sightAt(x + 0.5, y + 0.5);
    const bool flat = view().heightShown > 0;
    const auto ground = hitGround(sight);
    std::optional<int> best;
    double nearest = std::numeric_limits<double>::infinity(), smallest = nearest;
    for (const auto& each : project().objects()) {
        if (!object(each.data->line) || locked(each.data->line)) continue;
        const Box box = boxOf(each);
        const auto at = hit(box, sight);
        if (!at || (!flat && *at < 0) || (ground && *at > *ground + 0.01)) continue;
        // In a flat view many things can be at the same place, and the smallest is the hardest to reach.
        const double area = kind_ == Kind::flat ? box.size.x * box.size.y : 0;
        if (area > smallest || (area == smallest && *at >= nearest)) continue;
        smallest = area;
        nearest = *at;
        best = each.data->line;
    }
    if (kind_ != Kind::flat || best) return best;
    return std::nullopt;
}

std::optional<Vec3> SceneView::onPlane(int x, int y, const Vec3& through, const Vec3& normal) const {
    const Sight sight = kernel_.get<Rendering>().sightAt(x + 0.5, y + 0.5);
    const double facing = dot(sight.direction, normal);
    if (std::abs(facing) < 0.02) return std::nullopt;
    const double far_ = dot(minus(through, sight.from), normal) / facing;
    if (view().heightShown <= 0 && (far_ < 0 || far_ > 2000)) return std::nullopt;
    return plus(sight.from, times(sight.direction, far_));
}

// ---- The mouse and the keys ----

void SceneView::setTool(SceneTool tool) {
    if (drag_) cancel();
    tool_ = tool;
    dirty_ = true;
    tell();
}

void SceneView::place(std::optional<NewThing> thing) {
    if (busy()) cancel();
    placing_ = std::move(thing);
    if (building()) chosen_.clear();
    said_.clear();
    dirty_ = true;
    tell();
}

bool SceneView::key(const std::string& name, bool shift, bool ctrl) {
    ctrl_ = ctrl;
    shift_ = shift;
    if (boxing_ || stroke_) {
        if (name == "escape") cancel();
        return true;
    }
    if (building() && name == "r" && !ctrl) {
        if (hasGround() && kind_ == Kind::open) blockTurn_ = after(blockTurn_, blockTurn(shift && placing_->kind == "build block" ? Turn{90, 0, 0} : Turn{0, 90, 0}));
        dirty_ = true;
        tell();
        return true;
    }
    if (drag_ && (name == "x" || name == "y" || name == "z")) {
        const int axis = name[0] - 'x';
        if (drag_->tool != SceneTool::turn && (drag_->tool == SceneTool::move || drag_->items.size() == 1) && (axis < 2 || threeDirections())) {
            drag_->axis = drag_->axis == axis ? -1 : axis;
            dragTo(x_, y_);
        }
        return true;
    }
    if (name == "escape") {
        if (drag_) cancel();
        else if (placing_) place(std::nullopt);
        else select(std::vector<int>{});
        return true;
    }
    if (name == "enter" && drag_) {
        finish();
        return true;
    }
    if (name == "g" && ctrl && !drag_) {
        shift ? ungroup() : group();
        return true;
    }
    if (drag_ || ctrl) return false;
    if (name == "a" || name == "b") {
        name == "a" ? selectAll() : boxSelect();
        return true;
    }
    if (name == "g" || name == "r" || name == "s") {
        const SceneTool tool = name == "g" ? SceneTool::move : name == "r" ? SceneTool::turn : SceneTool::resize;
        if (selectedObject()) begin(tool, -1, true);
        return true;
    }
    if (name == "d" && shift) duplicate();
    else if (name == "x" || name == "delete") remove();
    else if (name == "f" || name == "num.") frameSelected();
    else if (name == "left" || name == "right" || name == "up" || name == "down") {
        const CameraView seen = view();
        const double far_ = unitsPerPixel(sees_->orbit.focus) * 60;
        Vec3 ahead = kind_ == Kind::open ? Vec3{seen.forward.x, 0, seen.forward.z} : kind_ == Kind::tall ? Vec3{0, 1, 0} : Vec3{0, 1, 0};
        ahead = length(ahead) > 1e-6 ? unit(ahead) : seen.up;
        const Vec3 way = name == "left" ? times(seen.right, -1) : name == "right" ? seen.right : name == "up" ? ahead : times(ahead, -1);
        sees_->orbit.focus = plus(sees_->orbit.focus, times(way, far_));
        dirty_ = true;
    } else return false;
    return true;
}

void SceneView::press(const MouseButtonChanged& button) {
    x_ = button.x;
    y_ = button.y;
    shift_ = button.shift;
    if (boxing_) {
        if (button.button != MouseButton::left) {
            if (button.down) cancel();
        } else if (button.down) boxing_ = BoxDrag{true, button.shift, button.x, button.y};
        else if (boxing_->pressed) finishBox();
        dirty_ = true;
        return;
    }
    if (!button.down) {
        if (looking_ != Looking::no && button.button == lookButton_) {
            looking_ = Looking::no;
            // A click on nothing, and not a turn of the camera.
            if (!lookMoved_ && button.button == MouseButton::left) select(std::vector<int>{});
            if (!lookMoved_ && button.button == MouseButton::right && onMenu) onMenu(button.x, button.y);
        } else if (stroke_ && button.button == MouseButton::left) finishStroke();
        else if (drag_ && !drag_->modal && button.button == MouseButton::left) finish();
        return;
    }
    if (looking_ != Looking::no) return;
    if (stroke_) {
        if (button.button == MouseButton::right) cancel();
        return;
    }
    if (drag_) {
        if (button.button == MouseButton::left) finish();
        else if (button.button == MouseButton::right) cancel();
        return;
    }
    const auto look = [&](bool slides) {
        looking_ = slides || !sees_->free ? Looking::sliding : Looking::turning;
        lookButton_ = button.button;
        lookMoved_ = false;
    };
    if (button.button == MouseButton::middle) return look(button.shift);
    if (button.button == MouseButton::right) {
        if (placing_) return place(std::nullopt);
        if (const auto there = under(button.x, button.y); there && std::find(chosen_.begin(), chosen_.end(), *there) == chosen_.end()) pick(*there, false);
        return look(button.shift);
    }
    if (button.button != MouseButton::left) return;
    if (building()) return beginStroke(button.x, button.y);
    if (placing_) return putDown(button.x, button.y);
    if (const int handle = handleUnder(button.x, button.y); handle >= 0) return begin(tool_, handle, false);
    const auto there = under(button.x, button.y);
    if (!there) return look(button.shift);
    if (button.shift) return pick(*there, true);
    // Dragging one of several takes all of them along.
    if (const auto now = std::find(chosen_.begin(), chosen_.end(), *there); now == chosen_.end()) pick(*there, false);
    else std::rotate(now, now + 1, chosen_.end());
    dirty_ = true;
    if (selectedObject()) begin(tool_, -1, false);
    if (!drag_) tell();
}

void SceneView::moved(int x, int y) {
    const int acrossBy = x - std::exchange(x_, x), downBy = y - std::exchange(y_, y);
    if (looking_ != Looking::no) {
        if (acrossBy != 0 || downBy != 0) lookMoved_ = true;
        if (looking_ == Looking::turning) {
            sees_->orbit.across = std::remainder(sees_->orbit.across + acrossBy * turnPerPixel, 360.0);
            sees_->orbit.down = std::clamp(sees_->orbit.down + downBy * turnPerPixel, -89.0, 89.0);
        } else {
            const CameraView seen = view();
            const double by = unitsPerPixel(sees_->orbit.focus);
            Vec3 way = plus(times(seen.right, -acrossBy * by), times(seen.up, downBy * by));
            if (kind_ == Kind::tall) way = {way.x, downBy * by * 1.4, 0}; // along the ground
            sees_->orbit.focus = plus(sees_->orbit.focus, way);
        }
        dirty_ = true;
        return;
    }
    if (stroke_) strokeTo(x, y);
    else if (drag_) dragTo(x, y);
    else if (placing_ || boxing_) dirty_ = true;
}

// ---- Moving, turning and resizing ----

void SceneView::begin(SceneTool tool, int axis, bool modal, bool added) {
    if (next_) return;
    Drag drag{.tool = tool, .axis = axis, .modal = modal, .added = added, .x = x_, .y = y_};
    std::optional<std::pair<Vec3, Vec3>> room;
    for (const int heading : chosen_) {
        const PlacedObject* one = object(heading);
        if (!one || locked(heading)) continue;
        const ObjectData& data = *one->data;
        Item item{.heading = heading, .object = one->data, .start = boxOf(*one)};
        for (const auto& each : project().objects()) {
            if (each.data == one->data || (each.data->line == data.line && each.data->file == data.file)) item.copies.push_back(each.id);
        }
        item.position = data.placement.position;
        item.turn = turnsAsCharacter(data) ? Vec3{data.facing.up, data.facing.across, data.facing.lean} : Vec3{data.placement.turn.x, data.placement.turn.y, data.placement.turn.z};
        item.size = data.look ? data.look->size : data.body ? data.body->size : item.start.size;
        if (!room) room = {item.start.middle, item.start.middle};
        for (int d = 0; d < 3; ++d) {
            part(room->first, d) = std::min(part(room->first, d), part(item.start.middle, d));
            part(room->second, d) = std::max(part(room->second, d), part(item.start.middle, d));
        }
        drag.items.push_back(std::move(item));
    }
    if (drag.items.empty()) {
        if (!chosen_.empty()) said_ = lockedText;
        return tell();
    }
    drag.pivot = times(plus(room->first, room->second), 0.5);
    const Vec3 middle = drag.main().start.middle;
    drag.grabbed = onPlane(x_, y_, middle, floor()).value_or(middle);
    drag_ = std::move(drag);
    said_.clear();
    dirty_ = true;
    tell();
}

void SceneView::dragTo(int x, int y) {
    Drag& drag = *drag_;
    if (!drag.moved && !drag.modal && std::hypot(x - drag.x, y - drag.y) < dragStart) return;
    drag.moved = true;
    const bool several = drag.items.size() > 1;
    const Vec3 centre = onScreen(drag.pivot);
    const auto from = std::pair{drag.x - centre.x, drag.y - centre.y}, to = std::pair{x - centre.x, y - centre.y};
    // Where something is after the whole selection turned or grew.
    const auto along = [&](Item& item, const Vec3& offset) {
        if (!several) return;
        const Vec3 start = item.object->placement.position;
        Vec3 by = minus(offset, minus(item.start.middle, drag.pivot));
        if (standing(*item.object)) by.y = 0;
        item.position = kernel_.get<World>().findScene(scene_)->limited(plus(start, by));
    };
    if (drag.tool == SceneTool::move) moveTo(x, y);
    else if (drag.tool == SceneTool::turn) {
        // Around the middle, as seen from here.
        const int axis = turnAxis();
        double degrees = (std::atan2(to.second, to.first) - std::atan2(from.second, from.first)) * 180 / std::numbers::pi;
        if (dot(view().forward, axisOf(axis)) < 0) degrees = -degrees;
        const double by = ctrl_ ? 1 : turnStep, exact = degrees;
        if (by > 0) degrees = std::round(degrees / by) * by;
        const Rotation turned = around(axis, degrees);
        for (Item& item : drag.items) {
            if (turnsAsCharacter(*item.object)) {
                const double across = item.object->facing.across, more = several ? degrees : exact;
                const double now = across + (kind_ == Kind::tall ? -more : more);
                item.turn.y = std::remainder(several || by <= 0 ? now : std::round(now / by) * by, 360.0);
            } else {
                const Turn now = turnOf(combine(turned, rotation(item.object->placement.turn)));
                item.turn = {now.x, now.y, now.z};
            }
            along(item, apply(turned, minus(item.start.middle, drag.pivot)));
        }
    } else {
        Item& main = drag.main();
        double times_ = 1;
        if (drag.axis >= 0) {
            // By the end of the handle.
            const Vec3 end = onScreen(plus(main.start.middle, apply(rotation(main.start.turn), axisOf(drag.axis))));
            const double wayX = end.x - centre.x, wayY = end.y - centre.y, long_ = std::max(std::hypot(wayX, wayY), 1e-6);
            const double begun = (from.first * wayX + from.second * wayY) / long_, now = (to.first * wayX + to.second * wayY) / long_;
            times_ = drag.modal || std::abs(begun) < 1 ? 1 + (now - begun) / 100 : now / begun;
        } else times_ = drag.modal ? 1 + ((x - drag.x) - (y - drag.y)) / 200.0 : std::hypot(to.first, to.second) / std::max(std::hypot(from.first, from.second), 8.0);
        times_ = std::max(times_, 0.01);
        const double scale = std::max(std::round(times_ * 20) / 20, 0.05);
        for (Item& item : drag.items) {
            const Vec3 before = item.object->look ? item.object->look->size : item.object->body ? item.object->body->size : item.start.size;
            item.scale = scale;
            for (int d = 0; d < 3; ++d) {
                const bool changes = drag.axis < 0 ? (d < 2 || threeDirections()) : drag.axis == d;
                // Several things keep their places next to each other, so they have no steps.
                double wide = !changes ? part(before, d) : several ? part(before, d) * scale : snapped(part(before, d) * times_);
                if (changes && wide < smallestSize) wide = several || ctrl_ || step <= 0 ? smallestSize : std::min(step, part(before, d));
                part(item.size, d) = wide;
            }
            along(item, times(minus(item.start.middle, drag.pivot), scale));
        }
    }
    show();
    dirty_ = true;
    tell();
}

void SceneView::moveTo(int x, int y) {
    Drag& drag = *drag_;
    Item& main = drag.main();
    ObjectData data = *main.object;
    const Vec3 began = placesOf(*main.object, landscape()).front().position;
    Vec3 by;
    if (drag.axis >= 0) {
        // The place on the line of this direction that is closest to the mouse.
        const Vec3 way = axisOf(drag.axis);
        const auto along = [&](int px, int py) -> std::optional<double> {
            const Sight sight = kernel_.get<Rendering>().sightAt(px + 0.5, py + 0.5);
            const Vec3 between = minus(sight.from, main.start.middle);
            const double b = dot(way, sight.direction), below = 1 - b * b;
            if (below < 1e-4) return std::nullopt;
            return (dot(between, way) - b * dot(between, sight.direction)) / below;
        };
        const auto first = along(drag.x, drag.y), now = along(x, y);
        if (!first || !now) return;
        by = times(way, *now - *first);
    } else {
        const auto now = onPlane(x, y, drag.grabbed, floor());
        if (!now) return;
        by = minus(*now, drag.grabbed);
    }
    const Vec3 start = main.object->placement.position;
    Vec3 to = start;
    const bool stands = standing(data);
    for (int d = 0; d < 3; ++d) {
        if (std::abs(part(by, d)) > 1e-9 && !(stands && d == 1)) part(to, d) = snapped(part(start, d) + part(by, d));
    }
    if (stands) {
        // The file has the height above the ground, which is different here.
        data.placement.position = {to.x, 0, to.z};
        const double ground = placesOf(data, landscape()).front().position.y;
        if (drag.axis == 1 || kind_ == Kind::flat) {
            const double above = began.y + by.y - ground;
            to.y = std::abs(above) < groundPull ? 0 : snapped(above);
            if (drag.axis == 0) to.y = start.y;
        } else to.y = start.y;
    }
    const Scene& scene = *kernel_.get<World>().findScene(scene_);
    main.position = scene.limited(to);
    for (Item& item : drag.items) item.position = scene.limited(plus(item.object->placement.position, minus(main.position, start)));
}

// Only what is seen changes. The text follows at the end.
void SceneView::show() {
    const Drag& drag = *drag_;
    Scene& scene = *kernel_.get<World>().findScene(scene_);
    for (const Item& item : drag.items) {
        ObjectData data = *item.object;
        data.placement.position = item.position;
        if (drag.tool == SceneTool::turn) {
            if (turnsAsCharacter(data)) {
                Facing facing = data.facing;
                facing.across = item.turn.y;
                for (const ObjectId id : item.copies) kernel_.get<Rigging>().face(scene_, id, facing);
                if (drag.items.size() == 1) continue;
            } else data.placement.turn = {item.turn.x, item.turn.y, item.turn.z};
        }
        if (drag.tool == SceneTool::resize && !data.model && data.look) {
            data.look->size = item.size;
            if (data.body) data.body->size = item.size;
            for (const ObjectId id : item.copies) kernel_.get<Rendering>().setLook(scene_, id, *data.look);
        }
        const auto places = placesOf(data, landscape());
        for (std::size_t i = 0; i < std::min(places.size(), item.copies.size()); ++i) scene.place(item.copies[i], places[i]);
    }
}

void SceneView::finish() {
    if (!drag_) return;
    const Drag drag = *std::exchange(drag_, std::nullopt);
    dirty_ = true;
    if (!drag.moved || chosen_.empty()) return tell();
    SceneText text = now_.text;
    auto chosen = atEach(text, chosen_, [&](SceneText& in, int heading) {
        const auto item = std::find_if(drag.items.begin(), drag.items.end(), [&](const Item& one) { return one.heading == heading; });
        if (item == drag.items.end()) return heading;
        const ObjectData& data = *item->object;
        if (drag.tool == SceneTool::move || (drag.items.size() > 1 && item->position != data.placement.position)) in.set(heading, "position", vectorText(item->position, threeDirections()));
        if (drag.tool == SceneTool::turn) in.set(heading, "turn", item->turn == Vec3{} && !in.get(heading, "turn") ? "" : vectorText(item->turn));
        if (drag.tool != SceneTool::resize) return heading;
        if (data.light && !data.look) in.set(heading, "reach", numberText(std::clamp(data.light->reach * item->scale, 0.5, Light::furthest)));
        else if (data.model) {
            double before = 1;
            if (const auto given = in.get(heading, "scale")) before = std::strtod(given->c_str(), nullptr);
            in.set(heading, "scale", numberText(std::clamp(before * item->scale, 0.01, 100.0)));
        } else in.set(heading, "size", vectorText(item->size));
        return heading;
    });
    if (drag.added) {
        // Copying and moving are one step to undo.
        showNext({std::move(text), std::move(chosen)});
    } else changeTo(std::move(text), std::move(chosen));
    tell();
}

void SceneView::cancel() {
    if (stroke_) return cancelStroke();
    if (std::exchange(boxing_, std::nullopt)) {
        dirty_ = true;
        return tell();
    }
    if (!drag_) {
        if (placing_) place(std::nullopt);
        return;
    }
    const bool added = drag_->added;
    drag_.reset();
    if (added && !before_.empty()) {
        showNext(before_.back());
        before_.pop_back();
    } else again_ = true;
    dirty_ = true;
    tell();
}

// ---- Placing new things ----

std::optional<SceneView::Spot> SceneView::spotFor(const NewThing& thing, int x, int y) const {
    const Sight sight = kernel_.get<Rendering>().sightAt(x + 0.5, y + 0.5);
    const Vec3 size = kind_ == Kind::tall && thing.kind == "object" ? swapUp(thing.size) : thing.size;
    const double height = kind_ == Kind::tall ? size.z : size.y;
    const Landscape* ground = landscape();
    const auto standing = [&](const Vec3& at) {
        Spot spot{{snapped(at.x), 0, snapped(at.z)}, {}, true};
        ObjectData data;
        data.placement.position = spot.position;
        data.look = Look{.size = size};
        data.onGround = true;
        spot.middle = placesOf(data, ground).front().position;
        return spot;
    };
    if (kind_ != Kind::open) {
        const auto at = onPlane(x, y, kind_ == Kind::tall ? Vec3{0, 0, height / 2} : Vec3{0, 0, sees_->orbit.focus.z}, {0, 0, 1});
        if (!at) return std::nullopt;
        if (ground && kind_ == Kind::flat) {
            const Spot spot = standing(*at);
            if (at->y < spot.middle.y + 1) return spot;
        }
        const Vec3 to{snapped(at->x), snapped(at->y), kind_ == Kind::flat ? 0 : at->z};
        return Spot{to, to, false};
    }
    const auto floorAt = hitGround(sight);
    double nearest = floorAt.value_or(std::numeric_limits<double>::infinity());
    std::optional<Vec3> normal;
    for (const auto& each : project().objects()) {
        if (!each.data->look && !each.data->body) continue;
        Vec3 side;
        const auto at = hit(boxOf(each), sight, &side);
        if (!at || *at < 0 || *at >= nearest) continue;
        nearest = *at;
        normal = side;
    }
    if (normal) {
        // On top of it, or against its side.
        Vec3 at = plus(sight.from, times(sight.direction, nearest));
        for (int d = 0; d < 3; ++d) {
            if (std::abs(part(*normal, d)) > 0.7) part(at, d) += part(size, d) / 2 * (part(*normal, d) > 0 ? 1 : -1);
            else part(at, d) = snapped(part(at, d));
        }
        return Spot{at, at, false};
    }
    if (floorAt) return standing(plus(sight.from, times(sight.direction, *floorAt)));
    const auto at = onPlane(x, y, {}, {0, 1, 0});
    if (!at) return std::nullopt;
    if (ground) return standing(*at);
    const Vec3 to{snapped(at->x), size.y / 2, snapped(at->z)};
    return Spot{to, to, false};
}

void SceneView::putDown(int x, int y) {
    if (next_) return;
    const auto spot = spotFor(*placing_, x, y);
    if (!spot) return;
    SettingList settings;
    for (const auto& setting : placing_->settings) {
        if (setting.first == "size" && kind_ == Kind::tall) settings.emplace_back("size", vectorText(swapUp(placing_->size)));
        else settings.push_back(setting);
    }
    const auto after = settings.begin() + (!settings.empty() && (settings.front().first == "template" || settings.front().first == "model") ? 1 : 0);
    SettingList where{{"position", vectorText(spot->position, threeDirections())}};
    if (spot->onGround) where.emplace_back("on ground", "yes");
    settings.insert(after, where.begin(), where.end());
    SceneText text = now_.text;
    const int made = text.add(placing_->kind, text.freeName(placing_->kind, placing_->name), settings);
    change(std::move(text), made);
}

// ---- What is drawn over the scene ----

std::vector<int> SceneView::handles() const {
    const PlacedObject* chosen = selectedObject();
    if (!chosen || drag_ || placing_ || boxing_ || locked(chosen_.back())) return {};
    if (tool_ == SceneTool::turn) return {};
    if (tool_ == SceneTool::resize && (chosen_.size() > 1 || chosen->data->model || !chosen->data->look)) return {};
    return threeDirections() ? std::vector<int>{0, 1, 2} : std::vector<int>{0, 1};
}

int SceneView::handleUnder(int x, int y) const {
    const PlacedObject* chosen = selectedObject();
    if (!chosen) return -1;
    const Box box = boxOf(*chosen);
    const Rotation turned = tool_ == SceneTool::resize ? rotation(box.turn) : Rotation{};
    const double long_ = handleLength * unitsPerPixel(box.middle);
    for (const int d : handles()) {
        const Vec3 a = onScreen(plus(box.middle, times(apply(turned, axisOf(d)), long_ * 0.3))), b = onScreen(plus(box.middle, times(apply(turned, axisOf(d)), long_)));
        const double wayX = b.x - a.x, wayY = b.y - a.y, most = wayX * wayX + wayY * wayY;
        if (most < 100) continue; // points at the camera
        const double at = std::clamp(((x - a.x) * wayX + (y - a.y) * wayY) / most, 0.0, 1.0);
        if (std::hypot(x - a.x - wayX * at, y - a.y - wayY * at) < pickReach) return d;
    }
    return -1;
}

void SceneView::drawMarks() {
    dirty_ = false;
    Scene* scene = kernel_.get<World>().findScene(scene_);
    if (!scene) return;
    Look look{.size = {1, 1, 1}, .layer = 1000000, .parts = {}, .onTop = true, .glow = true};
    const Vec3 origin = scene->limited(sees_->orbit.focus);
    const auto wires = [&](const Box& box, const Color& color, double pixels) {
        const Rotation turned = rotation(box.turn);
        const auto corner = [&](int i) {
            const Vec3 own{box.size.x * ((i & 1) != 0 ? 0.5 : -0.5), box.size.y * ((i & 2) != 0 ? 0.5 : -0.5), box.size.z * ((i & 4) != 0 ? 0.5 : -0.5)};
            return minus(plus(box.middle, apply(turned, own)), origin);
        };
        const double thick = pixels * unitsPerPixel(box.middle);
        for (int i = 0; i < 8; ++i) {
            for (const int by : {1, 2, 4}) {
                if ((i & by) == 0) look.parts.push_back(bar(corner(i), corner(i | by), thick, color));
            }
        }
    };
    std::size_t shown = 0;
    for (const auto& each : project().objects()) {
        // Lights and invisible things can only be found by their marks.
        if (each.data->look || ++shown > 200) continue;
        wires(boxOf(each), each.data->light ? lightColor : unseenColor, 1.5);
    }
    // As it is now, also halfway through a drag.
    const auto boxNow = [&](int heading, const PlacedObject& one) {
        Box box = boxOf(one);
        if (!drag_) return box;
        const auto item = std::find_if(drag_->items.begin(), drag_->items.end(), [&](const Item& each) { return each.heading == heading; });
        if (item == drag_->items.end()) return box;
        if (drag_->tool == SceneTool::turn && turnsAsCharacter(*one.data)) box.turn = kind_ == Kind::tall ? swapUp(Turn{0, item->turn.y, 0}) : Turn{0, item->turn.y, 0};
        if (drag_->tool == SceneTool::resize) box.size = one.data->model || !one.data->look ? times(box.size, item->scale) : item->size;
        return box;
    };
    for (const int heading : chosen_) {
        if (const PlacedObject* one = object(heading); one && heading != chosen_.back()) wires(boxNow(heading, *one), alsoColor, 2);
    }
    if (const PlacedObject* chosen = selectedObject()) {
        const Box box = boxNow(chosen_.back(), *chosen);
        wires(box, selectedColor, 2);
        const double long_ = handleLength * unitsPerPixel(box.middle);
        const Vec3 middle = minus(box.middle, origin);
        const Rotation turned = tool_ == SceneTool::resize ? rotation(box.turn) : Rotation{};
        for (const int d : handles()) {
            const Vec3 way = apply(turned, axisOf(d)), end = plus(middle, times(way, long_));
            const Color& color = axisColors[static_cast<std::size_t>(d)];
            look.parts.push_back(bar(plus(middle, times(way, long_ * 0.3)), end, long_ * 0.03, color));
            look.parts.push_back({end, turnOf(turned), times({1, 1, 1}, long_ * (tool_ == SceneTool::resize ? 0.13 : 0.1)), color, nullptr, false});
        }
        if (drag_ && drag_->axis >= 0) {
            const Vec3 way = times(axisOf(drag_->axis), long_ * 6);
            look.parts.push_back(bar(minus(middle, way), plus(middle, way), long_ * 0.015, axisColors[static_cast<std::size_t>(drag_->axis)]));
        }
    }
    if (building()) {
        if (const auto mark = buildMark()) wires(mark->first, mark->second ? digColor : placeColor, 2);
    } else if (placing_) {
        if (const auto spot = spotFor(*placing_, x_, y_)) wires({spot->middle, kind_ == Kind::tall && placing_->kind == "object" ? swapUp(placing_->size) : placing_->size, {}}, placeColor, 2);
    }
    if (boxing_ && boxing_->pressed) {
        const CameraView seen = view();
        const auto corner = [&](int x, int y) { return minus(onPlane(x, y, sees_->orbit.focus, seen.forward).value_or(origin), origin); };
        const std::array<Vec3, 4> at{corner(boxing_->x, boxing_->y), corner(x_, boxing_->y), corner(x_, y_), corner(boxing_->x, y_)};
        for (std::size_t i = 0; i < 4; ++i) look.parts.push_back(bar(at[i], at[(i + 1) % 4], 1.5 * unitsPerPixel(sees_->orbit.focus), selectedColor));
    }
    if (look.parts.empty()) {
        if (marks_ != 0 && scene->has(marks_)) scene->remove(marks_);
        marks_ = 0;
        return;
    }
    if (marks_ == 0 || !scene->has(marks_)) marks_ = scene->add({origin, {}});
    else scene->place(marks_, {origin, {}});
    kernel_.get<Rendering>().setLook(scene_, marks_, look);
}

std::string SceneView::status() const {
    if (boxing_) return "Drag a box around things to select them. With Shift they are added. Escape stops";
    if (drag_) {
        const Drag& drag = *drag_;
        const Item& item = drag.main();
        const bool several = drag.items.size() > 1;
        std::string text = drag.tool == SceneTool::move ? "Move  " + vectorText(item.position, threeDirections())
                           : drag.tool == SceneTool::turn ? "Turn  " + vectorText(item.turn)
                           : several || item.object->model || !item.object->look ? "Resize  " + numberText(item.scale) + " times"
                                                                                 : "Resize  " + vectorText(item.size, threeDirections());
        if (several) text += "  " + std::to_string(drag.items.size()) + " things";
        if (drag.axis >= 0) text += std::string("  only ") + axisNames[static_cast<std::size_t>(drag.axis)];
        return text + (drag.modal ? "  Click to put it there, X, Y or Z for one direction, Escape to stop" : "  Hold Ctrl to go without steps");
    }
    if (!said_.empty()) return said_;
    if (stroke_) {
        std::string text = std::to_string(stroke_->now.size()) + (stroke_->now.size() == 1 ? " block" : " blocks");
        if (buildShape == BuildShape::box || buildShape == BuildShape::walls) text += "  The wheel makes it higher or lower";
        return text + "  Let go to finish, or press Escape to stop";
    }
    if (building()) {
        if (placing_->kind == "build take") return "Drag over something that you built, to save it as a building. Escape stops";
        if (placing_->kind == "build dig") return "Click or drag to dig. The middle button turns the view, and Escape stops";
        const std::string turns = kind_ == Kind::open ? ", R turns it" : "";
        if (placing_->kind == "build structure") return "Click where the building should go" + turns + ". Escape stops";
        return "Click or drag to build with " + placing_->name + ". Hold Shift to dig" + turns + ", and Escape stops";
    }
    if (placing_) return "Click where the " + placing_->title + " should go. Escape stops";
    if (chosen_.size() > 1) return std::to_string(chosen_.size()) + " things  Drag them, or press G to move, R to turn, S to resize, Shift+D to copy, X to delete, Ctrl+G to group";
    if (!chosen_.empty() && locked(chosen_.back())) return now_.text.name(chosen_.back()) + "  This is locked, so it stays as it is. Uncheck Locked to change it";
    if (!chosen_.empty()) return now_.text.name(chosen_.back()) + "  Drag it, or press G to move, R to turn, S to resize, Shift+D to copy, X to delete. Shift and click selects more";
    return "Click something to select it, or press B to draw a box around things. The middle button turns the view, and the wheel goes nearer";
}

void SceneView::tell() {
    if (onChange) onChange();
}

} // namespace accursed
