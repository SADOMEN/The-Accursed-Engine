// Made by AI
#pragma once

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "accursed/animation/clip.hpp"
#include "accursed/editor/clip_editor.hpp"
#include "accursed/editor/grid_tools.hpp"
#include "accursed/editor/mesh_tools.hpp"
#include "accursed/editor/model_editor.hpp"
#include "accursed/editor/sculpt_tools.hpp"
#include "accursed/editor/skin_tools.hpp"
#include "accursed/editor/soft_paint.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/platform/platform.hpp"
#include "accursed/rigging/soft.hpp"
#include "accursed/project/game_files.hpp"
#include "accursed/world/geometry.hpp"
#include "accursed/world/world_module.hpp"

namespace accursed {

enum class Tool { move, rotate, resize, paint };

// What a click selects while editing a part's shape.
enum class Element { point, edge, face };

// Things that follow the mouse until they are confirmed or cancelled.
enum class Action { move, rotate, scale, duplicate, extrude, inset, loopCut, bevel, knife, boxSelect };

// How some joints bend: each by itself, all at the same moment, or one after the other.
enum class Bending { alone, together, wave };
// What dragging a part does in the rig layer: bends it to try its joint, moves the
// joint, or attaches the part to the one where the mouse is let go.
enum class RigTool { bend, joint, attach };
// Places for a joint that need no exact aim.
enum class JointSpot { top, middle, bottom, usual };

// The names of parts that the engine's own animations move, and what moves along with them.
[[nodiscard]] const std::vector<std::string>& partRoles();

// Where the editor's camera is. It circles around the focus.
struct Orbit {
    Vec3 focus;
    double across = 30, down = 20; // degrees. 0 and 0 looks straight at the front
    double distance = 5;
    bool flat = false; // without perspective, so far things are not smaller
};
[[nodiscard]] CameraView viewFrom(const Orbit& orbit);

// The picture in the middle of the editor: draws the model, and turns the
// mouse and keys into changes. The keys and their names follow Blender.
class Viewport {
public:
    // The kernel must be running, with platform, world and rendering modules.
    Viewport(Kernel& kernel, ModelEditor& editor);

    Color paint{0.86f, 0.25f, 0.25f};
    // Called after the mouse or a key selects or changes something.
    std::function<void()> onChange;
    // Called after a right click that did not turn the view, for a menu there. What
    // was under the mouse is selected by then, unless it already was.
    std::function<void(int x, int y)> onMenu;

    [[nodiscard]] Tool tool() const { return tool_; }
    void setTool(Tool tool);
    void showGrid(bool show);
    // An empty scene to start from, with only a floor and its own camera. The model waits
    // unseen and unchanged, and the mouse and keys only move the camera.
    void showBlank(bool blank);
    [[nodiscard]] bool blank() const { return blank_; }
    [[nodiscard]] bool gridShown() const { return grid_; }

    // A key by name, such as "g", "tab" or "num7". False when it does nothing here.
    bool key(const std::string& name, bool shift, bool ctrl, bool alt);

    // Begins an action, as its key would. It waits for the mouse when a button started it.
    void begin(Action action, bool fromButton = false);
    [[nodiscard]] bool busy() const { return operation_.has_value(); }
    void confirm();
    void cancel();
    // What the current action is doing, such as "Move  x 0.25", or empty.
    [[nodiscard]] std::string status() const;

    // Editing the points, edges and faces of the active part.
    void editShape(bool on);
    [[nodiscard]] bool editingShape() const { return editing_; }
    // Shaping the surface of a part with a brush.
    void sculpt(bool on);
    [[nodiscard]] bool sculpting() const { return sculpting_; }
    SculptTool sculptTool = SculptTool::pull;
    int sculptSize = 60; // how wide the brush is from its middle, in pixels of the screen
    void addDetail(); // cuts every face of the part in four
    [[nodiscard]] bool canAddDetail() const;
    void setElement(Element element);
    [[nodiscard]] Element element() const { return element_; }
    [[nodiscard]] std::size_t elementsSelected() const;
    void selectAll();
    void selectNone();
    void subdivideSelected();
    void mergeSelected(bool onlyClose = false); // one point of all of them, or of those that nearly touch
    void separateSelected(); // makes the selected faces a part of their own
    // Whether the left and the right half of the active part stay alike.
    void keepSymmetric(bool on);
    void removeSelected();
    // Selects what is at a place in the picture. False when nothing is there, and then the selection stays.
    bool selectAt(int x, int y);

