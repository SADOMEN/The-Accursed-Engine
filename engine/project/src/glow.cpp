// Light from painted pixels. Pixels that glow the same way share one light, in
// the middle of them, so a painted lamp costs no more than any other light.

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

#include "accursed/project/face_grids.hpp"
#include "accursed/world/geometry.hpp"

namespace accursed {

using namespace geometry;

namespace {

// ---- Numbers worth changing ----
constexpr double lift = 0.02;          // meters from the surface to the light
constexpr double sameWay = 0.9;        // how alike faces are that share a beam: 1 is only the very same direction
constexpr std::size_t mostBeams = 8;   // for each part. The ones with the most pixels stay

// How each kind looks in a picture, in the order of Glow. none is clear.
constexpr std::array<std::array<std::uint8_t, 3>, 9> glowColors{
    {{0, 0, 0}, {255, 255, 255}, {255, 255, 0}, {0, 255, 0}, {255, 0, 255}, {255, 0, 0}, {0, 255, 255}, {0, 0, 255}, {255, 128, 0}}};

struct Patch {
    Glow glow = Glow::none;
    Vec3 way;            // of the first pixel
    Vec3 point, normal;  // added up
    std::array<double, 3> color{};
    double count = 0;
};

class Patches {
public:
    explicit Patches(const ModelPart& part) : part_(part) {}

    void add(const Image& image, std::size_t pixel, const Vec3& point, const Vec3& normal) {
        const Glow glow = image.glowAt(pixel);
        if (glow == Glow::none) return;
        auto found = std::find_if(patches_.begin(), patches_.end(), [&](const Patch& p) { return p.glow == glow && (glow != Glow::out || dot(p.way, normal) > sameWay); });
        if (found == patches_.end()) found = patches_.insert(patches_.end(), {.glow = glow, .way = normal});
        found->point = plus(found->point, point);
        found->normal = plus(found->normal, normal);
        const auto* painted = &image.pixels[pixel * 4];
        const std::array<float, 3> under{part_.color.red, part_.color.green, part_.color.blue};
        for (std::size_t d = 0; d < 3; ++d) found->color[d] += under[d] + (painted[d] / 255.0 - under[d]) * painted[3] / 255.0;
        ++found->count;
    }

