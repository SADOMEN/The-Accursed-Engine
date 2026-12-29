// Made by AI
#include "accursed/editor/grid_tools.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>

#include "accursed/editor/skin_tools.hpp"
#include "accursed/project/paint_layers.hpp"

namespace accursed {

using namespace geometry;

namespace {

constexpr double flatEnough = 0.9999; // how alike the directions of two faces must be, up to 1
constexpr double sameFace = 0.95;     // the same, for a face that came from another

Vec3 middleOf(const Mesh& mesh, const Mesh::Face& face) {
    Vec3 sum;
    for (const auto id : face) sum = plus(sum, times(mesh.points[id], 1.0 / static_cast<double>(face.size())));
    return sum;
}

double length(const Vec3& v) { return std::sqrt(dot(v, v)); }

// The way across and up a grid on a face that looks along normal, matching the sides of a cuboid.
std::pair<Vec3, Vec3> directions(const Mesh& mesh, const std::set<FaceId>& faces, const Vec3& normal) {
    const Vec3 above = std::abs(normal.y) > 0.95 ? Vec3{0, 0, normal.y > 0 ? 1.0 : -1.0} : Vec3{0, 1, 0};
    Vec3 up = unit(minus(above, times(normal, dot(above, normal))));
    Vec3 across = cross(normal, up);
    const auto& face = mesh.faces.at(*faces.begin());
    if (faces.size() == 1 && face.size() == 4) {
        // Straight along the edges of a rectangle that is tilted.
        const Vec3 one = minus(mesh.points[face[1]], mesh.points[face[0]]), two = minus(mesh.points[face[3]], mesh.points[face[0]]);
        const Vec3 opposite = minus(minus(mesh.points[face[2]], mesh.points[face[3]]), one);
        const double a = length(one), b = length(two);
        if (a > 0 && b > 0 && length(opposite) < a * 1e-3 && std::abs(dot(one, two)) < a * b * 1e-3) {
            Vec3 best = across;
            double most = -1;
            for (const Vec3& way : {times(one, 1 / a), times(one, -1 / a), times(two, 1 / b), times(two, -1 / b)}) {
                if (dot(way, across) > most) most = dot(way, across), best = way;
            }
            across = best;
            up = cross(across, normal);
        }
    }
    return {across, up};
}

// The painted pixel at a place in a picture.
std::size_t pixelIn(const Image& image, const PixelArea& area, const PicturePoint& place) {
    const auto pixel = [](float value, int count) { return std::clamp(static_cast<int>(value * static_cast<float>(count)), 0, count - 1); };
    return static_cast<std::size_t>(area.y + pixel(place.y, area.height)) * static_cast<std::size_t>(image.width) + static_cast<std::size_t>(area.x + pixel(place.x, area.width));
}

} // namespace

std::vector<std::set<FaceId>> flatAreas(const Mesh& mesh, const std::set<FaceId>& faces) {
    std::map<Edge, std::vector<FaceId>> beside;
    for (const auto f : faces) {
        const auto& face = mesh.faces.at(f);
        for (std::size_t i = 0; i < face.size(); ++i) beside[edgeOf(face[i], face[(i + 1) % face.size()])].push_back(f);
    }
    std::set<FaceId> left = faces;
    std::vector<std::set<FaceId>> areas;
    while (!left.empty()) {
        std::set<FaceId> area;
        const Vec3 normal = faceNormal(mesh, mesh.faces[*left.begin()]);
        std::vector<FaceId> waiting{*left.begin()};
        left.erase(left.begin());
        while (!waiting.empty()) {
            const FaceId f = waiting.back();
            waiting.pop_back();
            area.insert(f);
            const auto& face = mesh.faces[f];
            for (std::size_t i = 0; i < face.size(); ++i) {
                for (const auto next : beside[edgeOf(face[i], face[(i + 1) % face.size()])]) {
                    if (left.contains(next) && dot(faceNormal(mesh, mesh.faces[next]), normal) > flatEnough) {
                        left.erase(next);
                        waiting.push_back(next);
                    }
                }
            }
        }
        areas.push_back(std::move(area));
    }
    return areas;
}

ModelPart withGrid(ModelPart given, const std::set<FaceId>& faces, GridSize size) {
    if (isCuboid(given) || faces.empty()) return given;
    if (!given.layers.empty()) return eachLayer(given, [&](ModelPart one) { return withGrid(std::move(one), faces, size); });
    ModelPart part = std::move(given);
    // The shape as large as it is in the model, but not turned, so up is the part's own up.
    Mesh own = *part.mesh;
    for (auto& p : own.points) p = {p.x * part.size.x, p.y * part.size.y, p.z * part.size.z};
    const Vec3 normal = faceNormal(own, own.faces.at(*faces.begin()));
    if (normal == Vec3{}) return part; // no area to paint
    const auto [across, up] = directions(own, faces, normal);

    double left = 1e18, right = -1e18, top = 1e18, bottom = -1e18;
    for (const auto f : faces) {
        for (const auto id : own.faces.at(f)) {
            left = std::min(left, dot(own.points[id], across));
            right = std::max(right, dot(own.points[id], across));
            top = std::min(top, -dot(own.points[id], up));
            bottom = std::max(bottom, -dot(own.points[id], up));
        }
    }
    const double wide = std::max(right - left, 1e-9), tall = std::max(bottom - top, 1e-9);

    // Start with what can be seen there now.
    Image picture{size.width, size.height, std::vector<std::uint8_t>(static_cast<std::size_t>(size.width) * static_cast<std::size_t>(size.height) * 4)};
    const bool painted = part.skin || std::any_of(faces.begin(), faces.end(), [&](FaceId f) { return gridOn(part, f); });
    if (painted) {
        const auto skinned = skinMesh(part.mesh);
        const Vec3 start = times(normal, dot(own.points[own.faces[*faces.begin()][0]], normal));
        for (int y = 0; y < size.height; ++y) {
            for (int x = 0; x < size.width; ++x) {
                const Vec3 point = plus(start, plus(times(across, left + (x + 0.5) / size.width * wide), times(up, -(top + (y + 0.5) / size.height * tall))));
                OnFace best{{}, std::numeric_limits<double>::max()};
                FaceId from = 0;
                for (const auto f : faces) {
                    const auto* use = gridOn(part, f);
                    const OnFace here = nearestOnFace(own, own.faces[f], use ? use->corners : skinned->facePicture[f], point);
                    if (here.distance2 < best.distance2) best = here, from = f;
                }
                const auto* use = gridOn(part, from);
                if (!use && !part.skin) continue;
                const Image& source = use ? *part.gridSkin : *part.skin;
                const PixelArea area = use ? part.grids->grids.at(static_cast<std::size_t>(use->grid)) : PixelArea{0, 0, source.width, source.height};
                picture.take(static_cast<std::size_t>(y) * static_cast<std::size_t>(size.width) + static_cast<std::size_t>(x), source, pixelIn(source, area, best.place));
            }
        }
    }

    LooseGrids loose = looseGrids(part);
    const int number = static_cast<int>(loose.pictures.size());
    loose.pictures.push_back(std::move(picture));
    for (const auto f : faces) {
        FaceGrids::Use use{number, {}};
        for (const auto id : own.faces[f]) {
            use.corners.push_back({static_cast<float>((dot(own.points[id], across) - left) / wide), static_cast<float>((-dot(own.points[id], up) - top) / tall)});
        }
        loose.faces[f] = std::move(use);
    }
    setGrids(part, std::move(loose));
    return part;
}

ModelPart withGrids(ModelPart part, const std::set<FaceId>& faces, GridSize size) {
    if (isCuboid(part)) return part;
    Mesh own = *part.mesh;
    for (auto& p : own.points) p = {p.x * part.size.x, p.y * part.size.y, p.z * part.size.z};
    for (const auto& area : flatAreas(own, faces)) part = withGrid(std::move(part), area, size);
    return part;
}

ModelPart withoutGrid(ModelPart part, int grid) {
    if (isCuboid(part)) return part;
    if (!part.layers.empty()) return eachLayer(part, [&](ModelPart one) { return withoutGrid(std::move(one), grid); });
    LooseGrids loose = looseGrids(part);
    for (auto& use : loose.faces) {
        if (use.grid == grid) use = {};
    }
    setGrids(part, std::move(loose));
    return part;
}

ModelPart withGridSize(ModelPart part, int grid, GridSize size) {
    if (isCuboid(part)) return part;
    if (!part.layers.empty()) return eachLayer(part, [&](ModelPart one) { return withGridSize(std::move(one), grid, size); });
    LooseGrids loose = looseGrids(part);
    if (grid < 0 || grid >= static_cast<int>(loose.pictures.size())) return part;
    Image& picture = loose.pictures[static_cast<std::size_t>(grid)];
    Image next{size.width, size.height, std::vector<std::uint8_t>(static_cast<std::size_t>(size.width) * static_cast<std::size_t>(size.height) * 4)};
    for (int y = 0; y < size.height; ++y) {
        for (int x = 0; x < size.width; ++x) {
            const PicturePoint place{(static_cast<float>(x) + 0.5f) / static_cast<float>(size.width), (static_cast<float>(y) + 0.5f) / static_cast<float>(size.height)};
            next.take(static_cast<std::size_t>(y) * static_cast<std::size_t>(size.width) + static_cast<std::size_t>(x), picture, pixelIn(picture, {0, 0, picture.width, picture.height}, place));
        }
    }
    picture = std::move(next);
    setGrids(part, std::move(loose));
    return part;
}

ModelPart withSideGrids(ModelPart part, GridSize size) {
    if (!isCuboid(part)) return part;
    if (!part.layers.empty()) return eachLayer(part, [&](ModelPart one) { return withSideGrids(std::move(one), size); });
    if (!part.skin) part.skin = std::make_shared<const Image>(clearSkin(part, detailOf(part)));
    ModelPart result = part;
    result.mesh = std::make_shared<const Mesh>(boxMesh());
    result.skin.reset();
    carryGrids(part, result);
    for (int i = 0; i < 6; ++i) result = withGridSize(std::move(result), i, size);
    return result;
}

ModelPart joined(const std::vector<ModelPart>& parts) {
    ModelPart whole = parts.back();
    whole.layers.clear();
    whole.skin.reset();
    whole.grids.reset();
    whole.gridSkin.reset();
    const Color color = whole.color;
    const auto otherColor = [&](const ModelPart& part) { return part.color.red != color.red || part.color.green != color.green || part.color.blue != color.blue; };
    const bool painted = std::any_of(parts.begin(), parts.end(), [&](const ModelPart& part) { return part.skin || part.gridSkin || otherColor(part); });

    Mesh mesh;
    LooseGrids all;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        ModelPart part = parts[i];
        part.layers.clear();
        if (isCuboid(part)) {
            const ModelPart box = part;
            part.mesh = std::make_shared<const Mesh>(boxMesh());
            part.skin.reset();
            carryGrids(box, part);
        }
        // The skin of the last one goes along as it is. Everything else gets sharp pixels.
        const bool last = i + 1 == parts.size();
        if (painted && !last) {
            std::set<FaceId> bare;
            for (FaceId f = 0; f < part.mesh->faces.size(); ++f) {
                if (!gridOn(part, f)) bare.insert(f);
            }
            part = withGrids(std::move(part), bare, {16, 16});
        }
        const Mesh piece = meshOf(part);
        const auto first = static_cast<PointId>(mesh.points.size());
        mesh.points.insert(mesh.points.end(), piece.points.begin(), piece.points.end());
        for (auto face : piece.faces) {
            for (auto& id : face) id += first;
            mesh.faces.push_back(std::move(face));
        }
        LooseGrids loose = looseGrids(part);
        loose.faces.resize(piece.faces.size());
        if (otherColor(part)) {
            // Its own color shows where nothing was painted.
            const std::array<float, 3> under{part.color.red, part.color.green, part.color.blue};
            for (auto& picture : loose.pictures) {
                for (std::size_t p = 0; p + 3 < picture.pixels.size(); p += 4) {
                    const float cover = static_cast<float>(picture.pixels[p + 3]) / 255.0f;
                    for (std::size_t c = 0; c < 3; ++c) {
                        const float mixed = static_cast<float>(picture.pixels[p + c]) * cover + std::clamp(under[c], 0.0f, 1.0f) * 255.0f * (1 - cover);
                        picture.pixels[p + c] = static_cast<std::uint8_t>(std::lround(mixed));
                    }
                    picture.pixels[p + 3] = 255;
                }
            }
        }
        for (auto& use : loose.faces) {
            if (use.grid >= 0) use.grid += static_cast<int>(all.pictures.size());
            all.faces.push_back(std::move(use));
        }
        for (auto& picture : loose.pictures) all.pictures.push_back(std::move(picture));
    }
    whole = withMesh(std::move(whole), mesh, true);
    if (!isCuboid(parts.back()) && parts.back().skin) whole.skin = carriedOver(parts.back(), whole);
    if (!all.pictures.empty()) setGrids(whole, std::move(all));
    return whole;
}

