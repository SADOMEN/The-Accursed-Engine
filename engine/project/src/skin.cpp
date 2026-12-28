// Made by AI
#include "accursed/project/face_grids.hpp"

#include <algorithm>
#include <cmath>
#include <map>

#include "accursed/world/geometry.hpp"

namespace accursed {

using namespace geometry;

namespace {

// ---- Numbers worth changing ----
constexpr int tileDetail = 8, cubeDetail = 16, cuboidDetail = 32, shapeDetail = 256;
constexpr int leastPerFace = 16;       // pixels a face of another shape should get
constexpr double faceMargin = 1.0 / 16; // around each face of another shape, so neighbours do not mix
constexpr double sideMargin = 1.0 / 1024;

constexpr std::array<const char*, 6> names{"front", "back", "top", "bottom", "left", "right"};
// The order of the faces in boxMesh().
constexpr std::array<Side, 6> faceSides{Side::front, Side::back, Side::bottom, Side::top, Side::left, Side::right};

int squaresAcross(std::size_t faces) { return std::max(static_cast<int>(std::ceil(std::sqrt(static_cast<double>(faces)) - 1e-9)), 1); }

PicturePoint inPicture(double x, double y) { return {static_cast<float>(x), static_cast<float>(y)}; }

// Where a corner on a side of the box is, from 0 to 1.
std::pair<double, double> acrossAndDown(Side side, const Vec3& p) {
    switch (side) {
    case Side::front: return {p.x + 0.5, 0.5 - p.y};
    case Side::back: return {0.5 - p.x, 0.5 - p.y};
    case Side::top: return {p.x + 0.5, 0.5 - p.z};
    case Side::bottom: return {p.x + 0.5, p.z + 0.5};
    case Side::left: return {0.5 - p.z, 0.5 - p.y};
    default: return {p.z + 0.5, 0.5 - p.y};
    }
}

std::shared_ptr<const Mesh> skinnedBox() {
    static const auto box = [] {
        Mesh mesh = boxMesh();
        for (std::size_t f = 0; f < mesh.faces.size(); ++f) {
            const int side = static_cast<int>(faceSides.at(f));
            std::vector<PicturePoint> corners;
            for (const auto id : mesh.faces[f]) {
                const auto [across, down] = acrossAndDown(faceSides.at(f), mesh.points[id]);
                corners.push_back(inPicture((side % 3 + std::clamp(across, sideMargin, 1 - sideMargin)) / 3,
                                            (side / 3 + std::clamp(down, sideMargin, 1 - sideMargin)) / 2));
            }
            mesh.facePicture.push_back(std::move(corners));
        }
        return std::make_shared<const Mesh>(std::move(mesh));
    }();
    return box;
}

// How far along two edges of a triangle a place is. Below 0 or adding up to more than 1 is outside.
struct Along {
    double one = 0, two = 0;
    [[nodiscard]] double inside() const { return std::min({one, two, 1 - one - two}); }
};
std::optional<Along> along(double x, double y, double ax, double ay, double bx, double by, double cx, double cy) {
    const double area = (bx - ax) * (cy - ay) - (cx - ax) * (by - ay);
    if (std::abs(area) < 1e-14) return std::nullopt;
    return Along{((x - ax) * (cy - ay) - (cx - ax) * (y - ay)) / area, ((bx - ax) * (y - ay) - (x - ax) * (by - ay)) / area};
}

void placed(const ModelPart& part, Mesh& mesh) {
    const Rotation turned = rotation(part.turn);
    for (auto& p : mesh.points) p = plus(part.position, apply(turned, {p.x * part.size.x, p.y * part.size.y, p.z * part.size.z}));
}

} // namespace

const char* sideName(Side side) { return names.at(static_cast<std::size_t>(side)); }
Side sideOfFace(std::size_t face) { return faceSides.at(face); }

int detailOf(const ModelPart& part, bool tile) {
    if (part.skin) return isCuboid(part) ? part.skin->width / 3 : part.skin->width;
    if (isCuboid(part)) {
        const bool cube = std::abs(part.size.x - part.size.y) < 1e-6 && std::abs(part.size.x - part.size.z) < 1e-6;
        return tile ? tileDetail : cube ? cubeDetail : cuboidDetail;
    }
    int detail = shapeDetail;
    while (detail < 2048 && detail / squaresAcross(part.mesh->faces.size()) < leastPerFace) detail *= 2;
    return detail;
}

std::vector<int> detailChoices(const ModelPart& part) {
    if (isCuboid(part)) return {8, 16, 32, 64};
    return {128, 256, 512, 1024, 2048};
}

Image clearSkin(const ModelPart& part, int detail) {
    const bool cuboid = isCuboid(part);
    Image image{cuboid ? detail * 3 : detail, cuboid ? detail * 2 : detail, {}, cuboid ? detail : 1, !cuboid};
    image.pixels.resize(static_cast<std::size_t>(image.width) * static_cast<std::size_t>(image.height) * 4);
    return image;
}

Image withDetail(const ModelPart& part, int detail) {
    Image result = clearSkin(part, detail);
    if (!part.skin) return result;
    const Image& from = *part.skin;
    for (int y = 0; y < result.height; ++y) {
        for (int x = 0; x < result.width; ++x) {
            const auto source = static_cast<std::size_t>((2 * y + 1) * from.height / (2 * result.height)) * static_cast<std::size_t>(from.width) +
                                static_cast<std::size_t>((2 * x + 1) * from.width / (2 * result.width));
            result.take(static_cast<std::size_t>(y) * static_cast<std::size_t>(result.width) + static_cast<std::size_t>(x), from, source);
        }
    }
    return result;
}

bool hasMaterial(const std::shared_ptr<const Image>& image) {
    return image && std::any_of(image->surface.begin(), image->surface.end(), [](const Surface& each) { return each != Surface{}; });
}

Image materialPicture(const Image& skin) {
    Image picture{skin.width, skin.height, std::vector<std::uint8_t>(skin.pixels.size())};
    for (std::size_t i = 0; i < skin.surface.size(); ++i) {
        const Surface& from = skin.surface[i];
        if (from == Surface{}) continue;
        picture.pixels[i * 4] = from.shine;
        picture.pixels[i * 4 + 1] = from.metal;
        picture.pixels[i * 4 + 2] = static_cast<std::uint8_t>(128 + from.raised);
        picture.pixels[i * 4 + 3] = 255;
    }
    return picture;
}

void readMaterial(Image& skin, const Image& picture, int left, int top) {
    for (int y = 0; y < skin.height; ++y) {
        for (int x = 0; x < skin.width; ++x) {
            const auto* from = &picture.pixels[(static_cast<std::size_t>(top + y) * static_cast<std::size_t>(picture.width) + static_cast<std::size_t>(left + x)) * 4];
            if (from[3] < 128) continue;
            skin.setSurface(static_cast<std::size_t>(y) * static_cast<std::size_t>(skin.width) + static_cast<std::size_t>(x),
                             {from[0], from[1], static_cast<std::int8_t>(from[2] - 128)});
        }
    }
}

std::shared_ptr<const Mesh> skinMesh(const std::shared_ptr<const Mesh>& mesh) {
    if (!mesh) return skinnedBox();
    // Made once for each shape, so the graphics card gets it only once as well.
    static std::map<const Mesh*, std::pair<std::weak_ptr<const Mesh>, std::shared_ptr<const Mesh>>> made;
    std::erase_if(made, [](const auto& entry) { return entry.second.first.expired(); });
    auto& [source, result] = made[mesh.get()];
    if (result) return result;
    source = mesh;
    Mesh skinned = *mesh;
    const int across = squaresAcross(mesh->faces.size());
    skinned.facePicture.clear();
    for (std::size_t f = 0; f < mesh->faces.size(); ++f) {
        // Depends only on which corners a face has, so moving points never tears the skin.
        const std::size_t count = mesh->faces[f].size();
        const double left = static_cast<double>(f % static_cast<std::size_t>(across)), top = static_cast<double>(f / static_cast<std::size_t>(across));
        std::vector<PicturePoint> corners;
        for (std::size_t i = 0; i < count; ++i) {
            double x = 0, y = 0;
            if (count <= 4) {
                x = i == 1 || i == 2 ? 1 : 0;
                y = i >= 2 ? 1 : 0;
                if (count == 3 && i == 2) x = 0;
            } else {
                const double angle = 2 * 3.14159265358979323846 * static_cast<double>(i) / static_cast<double>(count);
                x = 0.5 + std::cos(angle) / 2;
                y = 0.5 + std::sin(angle) / 2;
            }
            corners.push_back(inPicture((left + faceMargin + x * (1 - 2 * faceMargin)) / across, (top + faceMargin + y * (1 - 2 * faceMargin)) / across));
        }
        skinned.facePicture.push_back(std::move(corners));
    }
    return result = std::make_shared<const Mesh>(std::move(skinned));
}

Vec3 onSide(Side side, double across, double down) {
    const double u = across - 0.5, v = 0.5 - down;
    switch (side) {
    case Side::front: return {u, v, -0.5};
    case Side::back: return {-u, v, 0.5};
    case Side::top: return {u, 0.5, v};
    case Side::bottom: return {u, -0.5, -v};
    case Side::left: return {-0.5, v, -u};
    default: return {0.5, v, u};
    }
}

Pixel pixelAt(const ModelPart& part, std::size_t face, Vec3 point, int detail) {
    Vec3 own = undo(rotation(part.turn), minus(point, part.position));
    own = {own.x / part.size.x, own.y / part.size.y, own.z / part.size.z};
    const Side side = sideOfFace(face);
    const auto [across, down] = acrossAndDown(side, own);
    const auto pixel = [&](double value) { return std::clamp(static_cast<int>(std::floor(value * detail + 1e-7)), 0, detail - 1); };
    const int number = static_cast<int>(side);
    return {number % 3 * detail + pixel(across), number / 3 * detail + pixel(down)};
}

std::vector<PixelSpot> spotsOf(const ModelPart& part, int detail) {
    Mesh mesh = *skinMesh(part.mesh);
    placed(part, mesh);
    const bool cuboid = isCuboid(part);
    const int width = cuboid ? detail * 3 : detail, height = cuboid ? detail * 2 : detail;
    const int columns = cuboid ? 3 : squaresAcross(mesh.faces.size()), rows = cuboid ? 2 : columns;
    std::vector<PixelSpot> spots(static_cast<std::size_t>(width) * static_cast<std::size_t>(height));
    std::vector<Vec3> normals;
    for (const auto& face : mesh.faces) normals.push_back(faceNormal(mesh, face));
    std::array<std::size_t, 6> faceOfSide{};
    for (std::size_t f = 0; cuboid && f < 6; ++f) faceOfSide.at(static_cast<std::size_t>(faceSides.at(f))) = f;

    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            std::size_t f = static_cast<std::size_t>((2 * y + 1) * rows / (2 * height) * columns + (2 * x + 1) * columns / (2 * width));
            if (cuboid) f = faceOfSide.at(f);
            if (f >= mesh.faces.size()) continue;
            const auto& face = mesh.faces[f];
            const auto& at = mesh.facePicture[f];
            const double px = (x + 0.5) / width, py = (y + 0.5) / height;
            // Pixels just outside a face continue it, so its edges are painted as well.
            double best = -1e9;
            PixelSpot& spot = spots[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)];
            for (std::size_t i = 2; i < face.size(); ++i) {
                const auto share = along(px, py, at[0].x, at[0].y, at[i - 1].x, at[i - 1].y, at[i].x, at[i].y);
                if (!share || share->inside() <= best) continue;
                best = share->inside();
                const Vec3& a = mesh.points[face[0]];
                spot = {plus(a, plus(times(minus(mesh.points[face[i - 1]], a), share->one), times(minus(mesh.points[face[i]], a), share->two))), normals[f], true, static_cast<int>(f)};
            }
        }
    }
    return spots;
}