    [[nodiscard]] std::vector<Light> lights() {
        std::stable_sort(patches_.begin(), patches_.end(), [](const Patch& a, const Patch& b) { return a.count > b.count; });
        if (patches_.size() > mostBeams) patches_.resize(mostBeams);
        std::vector<Light> result;
        for (const auto& patch : patches_) {
            const Vec3 normal = times(patch.normal, 1 / patch.count);
            const auto part = [&](std::size_t d) { return static_cast<float>(patch.color.at(d) / patch.count); };
            Light light{.color = {part(0), part(1), part(2)}, .reach = part_.glowReach, .strength = part_.glowStrength,
                        .position = plus(times(patch.point, 1 / patch.count), times(normal, lift))};
            switch (patch.glow) {
            case Glow::out: light.towards = unit(patch.normal); break;
            case Glow::up: light.towards = Vec3{0, 1, 0}; break;
            case Glow::down: light.towards = Vec3{0, -1, 0}; break;
            case Glow::left: light.towards = Vec3{-1, 0, 0}; break;
            case Glow::right: light.towards = Vec3{1, 0, 0}; break;
            case Glow::front: light.towards = Vec3{0, 0, -1}; break;
            case Glow::back: light.towards = Vec3{0, 0, 1}; break;
            default: break;
            }
            result.push_back(light);
        }
        return result;
    }

private:
    const ModelPart& part_;
    std::vector<Patch> patches_;
};

// Every pixel of the grids that lies on a face, and where that is.
void addGrids(const ModelPart& part, Patches& patches) {
    const Rotation turned = rotation(part.turn);
    Mesh mesh = *part.mesh;
    for (auto& p : mesh.points) p = plus(part.position, apply(turned, {p.x * part.size.x, p.y * part.size.y, p.z * part.size.z}));
    for (std::size_t f = 0; f < mesh.faces.size(); ++f) {
        const auto* use = gridOn(part, f);
        if (!use) continue;
        const auto& face = mesh.faces[f];
        const PixelArea& area = part.grids->grids.at(static_cast<std::size_t>(use->grid));
        const Vec3 normal = faceNormal(mesh, face);
        for (std::size_t i = 2; i < face.size(); ++i) {
            const std::array<std::size_t, 3> ids{0, i - 1, i};
            std::array<double, 3> x{}, y{};
            for (std::size_t c = 0; c < 3; ++c) x[c] = static_cast<double>(use->corners[ids[c]].x) * area.width, y[c] = static_cast<double>(use->corners[ids[c]].y) * area.height;
            const double size = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
            if (std::abs(size) < 1e-9) continue;
            const auto first = [](const std::array<double, 3>& v) { return std::max(static_cast<int>(std::floor(std::min({v[0], v[1], v[2]}))), 0); };
            const auto last = [](const std::array<double, 3>& v, int count) { return std::min(static_cast<int>(std::ceil(std::max({v[0], v[1], v[2]}))), count); };
            for (int py = first(y); py < last(y, area.height); ++py) {
                for (int px = first(x); px < last(x, area.width); ++px) {
                    const std::size_t pixel = static_cast<std::size_t>(area.y + py) * static_cast<std::size_t>(part.gridSkin->width) + static_cast<std::size_t>(area.x + px);
                    if (part.gridSkin->glowAt(pixel) == Glow::none) continue;
                    const double wayX = px + 0.5 - x[0], wayY = py + 0.5 - y[0];
                    const double one = (wayX * (y[2] - y[0]) - (x[2] - x[0]) * wayY) / size, two = ((x[1] - x[0]) * wayY - wayX * (y[1] - y[0])) / size;
                    if (std::min({one, two, 1 - one - two}) < -1e-9) continue;
                    const Vec3& a = mesh.points[face[0]];
                    patches.add(*part.gridSkin, pixel, plus(a, plus(times(minus(mesh.points[face[i - 1]], a), one), times(minus(mesh.points[face[i]], a), two))), normal);
                }
            }
        }
    }
}

} // namespace

bool glows(const std::shared_ptr<const Image>& image) {
    return image && std::any_of(image->glow.begin(), image->glow.end(), [](Glow glow) { return glow != Glow::none; });
}

Glow mirrored(Glow glow) { return glow == Glow::left ? Glow::right : glow == Glow::right ? Glow::left : glow; }

Image glowPicture(const Image& skin) {
    Image picture{skin.width, skin.height, std::vector<std::uint8_t>(skin.pixels.size())};
    for (std::size_t i = 0; i < skin.glow.size(); ++i) {
        if (skin.glow[i] == Glow::none) continue;
        const auto& color = glowColors.at(static_cast<std::size_t>(skin.glow[i]));
        std::copy(color.begin(), color.end(), &picture.pixels[i * 4]);
        picture.pixels[i * 4 + 3] = 255;
    }
    return picture;
}

void readGlow(Image& skin, const Image& picture, int left, int top) {
    for (int y = 0; y < skin.height; ++y) {
        for (int x = 0; x < skin.width; ++x) {
            const auto* color = &picture.pixels[(static_cast<std::size_t>(top + y) * static_cast<std::size_t>(picture.width) + static_cast<std::size_t>(left + x)) * 4];
            if (color[3] < 128) continue;
            // The nearest color, because paint programs do not always keep it exactly.
            int best = std::numeric_limits<int>::max();
            Glow glow = Glow::none;
            for (std::size_t kind = 1; kind < glowColors.size(); ++kind) {
                int off = 0;
                for (std::size_t d = 0; d < 3; ++d) off += (color[d] - glowColors[kind][d]) * (color[d] - glowColors[kind][d]);
                if (off < best) best = off, glow = static_cast<Glow>(kind);
            }
            skin.setGlow(static_cast<std::size_t>(y) * static_cast<std::size_t>(skin.width) + static_cast<std::size_t>(x), glow);
        }
    }
}

std::vector<Light> lightsOf(const Model& model, Vec3 offset) {
    std::vector<Light> lights;
    for (const auto& part : model.parts) {
        if (part.glowStrength <= 0) continue;
        Patches patches(part);
        if (glows(part.skin)) {
            const auto spots = spotsOf(part, detailOf(part));
            for (std::size_t i = 0; i < spots.size(); ++i) {
                if (part.skin->glowAt(i) == Glow::none || !spots[i].used || (!isCuboid(part) && gridOn(part, static_cast<std::size_t>(spots[i].face)))) continue;
                patches.add(*part.skin, i, spots[i].point, spots[i].normal);
            }
        }
        if (!isCuboid(part) && part.grids && glows(part.gridSkin)) addGrids(part, patches);
        for (Light light : patches.lights()) {
            light.position = minus(light.position, offset);
            lights.push_back(light);
        }
    }
    return lights;
}

} // namespace accursed