    // The skin layer, where the mouse paints instead of moving things. See skin_layer.cpp.
    void paintSkins(bool on);
    [[nodiscard]] bool paintingSkins() const { return skinning_; }
    SkinTool skinTool = SkinTool::brush;
    void chooseSkinTool(SkinTool tool);
    // Uses fill, pick or grid once at a place in the picture, and keeps the chosen tool.
    void useSkinTool(SkinTool tool, int x, int y, bool everyFace = false);
    Brush brush;
    PaintShape paintShape = PaintShape::free;
    Glow glow = Glow::none; // what the brush and fill paint, besides the color
    Surface surface; // its material and height
    Pattern pattern = Pattern::plain;
    Image stamp; // for the stamp tool, or empty until one is chosen
    [[nodiscard]] const Image& copiedPaint() const { return copiedPaint_; } // to keep as a stamp
    // How bright the light from the active part's glowing pixels is, and how many meters it goes.
    void setGlowLight(double strength, double reach);
    void showDark(bool dark); // to see that light
    [[nodiscard]] bool darkShown() const { return dark_; }
    bool bothSides = false; // paints the other side of the model as well, left to right
    Together together = Together::no; // whether faces that match are painted at the same time
    // Copying the paint of a face with sharp pixels: the one the mouse is over, or was over last. status() tells
    // what happened. The copy is kept, also for other models.
    bool copyFace();
    bool pasteFace(); // a face without a grid gets one first
    bool copyFaceToMatching(); // of the model when that is what together says, and otherwise of the part
    [[nodiscard]] bool canPaste() const { return copiedPaint_.width > 0; }
    // Change the paint of the face under the mouse, and of those that are painted together with it.
    bool turnFace(); // a quarter, or half when the face is not square
    bool flipFace(bool upsideDown);
    void pointAt(int x, int y);  // at the model, in the picture
    void pointAtFlat(Pixel pixel); // counted as in paintFlat
    bool tiles = false;     // new skins start with the pixels of a tile
    void showGuides(bool show);
    [[nodiscard]] bool guidesShown() const { return guides_; }
    [[nodiscard]] int detail(const ModelPart& part) const { return detailOf(part, tiles); }
    // Of the active grid when there is one, and otherwise of the active part.
    [[nodiscard]] GridSize shownSize() const;
    [[nodiscard]] std::vector<int> shownChoices() const; // to pick from. Each is as wide as it is high
    [[nodiscard]] bool anySize() const; // whether the size can also be something else, up to GridSize::most
    // A cuboid whose sides cannot have this size becomes a shape with six grids.
    void setSize(GridSize size);
    void clearSelectedSkin();
    // The layer of paint that is painted on, counted from the bottom. Each of these can be undone. See paint_layers.hpp.
    [[nodiscard]] std::size_t layer() const;
    void chooseLayer(std::size_t layer);
    void newLayer(); // above this one
    void copyThisLayer();
    void removeThisLayer();
    void mergeThisLayer(); // into the one below
    void moveThisLayer(int by); // up, or down with less than 0
    void setThisLayer(const std::string& name, bool shown, double strength);
    // The grid that was last painted on or put on a face, on a shape that is not a cuboid.
    [[nodiscard]] std::optional<int> activeGrid() const;
    // Shape layer: puts grids on the selected faces, one for each flat area, and
    // goes to the skin layer to paint them. False when no faces are selected.
    bool insertGrids();
    void removeGrid(); // the active one
    // Paints on a flat picture of the active cuboid's sides, or the active grid,
    // instead of on the model. The pixel is counted in all of the part's skin or grids.
    void paintFlat(Pixel pixel);
    void endStroke();
    [[nodiscard]] bool painting() const { return stroking_; }

