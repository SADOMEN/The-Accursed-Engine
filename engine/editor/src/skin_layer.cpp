// Made by AI
// The skin layer: painting on the model with the mouse. How a brush changes a
// skin is in skin_tools.cpp.

#include <algorithm>
#include <cmath>
#include <map>
#include <string_view>

#include "accursed/editor/viewport.hpp"
#include "accursed/project/paint_layers.hpp"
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

// Lines on the surface of a shape, all in one shape.
class Lines {
public:
    // width is in meters, and side is the way across the line.
    void add(const Vec3& a, const Vec3& b, const Vec3& side, const Vec3& normal, double width) {
        const Vec3 half = times(side, width / 2), out = times(normal, lineLift);
        Mesh::Face face;
        for (const Vec3& p : {minus(a, half), minus(b, half), plus(b, half), plus(a, half)}) {
            face.push_back(static_cast<std::uint32_t>(mesh_.points.size()));
            mesh_.points.push_back(plus(p, out));
        }
        // Both ways around, so it does not matter from which side it is seen.
        mesh_.faces.emplace_back(face.rbegin(), face.rend());
        mesh_.faces.push_back(std::move(face));
    }
    void drawOn(Look& look, const Color& color) {
        if (!mesh_.faces.empty()) look.parts.push_back({.color = color, .mesh = std::make_shared<const Mesh>(std::move(mesh_)), .light = false});
    }

private:
    Mesh mesh_;
};

} // namespace

// ---- Layers of paint ----

std::size_t Viewport::layerIn(const ModelPart& part) const { return std::min(layer_, layerCount(part) - 1); }

std::shared_ptr<const Image> Viewport::paintOf(const ModelPart& part, bool onGrid) const {
    const PaintLayer layer = layerOf(part, layerIn(part));
    return onGrid ? layer.gridSkin : layer.skin;
}

void Viewport::setPaint(ModelPart& part, bool onGrid, std::shared_ptr<const Image> picture) const {
    PaintLayer layer = layerOf(part, layerIn(part));
    if (onGrid) layer.gridSkin = withEdges(std::move(picture), *part.grids);
    else layer.skin = std::move(picture);
    setLayer(part, layerIn(part), std::move(layer));
}

std::size_t Viewport::layer() const {
    const ModelPart* part = editor_.selectedPart();
    return part ? layerIn(*part) : 0;
}

void Viewport::chooseLayer(std::size_t layer) {
    if (stroking_) return;
    layer_ = layer;
    said_.clear();
    refresh();
    tell();
}

void Viewport::changeLayers(const std::function<void(ModelPart&)>& change, std::size_t next) {
    if (stroking_ || !editor_.selectedPart()) return;
    ModelPart part = *editor_.selectedPart();
    change(part);
    editor_.change(part);
    chooseLayer(next);
}

void Viewport::newLayer() {
    changeLayers([&](ModelPart& part) { addLayer(part, layer()); }, layer() + 1);
}
void Viewport::copyThisLayer() {
    changeLayers([&](ModelPart& part) { copyLayer(part, layer()); }, layer() + 1);
}
void Viewport::removeThisLayer() {
    changeLayers([&](ModelPart& part) { removeLayer(part, layer()); }, layer() == 0 ? 0 : layer() - 1);
}
void Viewport::mergeThisLayer() {
    if (layer() > 0) changeLayers([&](ModelPart& part) { mergeDown(part, layer()); }, layer() - 1);
}
void Viewport::moveThisLayer(int by) {
    const ModelPart* part = editor_.selectedPart();
    const auto to = static_cast<std::ptrdiff_t>(layer()) + by;
    if (!part || to < 0 || to >= static_cast<std::ptrdiff_t>(layerCount(*part))) return;
    changeLayers([&](ModelPart& changed) { moveLayer(changed, layer(), static_cast<std::size_t>(to)); }, static_cast<std::size_t>(to));
}
void Viewport::setThisLayer(const std::string& name, bool shown, double strength) {
    changeLayers([&](ModelPart& part) {
        PaintLayer changed = layerOf(part, layer());
        if (!name.empty()) changed.name = name;
        changed.shown = shown;
        changed.strength = strength;
        setLayer(part, layer(), std::move(changed));
    }, layer());
}

// Whether painting on a part can be seen. If not, it says so.
bool Viewport::canPaint(std::size_t part) {
    const PaintLayer on = layerOf(editor_.model().parts.at(part), layerIn(editor_.model().parts.at(part)));
    if (on.shown && on.strength > 0) return true;
    sayAboutFace("The layer " + on.name + " is hidden. Show it first to paint on it", false);
    return false;
}

