// Made by AI
#pragma once

// Makes a scene of a game by hand: shows it as the game would, standing still, and turns the mouse
// and keys into changes of its text. The keys follow Blender. This knows nothing about the editor's
// buttons.

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <set>
#include <vector>

#include "accursed/editor/scene_text.hpp"
#include "accursed/editor/viewport.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/platform/platform.hpp"
#include "accursed/project/project.hpp"
#include "accursed/rendering/rendering.hpp"

#include "accursed/building/building.hpp"

namespace accursed {

// Something that can be put in a scene, and the settings it starts with.
struct NewThing {
    std::string group, title; // for a list, such as Shapes and Box
    std::string kind = "object", name;
    SettingList settings;
    Vec3 size{1, 1, 1};
};
// Simple shapes, a light, the game's templates and all its saved models.
[[nodiscard]] std::vector<NewThing> thingsToPlace(const std::filesystem::path& game, bool flat);

enum class SceneTool { move, turn, resize };
// What one drag of the mouse builds or digs: every block it goes over, everything between where it
// begins and ends, only the outside of that, or a ball.
enum class BuildShape { blocks, box, walls, ball };

class SceneView {
public:
    // Opens in another window, such as the editor's. Fails when the game has a mistake. extras can
    // have models that are not saved.
    SceneView(const std::filesystem::path& game, const std::string& scene, void* inside, std::function<GameExtras()> extras = {}, bool visible = true);
    SceneView(const SceneView&) = delete;
    SceneView& operator=(const SceneView&) = delete;

    void update();
    void update(double seconds);

    // After another thing was selected, or anything was changed.
    std::function<void()> onChange;
    // After a right click, for a menu there. What was under the mouse is selected by then.
    std::function<void(int x, int y)> onMenu;

    // ---- The scene ----
    [[nodiscard]] const std::string& scene() const { return scene_; }
    [[nodiscard]] std::filesystem::path file() const;
    [[nodiscard]] const SceneText& text() const { return now_.text; }
    [[nodiscard]] bool changed() const { return !(now_.text == saved_); }
    void save();
    // Reads the file again when another program or the Code place changed it, unless there are changes here.
    void lookAtDisk();
    void refresh(); // after a model of the game was saved
    [[nodiscard]] bool threeDirections() const { return kind_ != Kind::flat; }
    [[nodiscard]] bool hasGround() const; // made of blocks
    [[nodiscard]] std::string status() const;

    // Every change can be undone. When the game would not work with it, it is taken back right away
    // and status() says why. All of them happen at the next update.
    void change(SceneText text, std::optional<int> select = {});
    void undo();
    void redo();
    [[nodiscard]] bool canUndo() const { return !before_.empty(); }
    [[nodiscard]] bool canRedo() const { return !after_.empty(); }

    // ---- What is selected: the lines of the headings, with the one that was chosen last at the end ----
    [[nodiscard]] std::optional<int> selected() const { return chosen_.empty() ? std::nullopt : std::optional(chosen_.back()); }
    [[nodiscard]] const std::vector<int>& chosen() const { return chosen_; }
    void select(std::optional<int> heading) { select(heading ? std::vector<int>{*heading} : std::vector<int>{}); }
    void select(std::vector<int> headings);
    void pick(int heading, bool more); // as a click does: with its group, and more adds it or takes it away
    void selectAll();
    void boxSelect(); // the next drag of the mouse selects everything in a box
    void set(const std::string& key, const std::string& value); // of the last one. Empty takes the setting away
    // Of all that are not locked, and that only allows.
    void setAll(const std::string& key, const std::string& value, const std::function<bool(int heading)>& only = {});
    void moveTo(const std::string& position); // the last one, and the others go along
    void stand(bool onGround);                // at about the same height as now
    void lock(bool locked);
    void edit(const std::function<void(SceneText&, int heading)>& change); // each of them, as one step to undo
    void group();   // they are selected together from now on
    void ungroup();
    [[nodiscard]] bool grouped() const;
    [[nodiscard]] bool isModel(int heading) const;
    [[nodiscard]] bool locked(int heading) const { return lowercase(now_.text.get(heading, "locked").value_or("no")) == "yes"; } // not found by the mouse, and stays as it is
    void rename(const std::string& name);
    void remove();
    void duplicate(); // and it follows the mouse until a click
    void frameSelected();
    [[nodiscard]] Vec3 position() const; // as in the file
    [[nodiscard]] Vec3 middle() const;   // where it really is
    [[nodiscard]] Vec3 size() const;