    // The rig layer, where the mouse bends parts and sets up joints, and the model can be seen moving. See rig_layer.cpp.
    void editRig(bool on);
    [[nodiscard]] bool editingRig() const { return rigging_ && !animating_; }
    [[nodiscard]] RigTool rigTool() const { return rigTool_; }
    void setRigTool(RigTool tool);
    void straighten(); // ends all bending and trying
    [[nodiscard]] bool bent() const { return !bend_.empty(); }
    [[nodiscard]] std::size_t movedBy(const Clip& clip) const; // how many parts of the model an animation moves
    // Names the active part so that animations know it, and gives it the joint that goes
    // with the name. Says what is wrong, or nothing.
    std::string setRole(const std::string& name);
    void placeJoint(JointSpot spot);
    // Chains, such as a tail: from the active part, or from the selected ones in the order they were chosen.
    void splitPart(int pieces);
    void chainSelected();
    // How the selected joints bend. alone is only by themselves. In the others, all of them copy the first one,
    // on top of their own bending. Says what is wrong, or nothing.
    [[nodiscard]] Bending bending() const;
    std::string setBending(Bending bending);
    [[nodiscard]] std::string leader() const; // the joint that the active one copies, itself when others copy it, or nothing

    // The animate layer, where bending a part makes a key at the current time.
    ClipEditor clips;
    void animate(bool on);
    [[nodiscard]] bool animating() const { return animating_; }
    [[nodiscard]] bool playing() const { return playing_; }
    void play(bool on);
    [[nodiscard]] double time() const { return clipTime_; }
    void goTo(double seconds);
    // Physics in the animate layer: shows what soft, springy and loose parts do, and a fall or a hit. The mouse
    // then chooses parts instead of bending them. How it works is in engine/rigging/src/soft.cpp.
    void showPhysics(bool on);
    [[nodiscard]] bool physicsShown() const { return physics_; }
    void setSubstance(const Substance& substance); // of all selected parts
    // Painting how soft and how jiggly each spot is, on the model as it stands. Playing shows the physics meanwhile.
    void paintPhysics(bool on);
    [[nodiscard]] bool paintingPhysics() const { return softPainting_; }
    void fillPhysics();  // the selected parts, with what the brush paints
    void clearPhysics(); // the selected parts are the same everywhere again
    void showPaint() { refresh(); } // after changing the brush
    SoftBrush softBrush;
    int softSize = 60; // how wide the brush is from its middle, in pixels of the screen
    bool softBothSides = true;
    std::function<void()> onSoftChange; // once for each change that can be undone
    [[nodiscard]] Pose poseNow() const; // of the parts that this model has, without what they copy from others
    [[nodiscard]] Pose shownPose() const; // with that as well
    void playClip(std::optional<Clip> clip); // or empty to stop
    void tryFacing(const Facing& facing);    // turns only what is seen, and not the model
    [[nodiscard]] const Facing& triedFacing() const { return trying_; }
    // Moving by itself or turned, so that nothing can be changed with the mouse.
    [[nodiscard]] bool previewing() const { return rigging_ && (animating_ ? playing_ || physics_ : clip_ || trying_ != Facing{}); }
    void advance(double seconds); // call every frame
    // The active part's joint, measured in the model, and the part it goes along with.
    [[nodiscard]] std::optional<Vec3> activeJoint() const;
    [[nodiscard]] std::string activeParent() const;
    [[nodiscard]] std::vector<std::string> possibleParents() const;
    void setJoint(const Vec3& place);
    void setParent(const std::string& name); // or empty for nothing
    void guessJoints(); // makes all of them anew from the names of the parts

    // Call after changing the model in any other way.
    void refresh();
    // Moves the camera so that the whole model can be seen, and
    // whatever is next to it.
    void frame();
    void frameSelected();
    void turnTo(double across, double down);
    [[nodiscard]] const Orbit& orbit() const { return *orbit_; }

    // What to show next to the model.
    void showAlone();
    void showBeside(Model other);
    // Puts the model where the scene's player starts.
    void showIn(const SceneData& scene);