void Viewport::paintSkins(bool on) {
    cancel();
    if (on) {
        editing_ = sculpting_ = false;
        // One part at a time, and always one, so its pixels can be shown.
        editor_.select(editor_.selected().value_or(0));
    }
    skinning_ = on;
    pointed_.reset();
    said_.clear();
    hoverFace_.reset();
    hover_.clear();
    refresh();
    tell();
}

void Viewport::chooseSkinTool(SkinTool tool) {
    skinTool = tool;
    hoverFace_.reset(); // worked out again when the mouse moves
    hover_.clear();
    drawMarks();
    tell();
}

void Viewport::showGuides(bool show) {
    guides_ = show;
    drawMarks();
}

std::optional<int> Viewport::activeGrid() const {
    const ModelPart* part = editor_.selectedPart();
    if (!part || !part->grids || activeGridPart_ != *editor_.selected()) return std::nullopt;
    return activeGrid_ >= 0 && activeGrid_ < static_cast<int>(part->grids->grids.size()) ? std::optional(activeGrid_) : std::nullopt;
}

GridSize Viewport::gridSize() const { return gridSize_.width > 0 ? gridSize_ : tiles ? GridSize{8, 8} : GridSize{16, 16}; }

GridSize Viewport::shownSize() const {
    const ModelPart* part = editor_.selectedPart();
    if (!part) return {};
    if (const auto grid = activeGrid()) {
        const PixelArea& area = part->grids->grids.at(static_cast<std::size_t>(*grid));
        return {area.width, area.height};
    }
    if (skinTool == SkinTool::grid && !isCuboid(*part)) return gridSize();
    return {detail(*part), detail(*part)};
}

bool Viewport::anySize() const {
    const ModelPart* part = editor_.selectedPart();
    return part && (isCuboid(*part) || activeGrid() || skinTool == SkinTool::grid);
}

std::vector<int> Viewport::shownChoices() const {
    const ModelPart* part = editor_.selectedPart();
    if (!part) return {};
    if (anySize()) return {8, 16, 32, 64};
    return detailChoices(*part);
}

void Viewport::setSize(GridSize size) {
    if (!editor_.selectedPart() || size == shownSize()) return;
    const bool any = anySize();
    ModelPart part = *editor_.selectedPart();
    const auto choices = detailChoices(part);
    const bool plain = size.width == size.height && std::find(choices.begin(), choices.end(), size.width) != choices.end();
    if (any && (std::min(size.width, size.height) < 1 || std::max(size.width, size.height) > GridSize::most)) return;
    if (const auto grid = activeGrid()) {
        editor_.change(withGridSize(std::move(part), *grid, size));
        gridSize_ = size;
    } else if (skinTool == SkinTool::grid && !isCuboid(part)) {
        gridSize_ = size; // for the next one
    } else if (plain) {
        editor_.change(eachLayer(part, [&](ModelPart one) {
            one.skin = std::make_shared<const Image>(withDetail(one, size.width));
            return one;
        }));
    } else if (isCuboid(part)) {
        editor_.change(withSideGrids(std::move(part), size));
        gridSize_ = size;
        activeGridPart_ = *editor_.selected();
        for (int f = 0; f < 6; ++f) {
            if (sideOfFace(static_cast<std::size_t>(f)) == Side::front) activeGrid_ = f; // one for each face, in the same order
        }
    }
    refresh();
    tell();
}

void Viewport::clearSelectedSkin() {
    if (!editor_.selectedPart()) return;
    ModelPart part = *editor_.selectedPart();
    if (part.gridSkin) {
        Image blank = *part.gridSkin; // the grids stay
        std::fill(blank.pixels.begin(), blank.pixels.end(), std::uint8_t{0});
        blank.glow.clear();
        blank.surface.clear();
        setPaint(part, true, std::make_shared<const Image>(std::move(blank)));
    }
    setPaint(part, false, nullptr);
    editor_.change(part);
    refresh();
    tell();
}

bool Viewport::insertGrids() {
    if (!editing_ || busy() || !editor_.selectedPart()) return false;
    const auto faces = selectedFaces(activeMesh());
    if (faces.empty()) return false;
    const ModelPart& part = *editor_.selectedPart();
    const std::size_t index = *editor_.selected();
    if (!isCuboid(part)) { // the sides of a cuboid are grids already
        editor_.change(withGrids(part, faces, gridSize()));
        activeGridPart_ = index;
        activeGrid_ = editor_.selectedPart()->grids ? static_cast<int>(editor_.selectedPart()->grids->grids.size()) - 1 : -1;
    }
    skinTool = SkinTool::brush;
    paintSkins(true);
    return true;
}

void Viewport::setGlowLight(double strength, double reach) {
    if (!editor_.selectedPart()) return;
    ModelPart part = *editor_.selectedPart();
    part.glowStrength = strength;
    part.glowReach = reach;
    editor_.change(part);
    refresh();
    tell();
}

