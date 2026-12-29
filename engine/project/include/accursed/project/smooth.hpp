// Made by AI
#pragma once

// Smooth shading: makes a shape of flat faces look round, without changing the shape.

#include <memory>

#include "accursed/rendering/mesh.hpp"

namespace accursed {

constexpr double smoothUpTo = 50; // degrees. Faces that meet at a sharper edge than this keep that edge

// The same shape with the light going smoothly over it. size is how large it is drawn.
[[nodiscard]] std::shared_ptr<const Mesh> smoothMesh(const std::shared_ptr<const Mesh>& mesh, const Vec3& size);

} // namespace accursed
