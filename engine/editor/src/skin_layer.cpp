// The skin layer: painting on the model with the mouse. How a brush changes a
// skin is in skin_tools.cpp.

#include <algorithm>
#include <cmath>
#include <map>
#include <string_view>

#include "accursed/editor/viewport.hpp"
#include "accursed/world/geometry.hpp"

namespace accursed {

namespace {

using namespace geometry;

// ---- Numbers worth changing ----
constexpr Color lineColor{0.10f, 0.10f, 0.12f}, nameColor{1.0f, 0.85f, 0.2f};
constexpr double lineWidth = 1.4; // pixels on the screen
constexpr double leastPixel = 5;  // pixels on the screen. The lines between smaller ones are left out
constexpr double nameWidth = 0.7; // of a side
constexpr double lineLift = 0.001, nameLift = 0.004; // meters above the surface

// Only the letters in the names of the sides. Each row is three dots wide, from the top.
const std::map<char, std::array<int, 5>> letters{
    {'A', {2, 5, 7, 5, 5}}, {'B', {6, 5, 6, 5, 6}}, {'C', {3, 4, 4, 4, 3}}, {'E', {7, 4, 6, 4, 7}}, {'F', {7, 4, 6, 4, 4}},
    {'G', {3, 4, 5, 5, 3}}, {'H', {5, 5, 7, 5, 5}}, {'I', {7, 2, 2, 2, 7}}, {'K', {5, 5, 6, 5, 5}}, {'L', {4, 4, 4, 4, 7}},
    {'M', {5, 7, 7, 5, 5}}, {'N', {6, 5, 5, 5, 5}}, {'O', {2, 5, 5, 5, 2}}, {'P', {6, 5, 6, 4, 4}}, {'R', {6, 5, 6, 5, 5}},
    {'T', {7, 2, 2, 2, 2}}};

// Rectangles on the sides of a cuboid, all in one shape.
class Marks {
public:
    Marks(const ModelPart& part, double lift) : part_(part), lift_(lift), turned_(rotation(part.turn)) {}
    // From 0 to 1, across and down the side.
    void add(Side side, double left, double top, double right, double bottom) {
        Mesh::Face face;
        const Vec3 out = apply(turned_, times(plus(onSide(side, 0, 0), onSide(side, 1, 1)), lift_));
        for (const auto& [x, y] : {std::pair{left, top}, {right, top}, {right, bottom}, {left, bottom}}) {
            const Vec3 own = onSide(side, x, y);
            face.push_back(static_cast<std::uint32_t>(mesh_.points.size()));
            mesh_.points.push_back(plus(apply(turned_, {own.x * part_.size.x, own.y * part_.size.y, own.z * part_.size.z}), out));
        }
        mesh_.faces.push_back(std::move(face));
    }
    LookPart look(const Color& color) { return {.position = part_.position, .color = color, .mesh = std::make_shared<const Mesh>(std::move(mesh_)), .light = false}; }

private:
    const ModelPart& part_;
    double lift_;
    Rotation turned_;
    Mesh mesh_;
};

} // namespace

void Viewport::paintSkins(bool on) {
    cancel();
    if (on) {
        editing_ = false;
        // One part at a time, and always one, so its pixels can be shown.
        editor_.select(editor_.selected().value_or(0));
    }
    skinning_ = on;
    hover_.clear();
    refresh();
    tell();
}

void Viewport::showGuides(bool show) {
    guides_ = show;
    drawMarks();
}

void Viewport::setDetail(int detail) {
    if (!editor_.selectedPart()) return;
    ModelPart part = *editor_.selectedPart();
    part.skin = std::make_shared<const Image>(withDetail(part, detail));
    editor_.change(part);
    refresh();
    tell();
}

void Viewport::clearSelectedSkin() {
    if (!editor_.selectedPart()) return;
    ModelPart part = *editor_.selectedPart();
    part.skin.reset();
    editor_.change(part);
    refresh();
    tell();
}

// The lines between pixels, and the name of each side.
void Viewport::drawGuides(Look& look) const {
    const ModelPart* part = editor_.selectedPart();
    if (!part || !isCuboid(*part)) return;
    const int count = detail(*part);
    Marks lines(*part, lineLift), names(*part, nameLift);
    const Rotation turned = rotation(part->turn);
    const auto screen = [&](Side side, double x, double y) {
        const Vec3 own = onSide(side, x, y);
        return onScreen(plus(part->position, apply(turned, {own.x * part->size.x, own.y * part->size.y, own.z * part->size.z})));
    };
    for (int s = 0; s < 6; ++s) {
        const Side side = static_cast<Side>(s);
        // How large the side is on the screen, so the lines have the same width everywhere.
        const Vec3 corner = screen(side, 0, 0), over = minus(screen(side, 1, 0), corner), under = minus(screen(side, 0, 1), corner);
        const double area = over.x * under.y - over.y * under.x;
        if (area <= 0) continue; // seen from behind
        const double wide = area / std::max(std::hypot(under.x, under.y), 1e-6), tall = area / std::max(std::hypot(over.x, over.y), 1e-6);
        for (int i = 0; i <= count; ++i) {
            const double at = static_cast<double>(i) / count, halfX = lineWidth / 2 / std::max(wide, 1.0), halfY = lineWidth / 2 / std::max(tall, 1.0);
            const bool outer = i == 0 || i == count;
            if (outer || wide / count >= leastPixel) lines.add(side, at - halfX, 0, at + halfX, 1);
            if (outer || tall / count >= leastPixel) lines.add(side, 0, at - halfY, 1, at + halfY);
        }
        if (stroking_ || !hover_.empty()) continue; // out of the way while painting
        const std::string_view name = sideName(side);
        // Letters keep their shape on sides that are not square.
        const auto along = [&](const Vec3& to) {
            const Vec3 way = minus(to, onSide(side, 0, 0));
            return std::abs(way.x) * part->size.x + std::abs(way.y) * part->size.y + std::abs(way.z) * part->size.z;
        };
        const double width = along(onSide(side, 1, 0)), height = along(onSide(side, 0, 1));
        const double dots = static_cast<double>(name.size()) * 4 - 1;
        const double dot = std::min(width * nameWidth / dots, height * nameWidth / 5);
        const double x = 0.5 - dots * dot / width / 2, y = 0.5 - 5 * dot / height / 2;
        for (std::size_t i = 0; i < name.size(); ++i) {
            const auto& rows = letters.at(static_cast<char>(name[i] - 'a' + 'A'));
            for (int row = 0; row < 5; ++row) {
                for (int column = 0; column < 3; ++column) {
                    if ((rows.at(static_cast<std::size_t>(row)) >> (2 - column) & 1) == 0) continue;
                    const double left = x + (static_cast<double>(i) * 4 + column) * dot / width, top = y + row * dot / height;
                    names.add(side, left, top, left + dot / width, top + dot / height);
                }
            }
        }
    }
    look.parts.push_back(lines.look(lineColor));
    if (!stroking_ && hover_.empty()) look.parts.push_back(names.look(nameColor));
}

// True when the button was used for painting.
bool Viewport::pressSkin(const MouseButtonChanged& button) {
    if (button.button != MouseButton::left) return false;
    if (!button.down) {
        if (!stroking_) return false;
        strokeTo(button.x, button.y);
        endStroke();
        return true;
    }
    const auto hit = hitBy(rayAt(button.x + 0.5, button.y + 0.5));
    if (!hit) {
        looking_ = button.shift ? Looking::sliding : Looking::turning;
        lookButton_ = MouseButton::left;
        return true;
    }
    const ModelPart& part = editor_.model().parts.at(hit->part);
    editor_.select(hit->part);
    if (skinTool == SkinTool::fill || skinTool == SkinTool::pick) {
        const Pixel pixel = isCuboid(part) ? pixelAt(part, hit->face, hit->point, detail(part)) : nearestPixel(part, hit->point, hit->normal);
        if (skinTool == SkinTool::fill) fillAt(hit->part, pixel);
        else pickAt(hit->part, pixel);
        return true;
    }
    editor_.beginDrag();
    stroking_ = true;
    lastFlat_.reset();
    lastX_ = button.x;
    lastY_ = button.y;
    strokeTo(button.x, button.y);
    return true;
}

void Viewport::fillAt(std::size_t part, Pixel pixel) {
    Model model = editor_.model();
    ModelPart& piece = model.parts.at(part);
    piece.skin = filled(piece, pixel, paint, detail(piece));
    editor_.change(std::move(model));
    refresh();
    tell();
}

void Viewport::pickAt(std::size_t part, Pixel pixel) {
    paint = colorAt(editor_.model().parts.at(part), pixel);
    skinTool = SkinTool::brush; // to use it right away
    refresh();
    tell();
}

// Paints from where the mouse was to where it is, without gaps.
void Viewport::strokeTo(double x, double y) {
    const double wayX = x - lastX_, wayY = y - lastY_;
    const int steps = std::clamp(static_cast<int>(std::hypot(wayX, wayY) / 2), 1, 64);
    for (int i = 1; i <= steps; ++i) {
        const Ray ray = rayAt(lastX_ + wayX * i / steps + 0.5, lastY_ + wayY * i / steps + 0.5);
        paintAlong(ray);
        if (bothSides) paintAlong({{-ray.from.x, ray.from.y, ray.from.z}, {-ray.direction.x, ray.direction.y, ray.direction.z}});
    }
    lastX_ = static_cast<int>(x);
    lastY_ = static_cast<int>(y);
    showStrokes();
}

void Viewport::paintAlong(const Ray& ray) {
    const auto hit = hitBy(ray);
    if (!hit) return;
    strokeOn(hit->part, [&](Stroke& stroke) {
        const ModelPart& part = editor_.model().parts.at(hit->part);
        if (isCuboid(part)) stroke.at(pixelAt(part, hit->face, hit->point, stroke.detail()));
        else stroke.at(hit->point, hit->normal);
    });
}

void Viewport::strokeOn(std::size_t index, const std::function<void(Stroke&)>& paintOn) {
    const ModelPart& part = editor_.model().parts.at(index);
    auto found = strokes_.find(index);
    if (found == strokes_.end()) {
        found = strokes_.emplace(index, Stroke(part, brush, paint, skinTool == SkinTool::erase, detail(part))).first;
    }
    paintOn(found->second);
}

void Viewport::showStrokes() {
    Model model = editor_.model();
    for (const auto& [part, stroke] : strokes_) model.parts.at(part).skin = stroke.skin();
    editor_.drag(std::move(model));
    refresh();
    tell();
}

void Viewport::endStroke() {
    if (!stroking_) return;
    stroking_ = false;
    lastFlat_.reset();
    strokes_.clear();
    editor_.endDrag();
    refresh();
    tell();
}

void Viewport::paintFlat(Pixel pixel) {
    const auto selected = editor_.selected();
    if (!skinning_ || !selected || !isCuboid(*editor_.selectedPart())) return;
    if (!stroking_) {
        if (skinTool == SkinTool::fill) return fillAt(*selected, pixel);
        if (skinTool == SkinTool::pick) return pickAt(*selected, pixel);
        editor_.beginDrag();
        stroking_ = true;
        lastFlat_ = pixel;
    }
    strokeOn(*selected, [&](Stroke& stroke) {
        const int wide = stroke.detail();
        // Joined to the last pixel, unless that was on another side.
        const Pixel from = lastFlat_ && lastFlat_->x / wide == pixel.x / wide && lastFlat_->y / wide == pixel.y / wide ? *lastFlat_ : pixel;
        const int steps = std::max({std::abs(pixel.x - from.x), std::abs(pixel.y - from.y), 1});
        for (int i = 0; i <= steps; ++i) {
            stroke.at({from.x + static_cast<int>(std::lround(static_cast<double>(pixel.x - from.x) * i / steps)),
                       from.y + static_cast<int>(std::lround(static_cast<double>(pixel.y - from.y) * i / steps))});
        }
    });
    lastFlat_ = pixel;
    showStrokes();
}

// Tells which side and pixel is under the mouse.
void Viewport::hover(int x, int y) {
    std::string words;
    if (const auto hit = hitBy(rayAt(x + 0.5, y + 0.5))) {
        const ModelPart& part = editor_.model().parts.at(hit->part);
        words = part.name;
        if (isCuboid(part)) {
            const int count = detail(part);
            const Pixel pixel = pixelAt(part, hit->face, hit->point, count);
            words += std::string("  ") + sideName(sideOfFace(hit->face)) + "  pixel " + std::to_string(pixel.x % count + 1) + ", " +
                     std::to_string(pixel.y % count + 1) + " of " + std::to_string(count) + " x " + std::to_string(count);
        } else {
            words += "  painted shape, " + std::to_string(detail(part)) + " x " + std::to_string(detail(part));
        }
    }
    if (words == hover_) return;
    const bool wasOver = !hover_.empty();
    hover_ = words;
    if (wasOver != !words.empty()) drawMarks();
    tell();
}

} // namespace accursed