    // ---- The tools ----
    [[nodiscard]] SceneTool tool() const { return tool_; }
    void setTool(SceneTool tool);
    double step = 0.5;     // meters that positions snap to, or 0 for none. Ctrl does the opposite
    double turnStep = 15;  // degrees
    void hold(bool ctrl, bool shift) { // whether these keys are down now
        if (std::exchange(shift_, shift) != shift) dirty_ = true;
        ctrl_ = ctrl;
    }
    // Every click puts one of these in the scene, until this is called without one.
    void place(std::optional<NewThing> thing);
    [[nodiscard]] const std::optional<NewThing>& placing() const { return placing_; }
    // The blocks, tiles and structures to build with by hand, and digging. Nothing without a landscape.
    [[nodiscard]] std::vector<NewThing> thingsToBuild() const;
    [[nodiscard]] bool building() const { return placing_ && placing_->kind.starts_with("build "); }
    BuildShape buildShape = BuildShape::blocks;
    int ballWidth = 3;
    // Something built by hand should become a structure. The one who listens asks for its name.
    std::function<void(const BuiltBlocks&)> onTake;
    // A key by name, such as "g" or "delete". False when it does nothing here.
    bool key(const std::string& name, bool shift, bool ctrl);
    void cancel();
    [[nodiscard]] bool busy() const { return drag_ || boxing_ || stroke_; }

    // Where a place in the scene is in the picture, in pixels, and what is under a pixel.
    [[nodiscard]] Vec3 onScreen(const Vec3& place) const;
    [[nodiscard]] std::optional<int> under(int x, int y) const;

    [[nodiscard]] const Project& project() const { return kernel_.get<Project>(); }
    [[nodiscard]] Kernel& kernel() { return kernel_; }
    [[nodiscard]] void* nativeWindow() const { return kernel_.get<Platform>().nativeWindow(); }

private:
    // 3D has a free camera. The others keep the one of their environment.
    enum class Kind { open, flat, deep, tall };
    struct Step {
        SceneText text;
        std::vector<int> chosen;
    };
    // What the camera does, shared with it.
    struct Sees {
        bool free = false;
        Orbit orbit;
        double zoom = 1;
        std::shared_ptr<const Camera> usual;
    };
    class EditorCamera;
    struct Box {
        Vec3 middle, size;
        Turn turn;
    };
    // One of the things that are dragged.
    struct Item {
        int heading = 0;
        std::shared_ptr<const ObjectData> object;
        std::vector<ObjectId> copies;
        Box start;
        Vec3 position, turn, size; // the new settings
        double scale = 1;
    };
    struct Drag {
        SceneTool tool = SceneTool::move;
        int axis = -1;          // or 0 to 2 for x, y and z
        bool modal = false;     // follows the mouse without a button, until a click
        bool moved = false;
        bool added = false;     // a copy that goes away again when this is cancelled
        int x = 0, y = 0;       // where it began
        Vec3 grabbed;           // the place under the mouse then
        Vec3 pivot;             // what they turn around and grow from
        std::vector<Item> items; // the last one is the one that follows the mouse
        [[nodiscard]] Item& main() { return items.back(); }
        [[nodiscard]] const Item& main() const { return items.back(); }
    };
    struct BoxDrag {
        bool pressed = false, more = false;
        int x = 0, y = 0;
    };
    // Building or digging, from the press of the button until it is let go.
    struct Stroke {
        BlockPlace first, last;
        int axis = 1, way = 1; // where the side that was clicked looks
        bool digs = false;
        int tall = 0;          // how many layers more, with the wheel
        std::set<BlockPlace> over; // where the mouse has been
        BuiltBlocks now;
        std::map<BlockPlace, BlockGrid::Change> before; // what was there
    };
    struct Aim {
        BlockPlace place;
        int axis = 1, way = 1;
    };
    struct Spot {
        Vec3 position; // for the file
        Vec3 middle;
        bool onGround = false;
    };

