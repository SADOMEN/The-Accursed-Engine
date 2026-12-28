// Made by AI
// The cameras that come with the engine. To change how an environment looks,
// change the numbers in addDefaultCameras at the bottom.

#include "accursed/rendering/camera.hpp"

#include <cmath>

namespace accursed {

namespace {

Vec3 plus(const Vec3& a, const Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }

Vec3 unit(const Vec3& v) {
    const double length = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    return {v.x / length, v.y / length, v.z / length};
}

// Keeps a fixed distance and direction from whatever it looks at.
class FollowCamera final : public Camera {
public:
    // offset is where the eye sits compared with the focus. Every camera here
    // looks straight ahead along x, so right is always +x on screen.
    // heightAxis is the direction that points up in the world.
    FollowCamera(Vec3 offset, Axis heightAxis, CameraView settings) : offset_(offset), view_(settings) {
        view_.right = {1, 0, 0};
        view_.forward = unit({0, -offset.y, -offset.z});
        view_.up = heightAxis == Axis::z ? Vec3{0, -view_.forward.z, view_.forward.y}
                                         : Vec3{0, view_.forward.z, -view_.forward.y};
        view_.towardsLight = unit(view_.towardsLight);
    }

    CameraView look(Vec3 focus) const override {
        CameraView view = view_;
        view.eye = plus(focus, offset_);
        return view;
    }

private:
    Vec3 offset_;
    CameraView view_;
};

} // namespace

void addDefaultCameras(PartShelf<Camera>& cameras) {
    // 2D: straight on, with no depth.
    cameras.add("flat-camera", [] {
        return std::make_unique<FollowCamera>(
            Vec3{0, 0, -100}, Axis::y, CameraView{.heightShown = 12, .furthest = 200, .flat = true});
    });
    // 2.5D side view: slightly raised, so the depth can be seen. Larger z is further away.
    cameras.add("side-camera", [] {
        return std::make_unique<FollowCamera>(
            Vec3{0, 3, -14}, Axis::y, CameraView{.angleShown = 45, .towardsLight = {-0.4, 0.8, -0.6}});
    });
    // 2.5D angled view: looking down at the ground, where z is height.
    cameras.add("angled-camera", [] {
        return std::make_unique<FollowCamera>(
            Vec3{0, -60, 60}, Axis::z,
            CameraView{.heightShown = 14, .furthest = 300, .towardsLight = {-0.4, -0.5, 0.9}});
    });
    // 3D: behind and above.
    cameras.add("perspective-camera", [] {
        return std::make_unique<FollowCamera>(
            Vec3{0, 6, -11}, Axis::y, CameraView{.angleShown = 55, .towardsLight = {-0.5, 0.9, -0.4}});
    });
}

} // namespace accursed
