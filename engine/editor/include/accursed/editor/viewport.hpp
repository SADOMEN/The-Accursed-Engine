#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "accursed/editor/model_editor.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/platform/platform.hpp"
#include "accursed/project/game_files.hpp"
#include "accursed/world/world_module.hpp"

namespace accursed {

enum class Tool { move, resize, paint };

// Where the editor's camera is. It circles around the focus.
struct Orbit {
    Vec3 focus;
    double across = 30, down = 20; // degrees. 0 and 0 looks straight at the front
    double distance = 5;
};

// The picture in the middle of the editor: draws the model, and turns mouse
// movements into changes.
class Viewport {
public:
    // The kernel must be running, with platform, world and rendering modules.
    Viewport(Kernel& kernel, ModelEditor& editor);

    Tool tool = Tool::move;
    Color paint{0.86f, 0.25f, 0.25f};
    // Called after the mouse selects or changes something.
    std::function<void()> onChange;

    // Call after changing the model in any other way.
    void refresh();
    // Moves the camera so that the whole model can be seen, and
    // whatever is next to it.
    void frame();
    void turnTo(double across, double down);
    [[nodiscard]] const Orbit& orbit() const { return *orbit_; }

    // What to show next to the model.
    void showAlone();
    void showBeside(Model other);
    // Puts the model where the scene's player starts.
    void showIn(const SceneData& scene);

    // Where a position in the model is in the picture, in pixels.
    [[nodiscard]] Vec3 onScreen(Vec3 position) const;

private:
    struct Ray {
        Vec3 from, direction;
    };
    struct Hit {
        std::size_t part = 0;
        double distance = 0;
        Vec3 point;
        int side = 0;    // the direction the surface faces, as the part's own x, y or z
        double sign = 1; // and which way along it
    };
    struct Drag {
        ModelPart start;
        Vec3 point;     // where it was grabbed
        Vec3 direction; // resize: the way the side faces. Move: the way the flat surface it slides on faces
        int side = 0;
        double sign = 1;
    };

    [[nodiscard]] Ray rayAt(int x, int y) const;
    [[nodiscard]] std::optional<Hit> hitBy(const Ray& ray) const;
    void press(const MouseButtonChanged& button);
    void moved(int x, int y);
    void placeBeside();
    void clearComparison();
    void drawSelection();
    [[nodiscard]] Scene& scene() const;

    ModelEditor& editor_;
    Platform& platform_;
    World& world_;
    Rendering& rendering_;
    std::shared_ptr<Orbit> orbit_ = std::make_shared<Orbit>();
    ObjectId modelObject_ = 0, selectionObject_ = 0;
    std::vector<ObjectId> comparison_;
    std::optional<Model> beside_;
    bool inTerrain_ = false;
    std::optional<Drag> drag_;
    std::optional<MouseButton> looking_; // the button that is turning or sliding the view
    int lastX_ = 0, lastY_ = 0;
    Subscription buttons_, moves_, wheel_;
};

} // namespace accursed
