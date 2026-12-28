// Made by AI
#pragma once

#include "accursed/kernel/part_shelf.hpp"
#include "accursed/world/environment.hpp"

namespace accursed {

// Where a camera is and how it sees. right, up and forward each have length 1
// and are at right angles to each other.
struct CameraView {
    Vec3 eye, right, up, forward;
    // How much of the world fits from top to bottom, for a camera where distance
    // does not make things smaller. Zero means a normal perspective camera.
    double heightShown = 0;
    double angleShown = 50; // degrees from top to bottom, for a perspective camera
    double nearest = 0.1, furthest = 500;
    bool flat = false;      // every side is equally bright, drawn in layer order
    Vec3 towardsLight{0, 1, 0}; // where the daylight comes from
};

class Camera {
public:
    virtual ~Camera() = default;
    [[nodiscard]] virtual CameraView look(Vec3 focus) const = 0;
};

// Adds flat-camera, side-camera, angled-camera and perspective-camera.
void addDefaultCameras(PartShelf<Camera>& cameras);

} // namespace accursed
