// Made by AI
// Painting physics in the picture: turns the mouse into touches of a brush. What a touch does is in soft_paint.cpp.

#include <algorithm>
#include <cmath>

#include "accursed/editor/viewport.hpp"
#include "accursed/world/geometry.hpp"

namespace accursed {

using namespace geometry;

void Viewport::paintPhysics(bool on) {
    if (!physics_ || on == softPainting_) return;
    cancel();
    playing_ = false;
    softPainting_ = on;
    softAt_.reset();
    softLooks_.clear();
    refresh();
    tell();
}

void Viewport::fillPhysics() {
    changeSubstances([&](Substance& substance) { substance.paint = filled(substance, softBrush); });
}

void Viewport::clearPhysics() {
    changeSubstances([](Substance& substance) { substance.paint.reset(); });
}

void Viewport::changeSubstances(const std::function<void(Substance&)>& change) {
    Model model = editor_.model();
    bool any = false;
    for (const auto i : editor_.selection()) {
        Substance& substance = model.parts.at(i).substance;
        const Substance before = substance;
        change(substance);
        any |= substance != before;
    }
    if (!any) return;
    editor_.change(std::move(model));
    if (onSoftChange) onSoftChange();
    refresh();
    tell();
}

// The model in the colors of the paint. Only parts that changed are made again.
void Viewport::showSoftPaint() {
    const auto& parts = editor_.model().parts;
    Look look;
    look.size = {};
    std::vector<SoftLook> now;
    for (const auto& part : parts) {
        const auto old = std::find_if(softLooks_.begin(), softLooks_.end(), [&](const SoftLook& each) {
            return each.what == softBrush.what && each.substance == part.substance && each.mesh == part.mesh && each.look.position == part.position && each.look.size == part.size && each.look.turn == part.turn;
        });
        now.push_back(old != softLooks_.end() ? *old : SoftLook{softBrush.what, part.substance, part.mesh, softLook(part, softBrush.what)});
        look.parts.push_back(now.back().look);
    }
    softLooks_ = std::move(now);
    rendering_.setLook(previewScene_, modelObject_, look);
    rendering_.setLights(previewScene_, modelObject_, {});
}

void Viewport::touchSoft(const Hit& hit) {
    Model model = editor_.model();
    const double radius = softSize * unitsPerPixel(hit.point);
    SoftBrush tip = softBrush;
    tip.smooth |= softSmooths_;
    const auto touch = [&](std::size_t i, const std::vector<SoftDab>& dabs) { model.parts[i].substance.paint = brushed(model.parts[i], tip, dabs); };
    std::vector<SoftDab> dabs{{hit.point, radius}};
    if (softBothSides) {
        const Vec3 other{-hit.point.x, hit.point.y, hit.point.z};
        const Vec3 place = model.parts.at(hit.part).position;
        const auto twin = std::find_if(model.parts.begin(), model.parts.end(), [&](const ModelPart& part) {
            const Vec3 off = minus(part.position, {-place.x, place.y, place.z});
            const Vec3 size = minus(part.size, model.parts[hit.part].size);
            return dot(off, off) < 1e-4 && dot(size, size) < 1e-4;
        });
        if (std::abs(place.x) < 0.01) dabs.push_back({other, radius});
        else if (twin != model.parts.end() && twin->mirrorOf.empty() && model.parts[hit.part].mirrorOf.empty()) {
            const auto i = static_cast<std::size_t>(twin - model.parts.begin());
            // One that follows this part does so by itself.
            if (std::none_of(model.parts.begin(), model.parts.end(), [&](const ModelPart& part) { return part.mirrorOf == twin->name; })) touch(i, {{other, radius}});
        }
    }
    touch(hit.part, dabs);
    editor_.drag(std::move(model));
    softLast_ = {hit.point, hit.part};
}

bool Viewport::pressSoft(const MouseButtonChanged& button) {
    if (button.button != MouseButton::left) return false;
    if (!button.down) {
        if (!softLast_) return false;
        softLast_.reset();
        editor_.endDrag();
        refresh();
        if (onSoftChange) onSoftChange();
        tell();
        return true;
    }
    if (playing_) play(false); // back to the paint
    const auto hit = hitBy(rayAt(button.x + 0.5, button.y + 0.5));
    if (!hit) return false; // turns the view
    softSmooths_ = button.shift;
    editor_.select(hit->part);
    editor_.beginDrag();
    touchSoft(*hit);
    softAt_ = hit;
    refresh();
    tell();
    return true;
}

void Viewport::softTo(int x, int y) {
    softAt_ = hitBy(rayAt(x + 0.5, y + 0.5), softLast_ ? std::optional(softLast_->second) : std::nullopt);
    if (!softLast_) return drawMarks();
    // Touches close together, or a fast stroke would leave gaps.
    const Vec3 from = onScreen(softLast_->first);
    const std::size_t part = softLast_->second;
    const int touches = std::min(static_cast<int>(std::hypot(x - from.x, y - from.y) / std::max(softSize / 4.0, 4.0)), 12);
    for (int i = 1; i <= touches; ++i) {
        const double along = static_cast<double>(i) / touches;
        if (const auto hit = hitBy(rayAt(from.x + (x - from.x) * along, from.y + (y - from.y) * along), part)) touchSoft(*hit);
    }
    refresh();
}

} // namespace accursed
