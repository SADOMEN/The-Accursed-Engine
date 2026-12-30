// Made by AI
#include "accursed/project/face_grids.hpp"

#include "accursed/project/smooth.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <map>
#include <numeric>
#include <stdexcept>

#include "accursed/world/geometry.hpp"

namespace accursed {

using namespace geometry;

namespace {

constexpr int sheetWidth = 512;            // pixels, for all grids of a part together
constexpr int tallestSheet = 8192;
constexpr int leastCell = 8;
constexpr float edgeMargin = 1.0f / 1024;  // so an edge never shows pixels of the next grid

// Each grid has a square of its own in the picture, as wide as a power of two.
int cellOf(int width, int height) { return static_cast<int>(std::bit_ceil(static_cast<unsigned>(std::max({width, height, leastCell})))); }

void copyPixels(const Image& from, int fromX, int fromY, Image& to, int toX, int toY, int width, int height) {
    for (int y = 0; y < height; ++y) {
        const auto at = [&](const Image& image, int left, int top) {
            return static_cast<std::size_t>(top + y) * static_cast<std::size_t>(image.width) + static_cast<std::size_t>(left);
        };
        for (int x = 0; x < width; ++x) to.take(at(to, toX + x, toY), from, at(from, fromX + x, fromY));
    }
}

Image emptyImage(int width, int height, int square) {
    return {width, height, std::vector<std::uint8_t>(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4), square, false};
}

} // namespace

const FaceGrids::Use* gridOn(const ModelPart& part, std::size_t face) {
    if (!part.mesh || !part.grids || face >= part.grids->faces.size()) return nullptr;
    const auto& use = part.grids->faces[face];
    return use.grid >= 0 ? &use : nullptr;
}

std::optional<PixelArea> areaOf(const ModelPart& part, std::size_t face, int detail) {
    if (isCuboid(part)) {
        const int side = static_cast<int>(sideOfFace(face));
        return PixelArea{side % 3 * detail, side / 3 * detail, detail, detail};
    }
    const auto* use = gridOn(part, face);
    return use ? std::optional(part.grids->grids.at(static_cast<std::size_t>(use->grid))) : std::nullopt;
}

Pixel gridPixelAt(const ModelPart& part, std::size_t face, const Vec3& point) {
    const auto* use = gridOn(part, face);
    if (!use) return {};
    // Only this face, where it is in the model.
    const Rotation turned = rotation(part.turn);
    Mesh one;
    Mesh::Face corners;
    for (const auto id : part.mesh->faces.at(face)) {
        const Vec3& p = part.mesh->points.at(id);
        corners.push_back(static_cast<std::uint32_t>(one.points.size()));
        one.points.push_back(plus(part.position, apply(turned, {p.x * part.size.x, p.y * part.size.y, p.z * part.size.z})));
    }
    const PicturePoint place = nearestOnFace(one, corners, use->corners, point).place;
    const PixelArea& area = part.grids->grids.at(static_cast<std::size_t>(use->grid));
    const auto pixel = [](float value, int count) { return std::clamp(static_cast<int>(std::floor(value * static_cast<float>(count) + 1e-4f)), 0, count - 1); };
    return {area.x + pixel(place.x, area.width), area.y + pixel(place.y, area.height)};
}

LooseGrids looseGrids(const ModelPart& part) {
    LooseGrids loose;
    const auto take = [&](const Image& from, const PixelArea& area) {
        Image picture = emptyImage(area.width, area.height, 1);
        copyPixels(from, area.x, area.y, picture, 0, 0, area.width, area.height);
        loose.pictures.push_back(std::move(picture));
    };
    if (isCuboid(part)) {
        loose.faces.resize(boxMesh().faces.size());
        if (!part.skin) return loose;
        const int detail = detailOf(part);
        const Mesh& box = *skinMesh(nullptr);
        for (std::size_t f = 0; f < box.faces.size(); ++f) {
            take(*part.skin, *areaOf(part, f, detail));
            const int side = static_cast<int>(sideOfFace(f));
            loose.faces[f].grid = static_cast<int>(f);
            // Every corner of a side is a corner of its grid.
            for (const auto& at : box.facePicture[f]) {
                loose.faces[f].corners.push_back({std::round(at.x * 3 - static_cast<float>(side % 3)), std::round(at.y * 2 - static_cast<float>(side / 3))});
            }
        }
        return loose;
    }
    loose.faces.resize(part.mesh->faces.size());
    if (!part.grids || !part.gridSkin) return loose;
    for (const auto& area : part.grids->grids) take(*part.gridSkin, area);
    for (std::size_t f = 0; f < loose.faces.size() && f < part.grids->faces.size(); ++f) loose.faces[f] = part.grids->faces[f];
    return loose;
}

void setGrids(ModelPart& part, LooseGrids loose) {
    std::vector<char> used(loose.pictures.size());
    for (const auto& use : loose.faces) {
        if (use.grid >= 0) used.at(static_cast<std::size_t>(use.grid)) = 1;
    }
    std::vector<int> renamed(loose.pictures.size(), -1);
    std::vector<const Image*> kept;
    for (std::size_t i = 0; i < loose.pictures.size(); ++i) {
        if (!used[i]) continue;
        renamed[i] = static_cast<int>(kept.size());
        kept.push_back(&loose.pictures[i]);
    }
    part.grids.reset();
    part.gridSkin.reset();
    if (kept.empty() || !part.mesh) return;

    // Rows of square cells, the largest first, so each starts at a multiple of its own size.
    std::vector<std::size_t> order(kept.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    const auto cell = [&](std::size_t i) { return cellOf(kept[i]->width, kept[i]->height); };
    std::stable_sort(order.begin(), order.end(), [&](auto a, auto b) { return cell(a) > cell(b); });
    FaceGrids result;
    result.grids.resize(kept.size());
    int x = 0, y = 0, tall = 0, width = 0;
    for (const auto i : order) {
        const int size = cell(i);
        if (x > 0 && x + size > sheetWidth) {
            x = 0;
            y += tall;
            tall = 0;
        }
        result.grids[i] = {x, y, kept[i]->width, kept[i]->height};
        x += size;
        tall = std::max(tall, size);
        width = std::max(width, x);
    }
    if (y + tall > tallestSheet) throw std::runtime_error("Those grids have too many pixels together. Choose fewer pixels, or fewer faces");
    Image sheet = emptyImage(width, y + tall, cell(order.back()));
    for (std::size_t i = 0; i < kept.size(); ++i) copyPixels(*kept[i], 0, 0, sheet, result.grids[i].x, result.grids[i].y, kept[i]->width, kept[i]->height);
    result.faces = std::move(loose.faces);
    for (auto& use : result.faces) {
        if (use.grid >= 0) use.grid = renamed.at(static_cast<std::size_t>(use.grid));
        else use.corners.clear();
    }
    part.grids = std::make_shared<const FaceGrids>(std::move(result));
    part.gridSkin = withEdges(std::make_shared<const Image>(std::move(sheet)), *part.grids);
}

std::shared_ptr<const Image> withEdges(std::shared_ptr<const Image> gridSkin, const FaceGrids& grids) {
    std::shared_ptr<Image> changed; // most grids fill their cell, and then nothing is copied
    for (const auto& area : grids.grids) {
        const int cell = cellOf(area.width, area.height);
        if (area.width == cell && area.height == cell) continue;
        if (!changed) changed = std::make_shared<Image>(*gridSkin);
        for (int y = 0; y < cell; ++y) {
            for (int x = y < area.height ? area.width : 0; x < cell; ++x) {
                copyPixels(*changed, area.x + std::min(x, area.width - 1), area.y + std::min(y, area.height - 1), *changed, area.x + x, area.y + y, 1, 1);
            }
        }
    }
    return changed ? changed : gridSkin;
}

std::pair<double, double> nearestOnTriangle(const Vec3& p, const Vec3& a, const Vec3& b, const Vec3& c) {
    const Vec3 ab = minus(b, a), ac = minus(c, a), ap = minus(p, a);
    const double d1 = dot(ab, ap), d2 = dot(ac, ap);
    if (d1 <= 0 && d2 <= 0) return {0, 0};
    const Vec3 bp = minus(p, b);
    const double d3 = dot(ab, bp), d4 = dot(ac, bp);
    if (d3 >= 0 && d4 <= d3) return {1, 0};
    const double vc = d1 * d4 - d3 * d2;
    if (vc <= 0 && d1 >= 0 && d3 <= 0) return {d1 - d3 > 0 ? d1 / (d1 - d3) : 0, 0};
    const Vec3 cp = minus(p, c);
    const double d5 = dot(ab, cp), d6 = dot(ac, cp);
    if (d6 >= 0 && d5 <= d6) return {0, 1};
    const double vb = d5 * d2 - d1 * d6;
    if (vb <= 0 && d2 >= 0 && d6 <= 0) return {0, d2 - d6 > 0 ? d2 / (d2 - d6) : 0};
    const double va = d3 * d6 - d5 * d4;
    if (va <= 0 && d4 - d3 >= 0 && d5 - d6 >= 0) {
        const double t = (d4 - d3) / std::max(d4 - d3 + d5 - d6, 1e-30);
        return {1 - t, t};
    }
    const double whole = va + vb + vc;
    return whole > 0 ? std::pair{vb / whole, vc / whole} : std::pair{0.0, 0.0};
}

OnFace nearestOnFace(const Mesh& mesh, const Mesh::Face& face, const std::vector<PicturePoint>& corners, const Vec3& p) {
    OnFace best{{}, std::numeric_limits<double>::max()};
    for (std::size_t i = 2; i < face.size(); ++i) {
        const Vec3 &a = mesh.points[face[0]], &b = mesh.points[face[i - 1]], &c = mesh.points[face[i]];
        const auto [one, two] = nearestOnTriangle(p, a, b, c);
        const Vec3 away = minus(p, plus(a, plus(times(minus(b, a), one), times(minus(c, a), two))));
        const double distance2 = dot(away, away);
        if (distance2 >= best.distance2) continue;
        const auto mix = [&](float from, float to, float third) { return static_cast<float>(from + (to - from) * one + (third - from) * two); };
        best = {{mix(corners[0].x, corners[i - 1].x, corners[i].x), mix(corners[0].y, corners[i - 1].y, corners[i].y)}, distance2};
    }
    return best;
}

std::vector<LookPart> looksOf(const ModelPart& part, const Vec3& offset) {
    const auto shape = part.smooth ? smoothMesh(part.mesh, part.size) : part.mesh;
    LookPart look{minus(part.position, offset), part.turn, part.size, part.color, shape, true, part.skin};
    look.clear = static_cast<float>(part.transparency / 100);
    if (!part.mesh || !part.grids || !part.gridSkin) {
        if (part.skin) look.mesh = skinMesh(shape);
        return {look};
    }
    // Made once for each shape and its grids, so the graphics card gets them only once as well.
    struct Made {
        std::weak_ptr<const Mesh> mesh;
        std::weak_ptr<const FaceGrids> grids;
        std::shared_ptr<const Mesh> gridded, rest; // rest is null when every face has a grid
    };
    static std::map<std::pair<const Mesh*, const FaceGrids*>, Made> made;
    std::erase_if(made, [](const auto& entry) { return entry.second.mesh.expired() || entry.second.grids.expired(); });
    Made& known = made[{shape.get(), part.grids.get()}];
    if (!known.gridded) {
        const auto all = skinMesh(shape);
        Mesh gridded, rest;
        gridded.points = rest.points = all->points;
        const float width = static_cast<float>(part.gridSkin->width), height = static_cast<float>(part.gridSkin->height);
        for (std::size_t f = 0; f < all->faces.size(); ++f) {
            const auto* use = gridOn(part, f);
            Mesh& target = use ? gridded : rest;
            target.faces.push_back(all->faces[f]);
            if (!all->cornerNormals.empty()) target.cornerNormals.push_back(all->cornerNormals[f]);
            if (!use) {
                target.facePicture.push_back(all->facePicture[f]);
                continue;
            }
            const PixelArea& area = part.grids->grids.at(static_cast<std::size_t>(use->grid));
            std::vector<PicturePoint> corners;
            for (const auto& at : use->corners) {
                const auto place = [](float value, int start, int count) { return static_cast<float>(start) + (edgeMargin + value * (1 - 2 * edgeMargin)) * static_cast<float>(count); };
                corners.push_back({place(at.x, area.x, area.width) / width, place(at.y, area.y, area.height) / height});
            }
            target.facePicture.push_back(std::move(corners));
        }
        known = {shape, part.grids, std::make_shared<const Mesh>(std::move(gridded)),
                 rest.faces.empty() ? nullptr : std::make_shared<const Mesh>(std::move(rest))};
    }
    std::vector<LookPart> result;
    if (known.rest) {
        result.push_back(look);
        result.back().mesh = known.rest;
    }
    result.push_back(look);
    result.back().mesh = known.gridded;
    result.back().skin = part.gridSkin;
    return result;
}

} // namespace accursed