Image inventoryPicture(const Model& model) {
    constexpr int least = 16, most = 128;
    const Bounds bounds = boundsOf(model);
    const double wide = std::max({bounds.size().x, bounds.size().y, 1e-6});
    // As sharp as the sharpest side in front.
    double sharpest = least;
    for (const auto& part : model.parts) {
        if (isCuboid(part) && part.skin) sharpest = std::max(sharpest, detailOf(part) * wide / std::max(part.size.x, part.size.y));
        else if (!isCuboid(part)) sharpest = std::max(sharpest, 64.0);
    }
    // One cuboid keeps its own number of pixels, even if that is only 8.
    if (model.parts.size() == 1 && isCuboid(model.parts[0]) && model.parts[0].skin) sharpest = detailOf(model.parts[0]);
    int size = 8;
    while (size < most && size < sharpest - 1e-6) size *= 2;
    // The same for a grid on the front of a single part, such as 24 x 24.
    if (model.parts.size() == 1 && model.parts[0].grids) {
        const ModelPart& part = model.parts[0];
        Mesh mesh = *part.mesh;
        placed(part, mesh);
        for (std::size_t f = 0; f < mesh.faces.size(); ++f) {
            const auto area = areaOf(part, f, 0);
            if (!area || faceNormal(mesh, mesh.faces[f]).z > -0.999) continue;
            const double across = area->width * wide / bounds.size().x, down = area->height * wide / bounds.size().y;
            const double count = std::max(across, down);
            if (count >= 8 && count <= most && std::abs(count - std::round(count)) < 1e-6) size = static_cast<int>(std::lround(count));
            break;
        }
    }

    Image image{size, size, std::vector<std::uint8_t>(static_cast<std::size_t>(size) * static_cast<std::size_t>(size) * 4)};
    std::vector<double> nearest(static_cast<std::size_t>(size) * static_cast<std::size_t>(size), 1e18);
    const double pixel = wide / size, left = bounds.middle().x - wide / 2, top = bounds.middle().y + wide / 2;
    for (const auto& part : model.parts) {
        for (const LookPart& look : looksOf(part)) {
        Mesh mesh = look.mesh ? *look.mesh : boxMesh();
        placed(part, mesh);
        for (std::size_t f = 0; f < mesh.faces.size(); ++f) {
            const auto& face = mesh.faces[f];
            for (std::size_t i = 2; i < face.size(); ++i) {
                const Vec3 &a = mesh.points[face[0]], &b = mesh.points[face[i - 1]], &c = mesh.points[face[i]];
                const auto first = [&](double low, double from) { return std::max(static_cast<int>(std::floor((low - from) / pixel)) - 1, 0); };
                const int x0 = first(std::min({a.x, b.x, c.x}), left), y0 = first(-std::max({a.y, b.y, c.y}), -top);
                for (int y = y0; y < size && top - y * pixel >= std::min({a.y, b.y, c.y}); ++y) {
                    for (int x = x0; x < size && left + x * pixel <= std::max({a.x, b.x, c.x}); ++x) {
                        const auto share = along(left + (x + 0.5) * pixel, top - (y + 0.5) * pixel, a.x, a.y, b.x, b.y, c.x, c.y);
                        if (!share || share->inside() < -1e-9) continue;
                        const double z = a.z + (b.z - a.z) * share->one + (c.z - a.z) * share->two;
                        const std::size_t at = static_cast<std::size_t>(y) * static_cast<std::size_t>(size) + static_cast<std::size_t>(x);
                        if (z >= nearest[at]) continue;
                        nearest[at] = z;
                        std::array<float, 3> color{part.color.red * 255, part.color.green * 255, part.color.blue * 255};
                        if (look.skin) {
                            const auto& in = mesh.facePicture[f];
                            const double u = in[0].x + (in[i - 1].x - in[0].x) * share->one + (in[i].x - in[0].x) * share->two;
                            const double v = in[0].y + (in[i - 1].y - in[0].y) * share->one + (in[i].y - in[0].y) * share->two;
                            const auto along_ = [](double value, int count) { return std::clamp(static_cast<int>(value * count), 0, count - 1); };
                            const auto* painted = &look.skin->pixels[(static_cast<std::size_t>(along_(v, look.skin->height)) * static_cast<std::size_t>(look.skin->width) +
                                                                      static_cast<std::size_t>(along_(u, look.skin->width))) * 4];
                            for (std::size_t d = 0; d < 3; ++d) color[d] += (static_cast<float>(painted[d]) - color[d]) * static_cast<float>(painted[3]) / 255;
                        }
                        for (std::size_t d = 0; d < 3; ++d) image.pixels[at * 4 + d] = static_cast<std::uint8_t>(std::lround(std::clamp(color[d], 0.0f, 255.0f)));
                        image.pixels[at * 4 + 3] = 255;
                    }
                }
            }
        }
        }
    }
    return image;
}

} // namespace accursed
