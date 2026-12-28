// Made by AI
#include "accursed/editor/skin_tools.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

#include "accursed/editor/mesh_tools.hpp"
#include "accursed/world/geometry.hpp"

namespace accursed {

using namespace geometry;

namespace {

constexpr double brushUnit = 1.0 / 32; // meters, for a brush of size 1 on a shape
constexpr int areaSize = 16;           // pixels
constexpr double alikeSize = 0.05;     // how different the sizes of faces that are painted together can be

std::size_t indexOf(const Image& image, Pixel pixel) {
    return static_cast<std::size_t>(pixel.y) * static_cast<std::size_t>(image.width) + static_cast<std::size_t>(pixel.x);
}

std::array<std::uint8_t, 4> bytes(const Color& color) {
    const auto part = [](float value) { return static_cast<std::uint8_t>(std::lround(std::clamp(value, 0.0f, 1.0f) * 255)); };
    return {part(color.red), part(color.green), part(color.blue), 255};
}

// Finds the place in a skin that is nearest to a point of the model.
class Finder {
public:
    explicit Finder(const ModelPart& part) {
        const Mesh placed = meshOf(part);
        const auto skinned = skinMesh(part.mesh);
        for (std::size_t f = 0; f < placed.faces.size(); ++f) {
            const auto& face = placed.faces[f];
            const auto& at = skinned->facePicture[f];
            const Vec3 normal = faceNormal(placed, face);
            for (std::size_t i = 2; i < face.size(); ++i) {
                triangles_.push_back({placed.points[face[0]], placed.points[face[i - 1]], placed.points[face[i]], normal, at[0], at[i - 1], at[i]});
            }
        }
    }
    [[nodiscard]] Pixel find(const Vec3& point, const Vec3& normal, int width, int height) const {
        double best = std::numeric_limits<double>::max();
        Pixel result;
        for (const auto& t : triangles_) {
            const auto [one, two] = nearestOnTriangle(point, t.a, t.b, t.c);
            const Vec3 away = minus(point, plus(t.a, plus(times(minus(t.b, t.a), one), times(minus(t.c, t.a), two))));
            // At an edge, the face that looks the same way wins.
            const double cost = dot(away, away) + 1e-7 * (1 - dot(normal, t.normal));
            if (cost >= best) continue;
            best = cost;
            const double x = t.pa.x + (t.pb.x - t.pa.x) * one + (t.pc.x - t.pa.x) * two, y = t.pa.y + (t.pb.y - t.pa.y) * one + (t.pc.y - t.pa.y) * two;
            result = {std::clamp(static_cast<int>(x * width), 0, width - 1), std::clamp(static_cast<int>(y * height), 0, height - 1)};
        }
        return result;
    }

private:
    struct Triangle {
        Vec3 a, b, c, normal;
        PicturePoint pa, pb, pc;
    };
    std::vector<Triangle> triangles_;
};

// How wide and high the picture on a face is, in meters.
std::pair<double, double> sizeOnFace(const Mesh& mesh, const Mesh::Face& face, const std::vector<PicturePoint>& corners) {
    for (std::size_t i = 2; i < face.size(); ++i) {
        const Vec3 one = minus(mesh.points[face[i - 1]], mesh.points[face[0]]), two = minus(mesh.points[face[i]], mesh.points[face[0]]);
        const double ax = corners[i - 1].x - corners[0].x, ay = corners[i - 1].y - corners[0].y, bx = corners[i].x - corners[0].x, by = corners[i].y - corners[0].y;
        const double area = ax * by - ay * bx;
        if (std::abs(area) < 1e-9) continue;
        const Vec3 across = times(minus(times(one, by), times(two, ay)), 1 / area), down = times(minus(times(two, ax), times(one, bx)), 1 / area);
        return {std::sqrt(dot(across, across)), std::sqrt(dot(down, down))};
    }
    return {0, 0};
}

std::vector<SharpFace> sharpFaces(const ModelPart& part, std::size_t index, bool tiles) {
    std::vector<SharpFace> result;
    if (isCuboid(part)) {
        const int detail = detailOf(part, tiles);
        for (std::size_t f = 0; f < 6; ++f) {
            const Side side = sideOfFace(f);
            const auto length = [&](const Vec3& to) {
                const Vec3 way = minus(to, onSide(side, 0, 0));
                return std::abs(way.x) * part.size.x + std::abs(way.y) * part.size.y + std::abs(way.z) * part.size.z;
            };
            result.push_back({index, f, false, *areaOf(part, f, detail), length(onSide(side, 1, 0)), length(onSide(side, 0, 1))});
        }
    } else if (part.grids) {
        const Mesh mesh = meshOf(part);
        std::vector<bool> found(part.grids->grids.size());
        for (std::size_t f = 0; f < mesh.faces.size(); ++f) {
            const auto* use = gridOn(part, f);
            if (!use || found[static_cast<std::size_t>(use->grid)]) continue;
            const auto [width, height] = sizeOnFace(mesh, mesh.faces[f], use->corners);
            if (width <= 0) continue;
            found[static_cast<std::size_t>(use->grid)] = true;
            result.push_back({index, f, true, part.grids->grids[static_cast<std::size_t>(use->grid)], width, height});
        }
    }
    return result;
}

} // namespace

std::vector<SharpFace> facesLike(const Model& model, std::size_t part, std::size_t face, Together together, bool tiles) {
    const ModelPart& own = model.parts.at(part);
    const auto area = areaOf(own, face, detailOf(own, tiles));
    if (!area) return {};
    const auto same = [&](const SharpFace& other) { return other.part == part && other.area.x == area->x && other.area.y == area->y; };
    std::vector<SharpFace> result;
    for (const auto& each : sharpFaces(own, part, tiles)) {
        if (same(each)) result.push_back(each);
    }
    if (result.empty()) return {{part, face, !isCuboid(own), *area, 0, 0}}; // too thin to measure
    if (together == Together::no) return result;
    const SharpFace first = result.front();
    const auto alike = [](double a, double b) { return std::abs(a - b) <= std::max(a, b) * alikeSize; };
    for (std::size_t p = 0; p < model.parts.size(); ++p) {
        if (together == Together::part && p != part) continue;
        for (const auto& each : sharpFaces(model.parts[p], p, tiles)) {
            if (!same(each) && each.area.width == area->width && each.area.height == area->height && alike(each.width, first.width) && alike(each.height, first.height)) result.push_back(each);
        }
    }
    return result;
}

Image cutOut(const Image& picture, const PixelArea& area) {
    Image result{.width = area.width, .height = area.height};
    result.pixels.resize(static_cast<std::size_t>(area.width) * static_cast<std::size_t>(area.height) * 4);
    for (int y = 0; y < area.height; ++y) {
        for (int x = 0; x < area.width; ++x) result.take(indexOf(result, {x, y}), picture, indexOf(picture, {area.x + x, area.y + y}));
    }
    return result;
}

void putOver(Image& picture, const PixelArea& area, const Image& paint) {
    for (int y = 0; y < area.height; ++y) {
        for (int x = 0; x < area.width; ++x) {
            // The middle of each pixel, so the same number of pixels is an exact copy.
            const Pixel from{(2 * x + 1) * paint.width / (2 * area.width), (2 * y + 1) * paint.height / (2 * area.height)};
            picture.take(indexOf(picture, {area.x + x, area.y + y}), paint, indexOf(paint, from));
        }
    }
}

Image quarterTurned(const Image& picture) {
    Image result{.width = picture.height, .height = picture.width};
    result.pixels.resize(picture.pixels.size());
    for (int y = 0; y < result.height; ++y) {
        for (int x = 0; x < result.width; ++x) result.take(indexOf(result, {x, y}), picture, indexOf(picture, {y, picture.height - 1 - x}));
    }
    return result;
}

Image flipped(const Image& picture, bool upsideDown) {
    Image result{.width = picture.width, .height = picture.height};
    result.pixels.resize(picture.pixels.size());
    for (int y = 0; y < result.height; ++y) {
        for (int x = 0; x < result.width; ++x) result.take(indexOf(result, {x, y}), picture, indexOf(picture, upsideDown ? Pixel{x, picture.height - 1 - y} : Pixel{picture.width - 1 - x, y}));
    }
    return result;
}

std::vector<Pixel> pixelsOf(PaintShape shape, Pixel from, Pixel to) {
    std::vector<Pixel> result;
    if (shape == PaintShape::free || shape == PaintShape::line) {
        const int steps = std::max(std::abs(to.x - from.x), std::abs(to.y - from.y));
        for (int i = 0; i <= steps; ++i) {
            const double part = steps == 0 ? 0 : static_cast<double>(i) / steps;
            result.push_back({from.x + static_cast<int>(std::lround((to.x - from.x) * part)), from.y + static_cast<int>(std::lround((to.y - from.y) * part))});
        }
        return result;
    }
    const auto [left, right] = std::minmax({from.x, to.x});
    const auto [top, bottom] = std::minmax({from.y, to.y});
    for (int y = top; y <= bottom; ++y) {
        for (int x = left; x <= right; ++x) {
            if (shape == PaintShape::filledBox || x == left || x == right || y == top || y == bottom) result.push_back({x, y});
        }
    }
    return result;
}

const char* glowName(Glow glow) {
    constexpr std::array<const char*, 9> names{"No glow", "Glowing light", "Directional light, straight out", "Directional light, up", "Directional light, down",
                                               "Directional light, left", "Directional light, right", "Directional light, front", "Directional light, back"};
    return names.at(static_cast<std::size_t>(glow));
}

Stroke::Stroke(const ModelPart& part, const Brush& brush, const Color& color, bool erase, int detail, bool onGrids)
    : brush_(brush), color_(color), erase_(erase),
      before_(onGrids ? *part.gridSkin : part.skin ? *part.skin : clearSkin(part, detail)), now_(before_), covered_(before_.pixels.size() / 4) {
    if (onGrids || isCuboid(part)) return;
    spots_ = spotsOf(part, detail);
    for (auto& spot : spots_) {
        if (spot.used && gridOn(part, static_cast<std::size_t>(spot.face))) spot.used = false; // hidden by its grid
    }
    for (int top = 0; top < now_.height; top += areaSize) {
        for (int left = 0; left < now_.width; left += areaSize) {
            Area area{left, top, {1e9, 1e9, 1e9}, {-1e9, -1e9, -1e9}};
            for (int y = top; y < std::min(top + areaSize, now_.height); ++y) {
                for (int x = left; x < std::min(left + areaSize, now_.width); ++x) {
                    const PixelSpot& spot = spots_[indexOf(now_, {x, y})];
                    if (!spot.used) continue;
                    area.low = {std::min(area.low.x, spot.point.x), std::min(area.low.y, spot.point.y), std::min(area.low.z, spot.point.z)};
                    area.high = {std::max(area.high.x, spot.point.x), std::max(area.high.y, spot.point.y), std::max(area.high.z, spot.point.z)};
                }
            }
            if (area.low.x <= area.high.x) areas_.push_back(area);
        }
    }
}

void Stroke::cover(std::size_t pixel, double amount) {
    if (amount <= covered_[pixel]) return;
    covered_[pixel] = static_cast<float>(amount);
    const double share = amount * brush_.strength;
    const auto* from = &before_.pixels[pixel * 4];
    auto* to = &now_.pixels[pixel * 4];
    const double alpha = from[3] / 255.0, left = alpha * (1 - share), after = erase_ ? left : share + left;
    if (!erase_ && after > 0) {
        const std::array<float, 3> color{color_.red, color_.green, color_.blue};
        for (std::size_t d = 0; d < 3; ++d) {
            to[d] = static_cast<std::uint8_t>(std::lround(std::clamp((color[d] * 255 * share + from[d] * left) / after, 0.0, 255.0)));
        }
    }
    to[3] = static_cast<std::uint8_t>(std::lround(after * 255));
    if (to[3] == 0) to[0] = to[1] = to[2] = 0;
    // A pixel glows or it does not, so the faint edge of a soft brush leaves that alone.
    if (amount >= 0.5) now_.setGlow(pixel, erase_ ? (to[3] == 0 ? Glow::none : before_.glowAt(pixel)) : glow);
}

void Stroke::at(Pixel pixel, const PixelArea& within) {
    // A square brush.
    const int wide = std::max(static_cast<int>(std::lround(brush_.size)), 1), before = (wide - 1) / 2;
    for (int y = std::max(pixel.y - before, within.y); y < std::min(pixel.y - before + wide, within.y + within.height); ++y) {
        for (int x = std::max(pixel.x - before, within.x); x < std::min(pixel.x - before + wide, within.x + within.width); ++x) cover(indexOf(now_, {x, y}), 1);
    }
}

void Stroke::at(const Vec3& point, const Vec3& normal) {
    const double reach = std::max(brush_.size, 0.1) * brushUnit / 2, reach2 = reach * reach;
    const auto touch = [&](std::size_t i) {
        const PixelSpot& spot = spots_[i];
        if (!spot.used) return;
        const Vec3 away = minus(spot.point, point);
        const double distance2 = dot(away, away);
        // Not through to the other side of something thin.
        if (distance2 >= reach2 || dot(spot.normal, normal) < -0.2) return;
        const double far_ = std::sqrt(distance2) / reach;
        if (brush_.soft) cover(i, (1 - far_) * (1 - far_) * (1 + 2 * far_));
        else cover(i, std::min((1 - far_) * 8, 1.0)); // only the very edge is blended
    };
    for (const Area& area : areas_) {
        if (point.x + reach < area.low.x || point.y + reach < area.low.y || point.z + reach < area.low.z) continue;
        if (point.x - reach > area.high.x || point.y - reach > area.high.y || point.z - reach > area.high.z) continue;
        for (int y = area.y; y < std::min(area.y + areaSize, now_.height); ++y) {
            for (int x = area.x; x < std::min(area.x + areaSize, now_.width); ++x) touch(indexOf(now_, {x, y}));
        }
    }
}

std::shared_ptr<const Image> filled(Image image, const Color& color, Glow glow) {
    const auto wanted = bytes(color);
    image.glow.assign(glow == Glow::none ? 0 : image.pixels.size() / 4, glow);
    for (std::size_t i = 0; i < image.pixels.size(); i += 4) std::copy(wanted.begin(), wanted.end(), &image.pixels[i]);
    return std::make_shared<const Image>(std::move(image));
}

std::shared_ptr<const Image> filled(Image image, const PixelArea& within, Pixel pixel, const Color& color, Glow glow) {
    const std::pair wanted{bytes(color), glow};
    const auto at = [&](Pixel p) {
        const auto* from = &image.pixels[indexOf(image, p) * 4];
        return std::pair{std::array<std::uint8_t, 4>{from[0], from[1], from[2], from[3]}, image.glowAt(indexOf(image, p))};
    };
    const auto old = at(pixel);
    std::vector<Pixel> waiting;
    if (old != wanted) waiting.push_back(pixel);
    while (!waiting.empty()) {
        const Pixel p = waiting.back();
        waiting.pop_back();
        if (!within.contains(p) || at(p) != old) continue;
        std::copy(wanted.first.begin(), wanted.first.end(), &image.pixels[indexOf(image, p) * 4]);
        image.setGlow(indexOf(image, p), glow);
        for (const Pixel next : {Pixel{p.x - 1, p.y}, {p.x + 1, p.y}, {p.x, p.y - 1}, {p.x, p.y + 1}}) waiting.push_back(next);
    }
    return std::make_shared<const Image>(std::move(image));
}

Color colorAt(const ModelPart& part, Pixel pixel, bool onGrids) {
    const auto& picture = onGrids ? part.gridSkin : part.skin;
    if (!picture) return part.color;
    const auto* painted = &picture->pixels[indexOf(*picture, pixel) * 4];
    const float share = painted[3] / 255.0f;
    const auto mix = [&](float under, std::uint8_t over) { return under + (over / 255.0f - under) * share; };
    return {mix(part.color.red, painted[0]), mix(part.color.green, painted[1]), mix(part.color.blue, painted[2])};
}

Glow glowAt(const ModelPart& part, Pixel pixel, bool onGrids) {
    const auto& picture = onGrids ? part.gridSkin : part.skin;
    return picture ? picture->glowAt(indexOf(*picture, pixel)) : Glow::none;
}

Pixel nearestPixel(const ModelPart& part, const Vec3& point, const Vec3& normal) {
    if (!part.skin) return {};
    return Finder(part).find(point, normal, part.skin->width, part.skin->height);
}

std::shared_ptr<const Image> carriedOver(const ModelPart& from, const ModelPart& to, bool mirror) {
    if (!from.skin) return nullptr;
    ModelPart plain = to;
    plain.skin.reset();
    const int detail = isCuboid(to) && isCuboid(from) ? detailOf(from) : isCuboid(from) ? std::max(detailOf(plain), detailOf(from) * 4)
                       : isCuboid(to) ? detailOf(plain) : std::max(detailOf(plain), detailOf(from));
    Image result = clearSkin(to, detail);
    const Finder finder(from);
    auto spots = spotsOf(to, detail);
    for (std::size_t i = 0; i < spots.size(); ++i) {
        if (!spots[i].used) continue;
        if (mirror) {
            spots[i].point.x = -spots[i].point.x;
            spots[i].normal.x = -spots[i].normal.x;
        }
        const Pixel pixel = finder.find(spots[i].point, spots[i].normal, from.skin->width, from.skin->height);
        result.take(i, *from.skin, indexOf(*from.skin, pixel));
        if (mirror) result.setGlow(i, mirrored(result.glowAt(i)));
    }
    return std::make_shared<const Image>(std::move(result));
}

} // namespace accursed