    // Where a position in the model is in the picture, in pixels. z is how far away it is.
    [[nodiscard]] Vec3 onScreen(Vec3 position) const;

private:
    struct Ray {
        Vec3 from, direction;
    };
    struct Hit {
        std::size_t part = 0;
        FaceId face = 0;
        double distance = 0;
        Vec3 point, normal;
    };
    // Stretching a part by one of its sides.
    struct Stretch {
        ModelPart start;
        Vec3 point, direction; // where it was grabbed, and the way that side faces
        int side = 0;          // the part's own x, y or z
    };
    struct Elements {
        std::set<PointId> points;
        std::set<Edge> edges;
        std::set<FaceId> faces;
    };
    struct Operation {
        Action action = Action::move;
        Model start;                      // what the changes are worked out from
        ModelEditor::Selection selection; // the parts being changed
        Mesh mesh;                        // editing a shape: the shape to change, in the model's space
        std::set<PointId> points;         // and the points that move
        Elements before;                  // what to select again after cancelling
        Elements chosen;                  // what is selected in mesh, while it moves
        Vec3 pivot;
        Vec3 grabbed;                     // the spot that stays under the mouse while moving
        std::optional<Vec3> along;        // extrude: the way out of the faces
        int axis = -1;                    // -1 is not locked. 0 to 2 are x, y and z
        bool plane = false;               // locked to the other two directions instead
        std::string typed;
        double startX = 0, startY = 0;
        bool releaseEnds = false; // a drag, which ends when the button comes up
        bool waiting = false;     // started from a button, so the first mouse movement is the start
        bool moved = false;
        bool pressed = false;     // box select and knife: the first corner has been chosen
        bool adding = false;      // box select: keep what was selected
        int cuts = 1;             // loop cut, and how round a bevel is
        bool through = false;     // knife: also cuts what is hidden
        std::optional<std::size_t> clicked; // the part under the mouse when a drag began
        bool clickedShape = false;          // or a point, edge or face
        std::string status;
    };

    [[nodiscard]] Ray rayAt(double x, double y) const;
    [[nodiscard]] double unitsPerPixel(const Vec3& at) const;
    [[nodiscard]] std::optional<Hit> hitBy(const Ray& ray, std::optional<std::size_t> onlyPart = {}) const;
    [[nodiscard]] Vec3 pivot() const;
    [[nodiscard]] bool anythingSelected() const;

    // Points, edges and faces of the active part.
    [[nodiscard]] Mesh activeMesh() const;
    [[nodiscard]] static Elements elementsOf(const Changed& changed);
    [[nodiscard]] std::set<PointId> selectedPoints(const Mesh& mesh) const;
    [[nodiscard]] std::set<FaceId> selectedFaces(const Mesh& mesh) const;
    [[nodiscard]] std::set<Edge> selectedEdges(const Mesh& mesh) const;
    // Where the knife goes: at a corner or the middle of an edge when one is close.
    [[nodiscard]] std::pair<double, double> knifeSpot(const Mesh& mesh, double x, double y) const;
    void updateKnife(Operation& op);
    bool pickElement(int x, int y, bool adding);
    [[nodiscard]] std::optional<Edge> edgeUnder(double x, double y, const Mesh& mesh, double reach) const;
    [[nodiscard]] bool visible(const Vec3& point) const;
    void commitShape(const Changed& changed);
    // Gives a part another shape, with these selected in it. Keeps its two halves alike if it has to.
    void putShape(ModelPart& part, const Mesh& mesh, const Elements& chosen, bool finished = false);

    void press(const MouseButtonChanged& button);
    void moved(int x, int y);
    void wheel(double steps);
    void beginBy(Action action, bool drag, int axis);
    void update();
    void updateMove(Operation& op);
    void updateRotate(Operation& op);
    void updateScale(Operation& op);
    void finishBoxSelect();
    [[nodiscard]] int handleUnder(int x, int y) const; // -1, or the direction of the handle
    void stretch(int x, int y);
    void tell();

