// Made by AI
#include "accursed/editor/soft_paint.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <set>

#include "accursed/editor/mesh_tools.hpp"
#include "accursed/world/geometry.hpp"

namespace accursed {

using namespace geometry;

namespace {

constexpr int across = SoftPaint::across;
constexpr std::size_t enoughFaces = 500; // to see the paint on

auto& valuesOf(SoftPaint& paint, SoftBrush::What what) { return what == SoftBrush::What::softness ? paint.softness : paint.jiggle; }

} // namespace

SoftPaint softPaintOf(const Substance& substance) {
    if (substance.paint) return *substance.paint;
    SoftPaint paint;
    paint.softness.fill(static_cast<float>(substance.softness));
    paint.jiggle.fill(static_cast<float>(substance.wobble));
    return paint;
}

std::shared_ptr<const SoftPaint> filled(const Substance& substance, const SoftBrush& brush) {
    auto paint = std::make_shared<SoftPaint>(softPaintOf(substance));
    valuesOf(*paint, brush.what).fill(static_cast<float>(std::clamp(brush.value, 0.0, 100.0)));
    return paint;
}

std::shared_ptr<const SoftPaint> brushed(const ModelPart& part, const SoftBrush& brush, const std::vector<SoftDab>& dabs) {
    auto paint = std::make_shared<SoftPaint>(softPaintOf(part.substance));
    auto& values = valuesOf(*paint, brush.what);
    const Rotation way = rotation(part.turn);
    const Vec3 apart = times(part.size, 1.0 / (across - 1));
    const double share = std::clamp(brush.strength, 0.0, 100.0) / 100;
    // How much of the brush each value gets. Two touches in one place are not more than one.
    std::array<double, SoftPaint::count> amount{};
    for (const auto& dab : dabs) {
        const Vec3 at = undo(way, minus(dab.at, part.position));
        // A brush that is smaller than the distance between the values would fall between them.
        const Vec3 reach{std::max(dab.radius, apart.x), std::max(dab.radius, apart.y), std::max(dab.radius, apart.z)};
        for (int z = 0; z < across; ++z) {
            for (int y = 0; y < across; ++y) {
                for (int x = 0; x < across; ++x) {
                    const Vec3 off{(x * apart.x - part.size.x / 2 - at.x) / reach.x, (y * apart.y - part.size.y / 2 - at.y) / reach.y, (z * apart.z - part.size.z / 2 - at.z) / reach.z};
                    const double left = 1 - dot(off, off);
                    if (left <= 0) continue;
                    double& most = amount[SoftPaint::number(x, y, z)];
                    most = std::max(most, std::min(left * 1.5, 1.0) * share); // all of it in the middle, and nothing at the edge
                }
            }
        }
    }
    const auto before = values;
    for (int z = 0; z < across; ++z) {
        for (int y = 0; y < across; ++y) {
            for (int x = 0; x < across; ++x) {
                const auto i = SoftPaint::number(x, y, z);
                if (amount[i] <= 0) continue;
                double wanted = std::clamp(brush.value, 0.0, 100.0);
                if (brush.smooth) {
                    double sum = 0;
                    int count = 0;
                    for (const auto& [dx, dy, dz] : {std::array{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}}) {
                        const int nx = x + dx, ny = y + dy, nz = z + dz;
                        if (std::min({nx, ny, nz}) < 0 || std::max({nx, ny, nz}) >= across) continue;
                        sum += before[SoftPaint::number(nx, ny, nz)];
                        ++count;
                    }
                    wanted = sum / count;
                }
                const double now = values[i] + (wanted - values[i]) * amount[i];
                values[i] = static_cast<float>(std::abs(now - wanted) < 0.5 ? wanted : now); // or it would never quite get there
            }
        }
    }
    return paint;
}

Color softColor(double value) {
    constexpr std::array<Color, 5> colors{{{0.15f, 0.25f, 0.85f}, {0.1f, 0.65f, 0.75f}, {0.2f, 0.75f, 0.25f}, {0.95f, 0.8f, 0.15f}, {0.9f, 0.15f, 0.1f}}};
    const double along = std::clamp(value, 0.0, 100.0) / 100 * (colors.size() - 1);
    const auto i = std::min(static_cast<std::size_t>(along), colors.size() - 2);
    const auto share = static_cast<float>(along - static_cast<double>(i));
    const auto mix = [&](float a, float b) { return a + (b - a) * share; };
    return {mix(colors[i].red, colors[i + 1].red), mix(colors[i].green, colors[i + 1].green), mix(colors[i].blue, colors[i + 1].blue)};
}

LookPart softLook(const ModelPart& part, SoftBrush::What what) {
    LookPart look{.position = part.position, .turn = part.turn, .size = part.size, .color = {1, 1, 1}, .mesh = part.mesh};
    const Substance& substance = part.substance;
    if (!substance.paint) {
        look.color = softColor(what == SoftBrush::What::softness ? substance.softness : substance.wobble);
        return look;
    }
    Mesh mesh = part.mesh ? *part.mesh : boxMesh();
    while (mesh.faces.size() < enoughFaces) {
        std::set<FaceId> all;
        for (FaceId f = 0; f < mesh.faces.size(); ++f) all.insert(f);
        mesh = subdivide(mesh, all).mesh;
    }
    const auto& values = what == SoftBrush::What::softness ? substance.paint->softness : substance.paint->jiggle;
    mesh.faceColors.clear();
    for (const auto& face : mesh.faces) {
        Vec3 middle;
        for (const auto p : face) middle = plus(middle, times(mesh.points[p], 1.0 / static_cast<double>(face.size())));
        mesh.faceColors.push_back(softColor(SoftPaint::at(values, middle)));
    }
    mesh.faceGlows.clear();
    mesh.facePicture.clear();
    mesh.cornerNormals.clear();
    look.mesh = std::make_shared<const Mesh>(std::move(mesh));
    return look;
}

} // namespace accursed
