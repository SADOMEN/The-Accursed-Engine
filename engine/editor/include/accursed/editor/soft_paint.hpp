// Made by AI
#pragma once

// Painting how soft and how jiggly each spot of a part is. It knows nothing about windows or mice.

#include <memory>
#include <vector>

#include "accursed/project/model.hpp"

namespace accursed {

struct SoftBrush {
    enum class What { softness, wobble };
    What what = What::softness;
    double value = 60;    // from 0 to 100, what the brush paints
    double strength = 40; // percent, how much of it stays with each touch
    bool smooth = false;  // makes spots more like what is around them instead
};

// One touch of the brush, in the model.
struct SoftDab {
    Vec3 at;
    double radius = 0; // meters
};

// The paint of a part, or what it has everywhere when it is not painted.
[[nodiscard]] SoftPaint softPaintOf(const Substance& substance);
[[nodiscard]] std::shared_ptr<const SoftPaint> brushed(const ModelPart& part, const SoftBrush& brush, const std::vector<SoftDab>& dabs);
// The whole part at once.
[[nodiscard]] std::shared_ptr<const SoftPaint> filled(const Substance& substance, const SoftBrush& brush);

// Blue is 0, then green and yellow, and red is 100.
[[nodiscard]] Color softColor(double value);
// The part in those colors, cut fine enough to see them.
[[nodiscard]] LookPart softLook(const ModelPart& part, SoftBrush::What what);

} // namespace accursed