    // Sculpting.
    struct SculptStroke {
        ModelPart start;
        Mesh mesh; // of start
        Vec3 grabbed, normal, last;
        SculptTool tool = SculptTool::pull;
        std::pair<Vec3, Vec3> mirror; // the surface between its two halves
    };
    bool pressSculpt(const MouseButtonChanged& button);
    void sculptTo(int x, int y);
    void touch(const Hit& hit);
    [[nodiscard]] std::vector<Dab> dabsAt(const Dab& dab) const;

    // The skin layer.
    bool pressSkin(const MouseButtonChanged& button);
    void strokeTo(double x, double y);
    void paintAlong(const Ray& ray, bool otherSide = false);
    void shine();
    // Pixels in the skin of a part, or in its grids.
    struct Spot {
        std::size_t part = 0;
        bool onGrid = false;
        std::optional<PixelArea> area; // empty where a round brush paints
        Pixel pixel;
        FaceId face = 0;
    };
    [[nodiscard]] Spot spotAt(const Hit& hit) const;
    void strokeOn(const Spot& spot, const std::function<void(Stroke&, const Spot&)>& paint);
    [[nodiscard]] const std::vector<SharpFace>& likeFace(std::size_t part, FaceId face);
    [[nodiscard]] std::vector<Spot> spotsLike(const Spot& spot);
    bool changeFace(const std::function<Image(const Image&)>& change, const std::string& word);
    void beginShape(const Spot& spot, bool otherSide);
    void drawShapes();
    void putPaint(Model& model, const std::vector<SharpFace>& faces, const Image& paint) const;
    [[nodiscard]] std::size_t layerIn(const ModelPart& part) const;
    [[nodiscard]] std::shared_ptr<const Image> paintOf(const ModelPart& part, bool onGrid) const; // in the chosen layer, or null
    void setPaint(ModelPart& part, bool onGrid, std::shared_ptr<const Image> picture) const;
    void changeLayers(const std::function<void(ModelPart&)>& change, std::size_t next);
    bool canPaint(std::size_t part);
    [[nodiscard]] std::string nameOfFace(std::size_t part, FaceId face) const;
    bool sayAboutFace(std::string words, bool done);
    void showStrokes();
    void fillAt(const Spot& spot);
    void pickAt(const Spot& spot);
    void stampAt(const Spot& spot);
    [[nodiscard]] GridSize gridSize() const;
    void putGrid(const Hit& hit, bool everyFace);
    void hover(int x, int y);
    void drawGuides(Look& lines, Look& marks) const;
    void drawGridGuides(const ModelPart& part, Look& lines) const;

    // The rig layer.
    bool pressRig(const MouseButtonChanged& button);
    void enterPosing(bool rig, bool animating);
    void dragJoint(int x, int y);
    void dragBend(int x, int y);
    void attachAt(int x, int y);
    void note(std::string text);
    // The model as it is seen, with its parts bent.
    [[nodiscard]] Model shownModel() const;
    void drawJoints(Look& marks) const;
    void showPreview();
    // Painting physics.
    struct SoftLook { // a part in the colors of its paint, and what that was made from
        SoftBrush::What what = SoftBrush::What::softness;
        Substance substance;
        std::shared_ptr<const Mesh> mesh;
        LookPart look;
    };
    bool pressSoft(const MouseButtonChanged& button);
    void softTo(int x, int y);
    void touchSoft(const Hit& hit);
    void showSoftPaint();
    void changeSubstances(const std::function<void(Substance&)>& change);
    [[nodiscard]] bool showsPaint() const { return rigging_ && physics_ && softPainting_ && !playing_; }
    void drawBrush(Look& marks, const Hit& at, double pixels) const;
    [[nodiscard]] Vec3 onPlane(int x, int y, const Vec3& through) const;

    void placeBeside();
    void clearComparison();
    void drawMarks();
    [[nodiscard]] Scene& scene() const;