void Viewport::removeGrid() {
    const auto grid = activeGrid();
    if (!grid) return;
    cancel();
    editor_.change(withoutGrid(*editor_.selectedPart(), *grid));
    activeGrid_ = -1;
    refresh();
    tell();
}

// With the grid tool: a click puts a grid on one face, or chooses the one it has.
void Viewport::putGrid(const Hit& hit, bool everyFace) {
    const ModelPart& part = editor_.model().parts.at(hit.part);
    if (isCuboid(part)) return;
    activeGridPart_ = hit.part;
    std::set<FaceId> faces{hit.face};
    if (everyFace) {
        for (FaceId f = 0; f < part.mesh->faces.size(); ++f) faces.insert(f);
    } else if (const auto* use = gridOn(part, hit.face)) {
        const auto sharing = std::count_if(part.grids->faces.begin(), part.grids->faces.end(), [&](const auto& other) { return other.grid == use->grid; });
        if (sharing == 1) {
            activeGrid_ = use->grid;
            return;
        }
    }
    editor_.change(withGrids(part, faces, gridSize()));
    const auto* use = gridOn(editor_.model().parts.at(hit.part), hit.face);
    activeGrid_ = use ? use->grid : -1;
}

// The lines between pixels, and the name of each side.
void Viewport::drawGuides(Look& look, Look& marks) const {
    if (hoverFace_ && hoverFace_->first < editor_.model().parts.size()) {
        // Where a click would put a grid.
        const Mesh mesh = meshOf(editor_.model().parts[hoverFace_->first]);
        if (hoverFace_->second < mesh.faces.size()) {
            const auto& face = mesh.faces[hoverFace_->second];
            const Vec3 normal = faceNormal(mesh, face);
            Lines outline;
            for (std::size_t i = 0; i < face.size(); ++i) {
                const Vec3 &a = mesh.points[face[i]], &b = mesh.points[face[(i + 1) % face.size()]];
                outline.add(a, b, unit(cross(normal, minus(b, a))), normal, unitsPerPixel(a) * 3);
            }
            outline.drawOn(marks, nameColor);
        }
    }
    const ModelPart* part = editor_.selectedPart();
    if (!part || !guides_) return;
    if (!isCuboid(*part)) {
        drawGridGuides(*part, look);
        return;
    }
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

// The pixel lines of grids. Each triangle of a face has its own, because a face that was bent has no single direction.
void Viewport::drawGridGuides(const ModelPart& part, Look& look) const {
    if (!part.grids) return;
    const Mesh mesh = meshOf(part);
    const auto active = activeGrid();
    Lines inside, border;
    // How many pixels of the screen one meter across a line takes up.
    const auto pixelsAcross = [&](const Vec3& at, const Vec3& way, const Vec3& side) {
        constexpr double little = 1e-3;
        const Vec3 middle = onScreen(at), along = minus(onScreen(plus(at, times(way, little))), middle), over = minus(onScreen(plus(at, times(side, little))), middle);
        const double length = std::hypot(along.x, along.y);
        return length > 1e-9 ? std::abs(along.x * over.y - along.y * over.x) / length / little : 0;
    };
    for (FaceId f = 0; f < mesh.faces.size(); ++f) {
        const auto* use = gridOn(part, f);
        if (!use) continue;
        const auto& face = mesh.faces[f];
        double area = 0;
        for (std::size_t i = 0; i < face.size(); ++i) {
            const Vec3 a = onScreen(mesh.points[face[i]]), b = onScreen(mesh.points[face[(i + 1) % face.size()]]);
            area += a.x * b.y - b.x * a.y;
        }
        if (area <= 0) continue; // seen from behind
        const Vec3 normal = faceNormal(mesh, face);
        const PixelArea& area_ = part.grids->grids.at(static_cast<std::size_t>(use->grid));

        for (std::size_t i = 2; i < face.size(); ++i) {
            const std::array<Vec3, 3> at{mesh.points[face[0]], mesh.points[face[i - 1]], mesh.points[face[i]]};
            const std::array<PicturePoint, 3> in{use->corners[0], use->corners[i - 1], use->corners[i]};
            const Vec3 middle = times(plus(at[0], plus(at[1], at[2])), 1.0 / 3);
            for (const bool down : {false, true}) {
                const auto value = [&](std::size_t corner) { return down ? static_cast<double>(in[corner].y) * area_.height : static_cast<double>(in[corner].x) * area_.width; };
                double thick = 0;
                Vec3 side;
                for (int line = static_cast<int>(std::ceil(std::min({value(0), value(1), value(2)}) - 1e-6)); line <= std::max({value(0), value(1), value(2)}) + 1e-6; ++line) {
                    // Where the line crosses the sides of the triangle.
                    std::vector<Vec3> ends;
                    for (std::size_t c = 0; c < 3; ++c) {
                        const std::size_t next = (c + 1) % 3;
                        const double from = value(c), to = value(next);
                        if (std::abs(to - from) < 1e-9 || line < std::min(from, to) - 1e-6 || line > std::max(from, to) + 1e-6) continue;
                        const Vec3 point = plus(at[c], times(minus(at[next], at[c]), (line - from) / (to - from)));
                        if (ends.empty() || dot(minus(point, ends[0]), minus(point, ends[0])) > 1e-12) ends.push_back(point);
                    }
                    if (ends.size() < 2) continue;
                    if (thick == 0) {
                        const Vec3 way = unit(minus(ends[1], ends[0]));
                        side = cross(normal, way);
                        const double across = pixelsAcross(middle, way, side);
                        // How far apart two lines are, from how quickly the value changes across them.
                        const auto along = [&](std::size_t c) { return dot(minus(at[c], ends[0]), side); };
                        double gap = 0;
                        for (std::size_t c = 0; c < 3; ++c) {
                            if (std::abs(value(c) - line) > 1e-6) gap = std::max(gap, std::abs(along(c) / (value(c) - line)));
                        }
                        if (gap * across < leastPixel) break; // too small to tell apart
                        thick = lineWidth / across;
                    }
                    inside.add(ends[0], ends[1], side, normal, thick);
                }
            }
        }
        for (std::size_t i = 0; i < face.size(); ++i) {
            const Vec3 &a = mesh.points[face[i]], &b = mesh.points[face[(i + 1) % face.size()]];
            const Vec3 way = unit(minus(b, a)), side = cross(normal, way);
            const double across = pixelsAcross(a, way, side);
            if (across > 0) (use->grid == active ? border : inside).add(a, b, side, normal, std::min(lineWidth * (use->grid == active ? 2 : 1) / across, 0.05));
        }
    }
    inside.drawOn(look, lineColor);
    border.drawOn(look, nameColor);
}

Viewport::Spot Viewport::spotAt(const Hit& hit) const {
    const ModelPart& part = editor_.model().parts.at(hit.part);
    Spot spot{hit.part, !isCuboid(part), areaOf(part, hit.face, detail(part)), {}, hit.face};
    if (!spot.area) spot.onGrid = false;
    else spot.pixel = spot.onGrid ? gridPixelAt(part, hit.face, hit.point) : pixelAt(part, hit.face, hit.point, detail(part));
    return spot;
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
    editor_.select(hit->part);
    said_.clear();
    pointed_ = {hit->part, hit->face};
    if (skinTool == SkinTool::grid) {
        putGrid(*hit, button.shift);
        refresh();
        hover(button.x, button.y);
        tell();
        return true;
    }
    const ModelPart& part = editor_.model().parts.at(hit->part);
    Spot spot = spotAt(*hit);
    const auto* use = gridOn(part, hit->face);
    activeGridPart_ = hit->part;
    activeGrid_ = use ? use->grid : -1;
    if (skinTool == SkinTool::stamp) {
        stampAt(spot);
        return true;
    }
    if (skinTool == SkinTool::fill || skinTool == SkinTool::pick) {
        if (!spot.area) spot.pixel = nearestPixel(part, hit->point, hit->normal);
        if (skinTool == SkinTool::fill) fillAt(spot);
        else pickAt(spot);
        return true;
    }
    if (!canPaint(hit->part)) return true;
    editor_.beginDrag();
    stroking_ = true;
    if (paintShape != PaintShape::free && spot.area) {
        beginShape(spot, false);
        const Ray ray = rayAt(button.x + 0.5, button.y + 0.5);
        if (bothSides) {
            const auto other = hitBy({{-ray.from.x, ray.from.y, ray.from.z}, {-ray.direction.x, ray.direction.y, ray.direction.z}});
            if (const Spot there = other ? spotAt(*other) : Spot{}; there.area) beginShape(there, true);
        }
    }
    lastFlat_.reset();
    lastX_ = button.x;
    lastY_ = button.y;
    strokeTo(button.x, button.y);
    return true;
}

void Viewport::useSkinTool(SkinTool tool, int x, int y, bool everyFace) {
    if (!skinning_ || stroking_ || (tool != SkinTool::fill && tool != SkinTool::pick && tool != SkinTool::grid)) return;
    if (!hitBy(rayAt(x + 0.5, y + 0.5))) return;
    const SkinTool before = std::exchange(skinTool, tool);
    pressSkin({MouseButton::left, true, x, y, everyFace});
    chooseSkinTool(tool == SkinTool::pick ? SkinTool::brush : before); // a picked color is for painting
}

void Viewport::fillAt(const Spot& spot) {
    if (!canPaint(spot.part)) return;
    Model model = editor_.model();
    for (const Spot& each : spotsLike(spot)) {
        ModelPart& part = model.parts.at(each.part);
        const auto picture = paintOf(part, each.onGrid);
        const Image now = picture ? *picture : clearSkin(part, detail(part));
        setPaint(part, each.onGrid, each.area ? filled(now, *each.area, each.pixel, paint, glow, surface, pattern) : filled(part, now, paint, glow, surface, pattern));
    }
    alike_.clear();
    editor_.change(std::move(model));
    refresh();
    tell();
}

void Viewport::stampAt(const Spot& spot) {
    if (stamp.width == 0) {
        sayAboutFace("Choose a stamp first", false);
        return;
    }
    if (!spot.area) {
        sayAboutFace("A stamp needs a face with a grid. Insert grid puts one on it, with the paint that is there", false);
        return;
    }
    if (!canPaint(spot.part)) return;
    Model model = editor_.model();
    for (const Spot& each : spotsLike(spot)) {
        ModelPart& part = model.parts.at(each.part);
        const auto now = paintOf(part, each.onGrid);
        Image picture = now ? *now : clearSkin(part, detail(part));
        stampOn(picture, *each.area, each.pixel, stamp);
        setPaint(part, each.onGrid, std::make_shared<const Image>(std::move(picture)));
    }
    alike_.clear();
    editor_.change(std::move(model));
    refresh();
    tell();
}

void Viewport::pickAt(const Spot& spot) {
    paint = colorAt(editor_.model().parts.at(spot.part), spot.pixel, spot.onGrid);
    glow = glowAt(editor_.model().parts.at(spot.part), spot.pixel, spot.onGrid);
    surface = surfaceAt(editor_.model().parts.at(spot.part), spot.pixel, spot.onGrid);
    skinTool = SkinTool::brush; // to use it right away
    refresh();
    tell();
}

// Paints from where the mouse was to where it is, without gaps.
void Viewport::strokeTo(double x, double y) {
    if (!shapes_.empty()) {
        const Ray ray = rayAt(x + 0.5, y + 0.5);
        for (auto& shape : shapes_) {
            // Outside of its face it stays as it was last.
            const auto hit = hitBy(shape.otherSide ? Ray{{-ray.from.x, ray.from.y, ray.from.z}, {-ray.direction.x, ray.direction.y, ray.direction.z}} : ray);
            if (!hit || hit->part != shape.from.part) continue;
            if (const Spot spot = spotAt(*hit); spot.area && shape.from.area->contains(spot.pixel)) shape.to = spot.pixel;
        }
        drawShapes();
        return;
    }
    const double wayX = x - lastX_, wayY = y - lastY_;
    const int steps = std::clamp(static_cast<int>(std::hypot(wayX, wayY) / 2), 1, 64);
    for (int i = 1; i <= steps; ++i) {
        const Ray ray = rayAt(lastX_ + wayX * i / steps + 0.5, lastY_ + wayY * i / steps + 0.5);
        paintAlong(ray);
        if (bothSides) paintAlong({{-ray.from.x, ray.from.y, ray.from.z}, {-ray.direction.x, ray.direction.y, ray.direction.z}}, true);
    }
    lastX_ = static_cast<int>(x);
    lastY_ = static_cast<int>(y);
    showStrokes();
}

void Viewport::paintAlong(const Ray& ray, bool otherSide) {
    const auto hit = hitBy(ray);
    if (!hit) return;
    const Spot spot = spotAt(*hit);
    strokeOn(spot, [&](Stroke& stroke, const Spot& on) {
        if (otherSide) stroke.glow = mirrored(glow);
        if (on.area) stroke.at(on.pixel, *on.area);
        else stroke.at(hit->point, hit->normal);
    });
}

void Viewport::beginShape(const Spot& spot, bool otherSide) {
    if (shapes_.empty()) beforeShape_ = editor_.model();
    shapes_.push_back({spot, spot.pixel, otherSide});
}

// All of it is drawn again each time, on the paint that was there before.
void Viewport::drawShapes() {
    editor_.drag(beforeShape_);
    strokes_.clear();
    for (const auto& shape : shapes_) {
        const auto pixels = pixelsOf(paintShape, shape.from.pixel, shape.to);
        strokeOn(shape.from, [&](Stroke& stroke, const Spot& on) {
            if (shape.otherSide) stroke.glow = mirrored(glow);
            for (const Pixel& pixel : pixels) stroke.at({on.area->x - shape.from.area->x + pixel.x, on.area->y - shape.from.area->y + pixel.y}, *on.area);
        });
    }
    showStrokes();
}

void Viewport::strokeOn(const Spot& spot, const std::function<void(Stroke&, const Spot&)>& paintOn) {
    for (const Spot& each : spotsLike(spot)) {
        const std::pair key{each.part, each.onGrid};
        auto found = strokes_.find(key);
        if (found == strokes_.end()) {
            ModelPart part = editor_.model().parts.at(each.part);
            const PaintLayer layer = layerOf(part, layerIn(part));
            part.skin = layer.skin;
            part.gridSkin = layer.gridSkin;
            found = strokes_.emplace(key, Stroke(part, brush, paint, skinTool == SkinTool::erase, detail(part), each.onGrid)).first;
        }
        found->second.glow = glow;
        found->second.surface = surface;
        found->second.pattern = pattern;
        paintOn(found->second, each);
    }
}

// ---- Faces that match, and copying from face to face ----

const std::vector<SharpFace>& Viewport::likeFace(std::size_t part, FaceId face) {
    auto found = alike_.find({part, face});
    if (found == alike_.end()) found = alike_.emplace(std::pair{part, face}, facesLike(editor_.model(), part, face, together, tiles)).first;
    return found->second;
}

// The same pixel on every face that is painted together with this one.
std::vector<Viewport::Spot> Viewport::spotsLike(const Spot& spot) {
    if (!spot.area || together == Together::no) return {spot};
    std::vector<Spot> result;
    for (const auto& each : likeFace(spot.part, spot.face)) {
        result.push_back({each.part, each.onGrid, each.area, {each.area.x + spot.pixel.x - spot.area->x, each.area.y + spot.pixel.y - spot.area->y}, static_cast<FaceId>(each.face)});
    }
    return result;
}

void Viewport::pointAt(int x, int y) {
    if (const auto hit = hitBy(rayAt(x + 0.5, y + 0.5))) pointed_ = {hit->part, hit->face};
}

void Viewport::pointAtFlat(Pixel pixel) {
    const ModelPart* part = editor_.selectedPart();
    if (!skinning_ || !part) return;
    const auto before = pointed_;
    if (const auto grid = activeGrid()) {
        for (FaceId f = 0; f < part->grids->faces.size(); ++f) {
            if (part->grids->faces[f].grid == *grid) pointed_ = {*editor_.selected(), f};
        }
    } else if (isCuboid(*part)) {
        for (FaceId f = 0; f < 6; ++f) {
            if (areaOf(*part, f, detail(*part))->contains(pixel)) pointed_ = {*editor_.selected(), f};
        }
    }
    if (pointed_ == before || said_.empty()) return;
    said_.clear();
    tell();
}

std::string Viewport::nameOfFace(std::size_t part, FaceId face) const {
    const ModelPart& on = editor_.model().parts.at(part);
    if (isCuboid(on)) return on.name + " " + sideName(sideOfFace(face));
    const auto* use = gridOn(on, face);
    return on.name + (use ? " grid " + std::to_string(use->grid + 1) : "");
}

bool Viewport::sayAboutFace(std::string words, bool done) {
    said_ = std::move(words);
    alike_.clear();
    refresh();
    tell();
    return done;
}

void Viewport::putPaint(Model& model, const std::vector<SharpFace>& faces, const Image& paintOver) const {
    std::map<std::pair<std::size_t, bool>, Image> pictures; // one for each part, however many of its faces change
    for (const auto& each : faces) {
        const ModelPart& part = model.parts.at(each.part);
        const auto now = paintOf(part, each.onGrid);
        const auto found = pictures.try_emplace({each.part, each.onGrid}, now ? *now : clearSkin(part, detail(part))).first;
        putOver(found->second, each.area, paintOver);
    }
    for (auto& [key, picture] : pictures) {
        ModelPart& part = model.parts.at(key.first);
        setPaint(part, key.second, std::make_shared<const Image>(std::move(picture)));
    }
}

// The face that was pointed at may be gone by now, after Undo for example.
static bool stillThere(const std::optional<std::pair<std::size_t, FaceId>>& face, const Model& model) {
    return face && face->first < model.parts.size() && face->second < meshOf(model.parts[face->first]).faces.size();
}

bool Viewport::copyFace() {
    if (stroking_) return false;
    if (!stillThere(pointed_, editor_.model())) return sayAboutFace("Point at a painted face first, then press Ctrl+C", false);
    const auto [index, face] = *pointed_;
    const ModelPart& part = editor_.model().parts[index];
    const auto area = areaOf(part, face, detail(part));
    if (!area) return sayAboutFace("Only a face with a grid can be copied. Insert grid puts one on it, with the paint that is there", false);
    const auto picture = paintOf(part, !isCuboid(part));
    copiedPaint_ = cutOut(picture ? *picture : clearSkin(part, detail(part)), *area);
    return sayAboutFace("Copied " + nameOfFace(index, face) + ", " + std::to_string(area->width) + " x " + std::to_string(area->height) + ". Point at another face and press Ctrl+V", true);
}

bool Viewport::pasteFace() {
    if (stroking_) return false;
    if (!canPaste()) return sayAboutFace("Nothing is copied yet. Point at a painted face and press Ctrl+C", false);
    if (!stillThere(pointed_, editor_.model())) return sayAboutFace("Point at a face first, then press Ctrl+V", false);
    const auto [index, face] = *pointed_;
    Model model = editor_.model();
    ModelPart& part = model.parts[index];
    if (!areaOf(part, face, detail(part))) part = withGrids(part, {face}, {copiedPaint_.width, copiedPaint_.height});
    const auto faces = facesLike(model, index, face, together, tiles);
    if (faces.empty()) return sayAboutFace("This face cannot have a grid", false);
    putPaint(model, faces, copiedPaint_);
    editor_.change(std::move(model));
    editor_.select(index);
    const auto* use = gridOn(editor_.model().parts[index], face);
    activeGridPart_ = index;
    activeGrid_ = use ? use->grid : -1;
    std::string words = "Pasted on " + nameOfFace(index, face);
    if (faces.size() > 1) words += " and " + std::to_string(faces.size() - 1) + " more that match";
    const PixelArea& area = faces.front().area;
    if (area.width != copiedPaint_.width || area.height != copiedPaint_.height) {
        words += ". It was fitted from " + std::to_string(copiedPaint_.width) + " x " + std::to_string(copiedPaint_.height) + " to " + std::to_string(area.width) + " x " + std::to_string(area.height) + " pixels";
    }
    return sayAboutFace(words, true);
}

bool Viewport::changeFace(const std::function<Image(const Image&)>& change, const std::string& word) {
    if (stroking_) return false;
    if (!stillThere(pointed_, editor_.model())) return sayAboutFace("Point at a painted face first", false);
    const auto [index, face] = *pointed_;
    Model model = editor_.model();
    const ModelPart& part = model.parts[index];
    const auto faces = facesLike(model, index, face, together, tiles);
    if (faces.empty()) return sayAboutFace("This face has no grid yet. Insert grid puts one on it", false);
    const auto picture = paintOf(part, !isCuboid(part));
    if (!picture) return sayAboutFace("There is no paint on this face yet", false);
    putPaint(model, faces, change(cutOut(*picture, faces.front().area)));
    editor_.change(std::move(model));
    return sayAboutFace(word + " " + nameOfFace(index, face) + (faces.size() > 1 ? " and " + std::to_string(faces.size() - 1) + " more that match" : ""), true);
}

bool Viewport::turnFace() {
    return changeFace([](const Image& paintOver) { return paintOver.width == paintOver.height ? quarterTurned(paintOver) : quarterTurned(quarterTurned(paintOver)); }, "Turned the paint of");
}

bool Viewport::flipFace(bool upsideDown) {
    return changeFace([&](const Image& paintOver) { return flipped(paintOver, upsideDown); }, "Flipped the paint of");
}

bool Viewport::copyFaceToMatching() {
    if (stroking_) return false;
    if (!stillThere(pointed_, editor_.model())) return sayAboutFace("Point at a painted face first", false);
    const auto [index, face] = *pointed_;
    Model model = editor_.model();
    const ModelPart& part = model.parts[index];
    const auto faces = facesLike(model, index, face, together == Together::model ? Together::model : Together::part, tiles);
    if (faces.empty()) return sayAboutFace("This face has no grid yet. Insert grid puts one on it", false);
    if (faces.size() == 1) return sayAboutFace("No other face has the same size and pixels as " + nameOfFace(index, face), false);
    const auto picture = paintOf(part, !isCuboid(part));
    const Image paintOver = cutOut(picture ? *picture : clearSkin(part, detail(part)), faces.front().area);
    putPaint(model, faces, paintOver);
    editor_.change(std::move(model));
    return sayAboutFace("Put the paint of " + nameOfFace(index, face) + " on " + std::to_string(faces.size() - 1) + (faces.size() == 2 ? " other face" : " other faces"), true);
}

void Viewport::showStrokes() {
    Model model = editor_.model();
    for (const auto& [key, stroke] : strokes_) {
        ModelPart& part = model.parts.at(key.first);
        setPaint(part, key.second, stroke.skin());
    }
    editor_.drag(std::move(model));
    refresh();
    tell();
}

void Viewport::endStroke() {
    if (!stroking_) return;
    stroking_ = false;
    lastFlat_.reset();
    strokes_.clear();
    shapes_.clear();
    beforeShape_ = {};
    alike_.clear();
    editor_.endDrag();
    refresh();
    tell();
}

void Viewport::paintFlat(Pixel pixel) {
    const auto selected = editor_.selected();
    if (!skinning_ || !selected || skinTool == SkinTool::grid) return;
    if (!shapes_.empty()) {
        const PixelArea& area = *shapes_.front().from.area;
        shapes_.front().to = {std::clamp(pixel.x, area.x, area.x + area.width - 1), std::clamp(pixel.y, area.y, area.y + area.height - 1)};
        drawShapes();
        return;
    }
    const ModelPart& part = *editor_.selectedPart();
    Spot spot{*selected, !isCuboid(part), {}, pixel};
    if (spot.onGrid) {
        const auto grid = activeGrid();
        if (!grid) return;
        spot.area = part.grids->grids.at(static_cast<std::size_t>(*grid));
    } else {
        const int wide = detail(part);
        spot.area = PixelArea{pixel.x / wide * wide, pixel.y / wide * wide, wide, wide};
    }
    if (!spot.area->contains(pixel)) return;
    pointAtFlat(pixel);
    if (pointed_) spot.face = pointed_->second;
    if (!stroking_) {
        if (skinTool == SkinTool::fill) return fillAt(spot);
        if (skinTool == SkinTool::pick) return pickAt(spot);
        if (skinTool == SkinTool::stamp) return stampAt(spot);
        if (!canPaint(spot.part)) return;
        editor_.beginDrag();
        stroking_ = true;
        lastFlat_ = pixel;
        if (paintShape != PaintShape::free) {
            beginShape(spot, false);
            drawShapes();
            return;
        }
    }
    strokeOn(spot, [&](Stroke& stroke, const Spot& on) {
        // Joined to the last pixel, unless that was on another side.
        const Pixel from = lastFlat_ && spot.area->contains(*lastFlat_) ? *lastFlat_ : pixel;
        for (const Pixel& each : pixelsOf(PaintShape::free, from, pixel)) stroke.at({on.area->x - spot.area->x + each.x, on.area->y - spot.area->y + each.y}, *on.area);
    });
    lastFlat_ = pixel;
    showStrokes();
}

// Tells which side and pixel is under the mouse.
void Viewport::hover(int x, int y) {
    std::string words;
    std::optional<std::pair<std::size_t, FaceId>> face;
    if (const auto hit = hitBy(rayAt(x + 0.5, y + 0.5))) {
        const ModelPart& part = editor_.model().parts.at(hit->part);
        words = part.name;
        const Spot spot = spotAt(*hit);
        if (const std::pair here{hit->part, hit->face}; here != pointed_) {
            pointed_ = here;
            if (!std::exchange(said_, {}).empty()) hover_.clear(); // tell again what is here
        }
        const std::string size = std::to_string(gridSize().width) + " x " + std::to_string(gridSize().height);
        if (skinTool == SkinTool::grid) {
            const auto* use = gridOn(part, hit->face);
            words += isCuboid(part) ? "  Every side of a box already has a grid. Width and Height change its pixels"
                     : use          ? "  This face has a grid. Width and Height change its pixels, and Remove takes it off"
                                    : "  Click to put a grid of " + size + " on this face. Shift and click does every face";
            if (!isCuboid(part)) face = {hit->part, hit->face};
        } else if (spot.area) {
            words += spot.onGrid ? "  grid " + std::to_string(gridOn(part, hit->face)->grid + 1) : std::string("  ") + sideName(sideOfFace(hit->face));
            words += "  pixel " + std::to_string(spot.pixel.x - spot.area->x + 1) + ", " + std::to_string(spot.pixel.y - spot.area->y + 1) + " of " +
                     std::to_string(spot.area->width) + " x " + std::to_string(spot.area->height);
            if (together != Together::no && !stroking_) {
                const std::size_t others = facesLike(editor_.model(), hit->part, hit->face, together, tiles).size() - 1;
                words += others == 0 ? "  No other face matches" : "  Paints " + std::to_string(others) + (others == 1 ? " other face too" : " other faces too");
            }
        } else {
            words += "  painted shape, " + std::to_string(detail(part)) + " x " + std::to_string(detail(part)) + ". Insert grid puts pixels on a face";
        }
    }
    if (const auto hit = skinTool == SkinTool::grid ? std::nullopt : hitBy(rayAt(x + 0.5, y + 0.5))) {
        const ModelPart& part = editor_.model().parts.at(hit->part);
        const Spot spot = spotAt(*hit);
        if (spot.area) {
            const Glow here = glowAt(part, spot.pixel, spot.onGrid);
            if (here != Glow::none) words += std::string("  ") + glowName(here);
        }
    }
    if (words == hover_ && face == hoverFace_) return;
    const bool redraw = hover_.empty() != words.empty() || face != hoverFace_;
    hover_ = words;
    hoverFace_ = face;
    if (redraw) drawMarks();
    tell();
}

} // namespace accursed