#include <algorithm>
#include <cmath>

#include "accursed/blocks/block_grid.hpp"
#include "accursed/world/geometry.hpp"

namespace accursed {

using namespace geometry;

namespace {

constexpr double closeEnough = 1e-3;

double areaOf(const std::vector<Vec3>& points) {
    Vec3 sum;
    for (std::size_t i = 0; i < points.size(); ++i) sum = plus(sum, cross(points[i], points[(i + 1) % points.size()]));
    return std::sqrt(dot(sum, sum)) / 2;
}

// Which side of the block all the points lie on, or -1.
int sideOf(const std::vector<Vec3>& points) {
    for (int side = 0; side < 6; ++side) {
        const int d = side / 2;
        const double edge = (side % 2 == 0 ? -0.5 : 0.5) + (d == 1 ? 0.5 : 0);
        if (std::all_of(points.begin(), points.end(), [&](const Vec3& p) { return std::abs(part(p, d) - edge) < closeEnough; })) return side;
    }
    return -1;
}

} // namespace

BlockPlace blockAt(const Vec3& position) {
    return {static_cast<int>(std::floor(position.x + 0.5)), static_cast<int>(std::floor(position.y)),
            static_cast<int>(std::floor(position.z + 0.5))};
}

BlockKind plainBlock(const std::string& name, const Color& color) { return {name, {{.position = {0, 0.5, 0}, .color = color}}}; }

BlockId BlockKinds::add(BlockKind kind) {
    Known known;
    std::array<double, 6> filled{};
    for (const auto& piece : kind.parts) {
        const Mesh& mesh = piece.mesh ? *piece.mesh : boxMesh();
        const Rotation turned = rotation(piece.turn);
        Vec3 low{1e9, 1e9, 1e9}, high{-1e9, -1e9, -1e9};
        std::vector<Vec3> points;
        for (const auto& p : mesh.points) {
            points.push_back(plus(piece.position, apply(turned, {p.x * piece.size.x, p.y * piece.size.y, p.z * piece.size.z})));
            for (int d = 0; d < 3; ++d) {
                part(low, d) = std::min(part(low, d), part(points.back(), d));
                part(high, d) = std::max(part(high, d), part(points.back(), d));
            }
        }
        for (const auto& corners : mesh.faces) {
            Face face{{}, piece.color, -1};
            for (const auto id : corners) face.points.push_back(points.at(id));
            face.side = sideOf(face.points);
            if (face.side >= 0) filled.at(static_cast<std::size_t>(face.side)) += areaOf(face.points);
            known.faces.push_back(std::move(face));
        }
        if (kind.solid && !points.empty()) known.boxes.push_back({times(plus(low, high), 0.5), minus(high, low)});
    }
    for (int side = 0; side < 6; ++side) {
        if (filled.at(static_cast<std::size_t>(side)) > 1 - closeEnough) known.covered |= 1 << side;
    }
    // A block that is full on every side is one solid box, however many parts it has.
    if (kind.solid && known.covered == 63) known.boxes = {{{0, 0.5, 0}, {1, 1, 1}}};
    known.kind = std::move(kind);
    kinds_.push_back(std::move(known));
    return static_cast<BlockId>(kinds_.size());
}

std::optional<BlockId> BlockKinds::find(const std::string& name) const {
    for (std::size_t i = 0; i < kinds_.size(); ++i) {
        if (kinds_[i].kind.name == name) return static_cast<BlockId>(i + 1);
    }
    return std::nullopt;
}

} // namespace accursed
