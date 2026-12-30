// Made by AI
#pragma once

#include <limits>
#include <memory>
#include <optional>
#include <utility>
#include <string>
#include <vector>

#include "accursed/kernel/module.hpp"
#include "accursed/kernel/part_shelf.hpp"
#include "accursed/rendering/backend.hpp"
#include "accursed/rendering/camera.hpp"
#include "accursed/world/scene.hpp"

namespace accursed {

// One piece of an object made of several, placed compared with the object.
struct LookPart {
    Vec3 position;
    Turn turn;
    Vec3 size{1, 1, 1};
    Color color;
    std::shared_ptr<const Mesh> mesh; // empty for a box. Its points go from -0.5 to 0.5, and size stretches it
    bool light = true;                // false for one even colour, however it is turned
    std::shared_ptr<const Image> skin; // painted over the color. The mesh has to say where each corner is in it
    bool cutout = false;              // clear pixels of the skin are holes
    float clear = 0;                  // how much one sees through it, from 0 to 1. Such things cast no shadow
};

// How an object is drawn: as one coloured box, or as several.
struct Look {
    Color color;
    Vec3 size{1, 1, 1};
    int layer = 0; // only used by flat cameras: higher layers cover lower ones
    // When there are any, these are drawn instead of the one box. Flat cameras
    // draw them in this order.
    std::vector<LookPart> parts;
    bool onTop = false; // can be seen through everything else, for marks and handles
    bool glow = false;  // always fully bright, for things that give light themselves
};

// What an object is made of, on top of its look. It stays when the look changes.
struct Material {
    Color tint;
    double shine = 0; // from 0 to 1. Flat cameras never show it
    bool glow = false;
};

// One small cube that belongs to no object, such as a spark. It is always fully bright.
struct Speck {
    Vec3 position;
    double size = 0.1;
    Color color;
    double tall = 1; // how many times as high as it is wide, such as for a raindrop
};

// A lamp, a torch or anything else that shines. It shines in every direction, unless towards is set.
struct Light {
    static constexpr double furthest = 200;
    Color color;
    double reach = 8;    // meters. It fades away until nothing is left there
    double strength = 1; // 2 is twice as bright
    Vec3 position;       // compared with the object it belongs to
    bool insideOwner = true; // shines out of the object it belongs to, instead of being blocked by it
    std::optional<Vec3> towards; // the way a beam shines, compared with the object
    double angle = 70;           // how wide the beam is, in degrees, up to 180
    double clear = 0;            // nothing closer than this, along x, y or z, blocks it
};

// The natural light of a scene, such as the sun or the moon.
struct Daylight {
    Color color;
    double strength = 1;      // 2 is twice as bright, and 0 is no light at all
    std::optional<Vec3> from; // which way it comes from. The camera has a usual one
    double shade = 0.4;       // the part that is left where it does not shine: 0 is black, 1 is no shading
    bool shadows = true;      // for the daylight and for the nearest lights. Flat cameras never have any
};

// Another scene to show in place of everything else for a while, such as a character on a plain floor.
struct Stage {
    std::string scene, camera;
    Vec3 focus;
    Color background;
    Daylight daylight;
};

// A camera that the player turns. It looks at the focus from a distance, or from the focus itself with 0.
struct CameraOrbit {
    double across = 0, down = 0; // degrees. 0 looks towards larger z, and 90 towards larger x
    double away = 10;            // meters
};

// A straight line into the scene. direction has length 1.
struct Sight {
    Vec3 from, direction;
};

// The "rendering" contract. Objects stay invisible until they are given a look.
class Rendering {
public:
    virtual ~Rendering() = default;

    // Shows a scene, using the camera its environment asks for.
    virtual void show(const std::string& scene) = 0;
    // The same, with a different camera.
    virtual void show(const std::string& scene, const std::string& camera) = 0;
    virtual void setLook(const std::string& scene, ObjectId object, const Look& look) = 0;
    virtual void setMaterial(const std::string& scene, ObjectId object, const Material& material) = 0;
    // All the specks of a scene, in place of the ones before.
    virtual void setSpecks(const std::string& scene, std::vector<Speck> specks) = 0;
    virtual void setScreen(const ScreenLook& look) = 0;
    // The lights an object carries. They move with it, also when it has no look.
    // An empty list takes them away.
    virtual void setLights(const std::string& scene, ObjectId object, std::vector<Light> lights) = 0;
    virtual void setDaylight(const Daylight& daylight) = 0;
    // The camera stays at most this many meters from the focus, such as in front of a wall.
    // It only matters to a camera where distance makes things smaller.
    virtual void lookAt(Vec3 focus, double furthest = std::numeric_limits<double>::infinity()) = 0;
    // Turns the camera that is shown another way, if it is one where distance makes things smaller. Nothing
    // gives it back its own way. unseen is not drawn, such as the player whose eyes it looks through.
    virtual void setOrbit(std::optional<CameraOrbit> orbit, ObjectId unseen = 0) = 0;
    // How the camera looks now, wherever a wall keeps it. Nothing for a camera that cannot be turned.
    [[nodiscard]] virtual std::optional<CameraOrbit> orbit() const = 0;
    virtual void setBackground(Color color) = 0;
    // Shows a stage, until it is taken away with nothing. What was shown before goes on behind it, and comes back as it is then.
    virtual void setStage(std::optional<Stage> stage) = 0;
    // A flat picture over everything else, such as text, by a name of your own. left and top
    // are in pixels, and so is its size. Those with later names are drawn last. Null takes it away.
    virtual void setPicture(const std::string& name, std::shared_ptr<const Image> picture, int left, int top) = 0;
    // What is behind a pixel of the picture, counted from the top left.
    [[nodiscard]] virtual Sight sightAt(double x, double y) const = 0;
    // The other way around: which pixel shows a place in the world, also past the edges. Nothing when it is behind the camera.
    [[nodiscard]] virtual std::optional<std::pair<double, double>> pixelOf(const Vec3& place) const = 0;
    // Draws the current picture and returns it.
    [[nodiscard]] virtual Image capture() = 0;

    // Mods add their own cameras here.
    [[nodiscard]] virtual PartShelf<Camera>& cameras() = 0;
};

// The Rendering module that comes with the engine. Pass a different way to make
// a backend to swap the graphics system.
[[nodiscard]] std::unique_ptr<Module> makeRendering(
    PartShelf<GraphicsBackend>::Factory backend = makeGraphics);

} // namespace accursed