void carryPaint(const ModelPart& from, ModelPart& to, bool mirror) {
    to = eachLayer(from, [&](const ModelPart& one) {
        ModelPart painted = to;
        painted.layers.clear();
        // The sides of a cuboid turn into grids, which keeps them sharp.
        painted.skin = isCuboid(one) && !isCuboid(to) ? nullptr : carriedOver(one, to, mirror);
        carryGrids(one, painted, mirror);
        return painted;
    });
}

void carryGrids(const ModelPart& from, ModelPart& to, bool mirror) {
    to.grids.reset();
    to.gridSkin.reset();
    if (isCuboid(to)) return;
    LooseGrids loose = looseGrids(from);
    if (loose.pictures.empty()) return;
    for (auto& picture : loose.pictures) {
        for (auto& glow : picture.glow) glow = mirror ? mirrored(glow) : glow;
    }
    const Mesh old = meshOf(from), now = meshOf(to);
    std::vector<FaceId> gridded;
    std::vector<Vec3> normals;
    for (FaceId f = 0; f < old.faces.size(); ++f) {
        if (loose.faces[f].grid < 0) continue;
        gridded.push_back(f);
        normals.push_back(faceNormal(old, old.faces[f]));
    }
    const auto there = [&](Vec3 v) { return mirror ? Vec3{-v.x, v.y, v.z} : v; };
    std::vector<FaceGrids::Use> uses(now.faces.size());
    for (FaceId f = 0; f < now.faces.size(); ++f) {
        const auto& face = now.faces[f];
        const Vec3 normal = there(faceNormal(now, face));
        if (normal == Vec3{}) continue; // new, and still without any area
        const Vec3 middle = there(middleOf(now, face));
        double wide = 0;
        for (const auto id : face) wide = std::max(wide, length(minus(there(now.points[id]), middle)));
        double nearest = wide * wide * 4e-4; // it has to lie on the old face
        std::optional<FaceId> source;
        for (std::size_t i = 0; i < gridded.size(); ++i) {
            if (dot(normals[i], normal) < sameFace) continue;
            const double distance2 = nearestOnFace(old, old.faces[gridded[i]], loose.faces[gridded[i]].corners, middle).distance2;
            if (distance2 < nearest) nearest = distance2, source = gridded[i];
        }
        if (!source) continue;
        uses[f].grid = loose.faces[*source].grid;
        for (const auto id : face) uses[f].corners.push_back(nearestOnFace(old, old.faces[*source], loose.faces[*source].corners, there(now.points[id])).place);
    }
    loose.faces = std::move(uses);
    setGrids(to, std::move(loose));
}

} // namespace accursed