    void showNext(Step next);
    void entered();
    [[nodiscard]] const PlacedObject* object(int heading) const;
    [[nodiscard]] const PlacedObject* selectedObject() const { return chosen_.empty() ? nullptr : object(chosen_.back()); }
    // Changes the text at each heading, and gives where those are afterwards. change gives the heading of what it made there, or 0 when it is gone.
    static std::vector<int> atEach(SceneText& text, const std::vector<int>& headings, const std::function<int(SceneText&, int)>& change);
    void changeTo(SceneText text, std::vector<int> chosen);
    [[nodiscard]] std::vector<int> withGroup(int heading) const;
    [[nodiscard]] bool standing(const ObjectData& object) const { return landscape() && object.onGround.value_or(false); }
    void finishBox();
    [[nodiscard]] Box boxOf(const PlacedObject& object) const;
    [[nodiscard]] static std::optional<double> hit(const Box& box, const Sight& sight, Vec3* normal = nullptr);
    [[nodiscard]] std::optional<double> hitGround(const Sight& sight) const;
    [[nodiscard]] std::optional<Vec3> onPlane(int x, int y, const Vec3& through, const Vec3& normal) const;
    [[nodiscard]] Vec3 up() const { return kind_ == Kind::tall ? Vec3{0, 0, 1} : Vec3{0, 1, 0}; }
    [[nodiscard]] Vec3 floor() const { return kind_ == Kind::open ? Vec3{0, 1, 0} : Vec3{0, 0, 1}; } // the way out of what things are dragged along
    [[nodiscard]] int turnAxis() const;
    [[nodiscard]] double snapped(double value) const;
    [[nodiscard]] double unitsPerPixel(const Vec3& at) const;
    [[nodiscard]] CameraView view() const;
    [[nodiscard]] const Landscape* landscape() const;
    [[nodiscard]] bool turnsAsCharacter(const ObjectData& object) const { return object.model && (object.player || object.npc); }

    void press(const MouseButtonChanged& button);
    void moved(int x, int y);
    [[nodiscard]] int handleUnder(int x, int y) const;
    [[nodiscard]] std::vector<int> handles() const;
    void begin(SceneTool tool, int axis, bool modal, bool added = false);
    void dragTo(int x, int y);
    void moveTo(int x, int y);
    void show(); // the dragged object, where it is now
    void finish();
    [[nodiscard]] std::optional<Spot> spotFor(const NewThing& thing, int x, int y) const;
    void putDown(int x, int y);
    // ---- scene_build.cpp ----
    [[nodiscard]] const BlockGrid* grid() const;
    [[nodiscard]] std::optional<Aim> aimAt(int x, int y, bool digs) const;
    [[nodiscard]] bool digging() const { return placing_->kind == "build dig" || (placing_->kind == "build block" && shift_); }
    [[nodiscard]] BuiltBlocks turnedStructure(const std::string& name) const;
    void beginStroke(int x, int y);
    void strokeTo(int x, int y);
    void shapeStroke();
    void showStroke(BuiltBlocks wanted);
    void finishStroke();
    void cancelStroke();
    void takeBuilding(const BlockPlace& low, const BlockPlace& high);
    void built(const BuiltBlocks& changes); // one step to undo
    [[nodiscard]] std::optional<std::pair<Box, bool>> buildMark() const; // and whether it digs
    void drawMarks();
    void tell();

    Kernel kernel_;
    std::filesystem::path game_;
    std::string scene_;
    SceneText saved_;
    Step now_;
    std::vector<Step> before_, after_;
    std::optional<Step> next_; // to show at the next update
    bool again_ = false;       // the files changed, and the text did not
    std::string said_;
    std::vector<int> chosen_;
    std::optional<BoxDrag> boxing_;
    SceneTool tool_ = SceneTool::move;
    std::optional<NewThing> placing_;
    std::optional<Drag> drag_;
    std::optional<Stroke> stroke_;
    BlockTurn blockTurn_; // of the next block or structure
    bool follow_ = false; // the selected thing should follow the mouse, once it is there

    Kind kind_ = Kind::open;
    std::shared_ptr<Sees> sees_ = std::make_shared<Sees>();
    bool looked_ = false; // whether the camera has a place yet
    enum class Looking { no, turning, sliding } looking_ = Looking::no;
    MouseButton lookButton_ = MouseButton::middle;
    bool lookMoved_ = false;
    int x_ = 0, y_ = 0;
    bool ctrl_ = false, shift_ = false;
    ObjectId marks_ = 0;
    bool dirty_ = true; // the marks have to be drawn again
    double lastTime_ = 0;
    Subscription enters_, buttons_, moves_, wheel_; // these stop before the kernel does
};

} // namespace accursed