    ModelEditor& editor_;
    Platform& platform_;
    World& world_;
    Rendering& rendering_;
    std::shared_ptr<Orbit> orbit_ = std::make_shared<Orbit>();
    ObjectId modelObject_ = 0, linesObject_ = 0, marksObject_ = 0, gridObject_ = 0, floorObject_ = 0;
    std::vector<ObjectId> comparison_;
    std::optional<Model> beside_;
    bool inTerrain_ = false;
    bool grid_ = false, dark_ = false;
    bool blank_ = false;
    Orbit otherOrbit_; // of the blank scene, or of the model while the blank scene is shown
    ObjectId blankFloor_ = 0;
    const std::string blankScene_ = "blank scene";

    Tool tool_ = Tool::move;
    bool editing_ = false;
    bool sculpting_ = false;
    std::optional<SculptStroke> sculptStroke_;
    std::optional<Hit> sculptAt_; // under the mouse
    std::size_t editedPart_ = 0;
    bool flatForNow_ = false; // until the view is turned by hand
    Element element_ = Element::face;
    Elements chosen_;
    std::optional<Operation> operation_;
    std::optional<Stretch> stretch_;
    enum class Looking { no, turning, sliding } looking_ = Looking::no;
    MouseButton lookButton_ = MouseButton::left;
    std::optional<std::pair<int, int>> rightClick_; // where it began, until it turns out to be a drag
    bool skinning_ = false, guides_ = true;
    bool stroking_ = false;
    std::map<std::pair<std::size_t, bool>, Stroke> strokes_; // by part, and whether on its grids
    // A line or box that is being drawn, and the same on the other side of the model.
    struct ShapeStroke {
        Spot from;
        Pixel to;
        bool otherSide = false;
    };
    std::vector<ShapeStroke> shapes_;
    Model beforeShape_;
    std::size_t activeGridPart_ = 0;
    int activeGrid_ = -1;
    std::size_t layer_ = 0; // of paint
    GridSize gridSize_; // for new grids, or 0 until one is chosen
    std::optional<std::pair<std::size_t, FaceId>> hoverFace_; // while choosing where to put a grid
    std::optional<Pixel> lastFlat_;
    std::string hover_; // what is under the mouse
    std::string said_;  // about copying, until the mouse goes to another face
    std::optional<std::pair<std::size_t, FaceId>> pointed_; // the last face under the mouse
    Image copiedPaint_;
    std::map<std::pair<std::size_t, FaceId>, std::vector<SharpFace>> alike_; // found before, during one stroke
    bool rigging_ = false;
    struct JointDrag {
        Vec3 start, grabbed;
        bool moved = false;
        int x = 0, y = 0;
    };
    std::optional<JointDrag> jointDrag_;
    struct BendDrag {
        std::size_t part = 0;
        double x = 0, y = 0; // the joint in the picture
        double angle = 0, turned = 0;
        geometry::Rotation parent, start; // how both were turned at first
        JointPose before;                 // its own bending
        Turn copied;                      // what it copies from another part, on top of that
    };
    std::optional<BendDrag> bendDrag_;
    std::optional<std::size_t> attachDrag_;
    RigTool rigTool_ = RigTool::bend;
    Pose bend_; // in the rig layer, only to see it
    bool animating_ = false, playing_ = false;
    std::string note_; // what just happened, until the next click
    std::optional<Clip> clip_;
    double clipTime_ = 0;
    bool physics_ = false;
    bool softPainting_ = false, softSmooths_ = false;      // the second while Shift is held
    std::optional<Hit> softAt_;                            // under the mouse
    std::optional<std::pair<Vec3, std::size_t>> softLast_; // the last touch of a stroke, and its part
    std::vector<SoftLook> softLooks_;
    double physicsTime_ = 0; // goes on when a clip starts over, unless it falls or is hit in it
    std::string simulated_;  // the model and the clip that these belong to
    std::vector<std::unique_ptr<SoftSolver>> moments_; // one for each step from the start, to go back to
    std::unique_ptr<SoftSolver> later_;                // after those
    std::size_t laterStep_ = 0;
    [[nodiscard]] const SoftSolver& physicsAt(double seconds);
    Facing trying_;
    std::optional<Rig> previewRig_;
    const std::string previewScene_ = "editor preview";
    int lastX_ = 0, lastY_ = 0;
    Subscription buttons_, moves_, wheel_;
};

} // namespace accursed
