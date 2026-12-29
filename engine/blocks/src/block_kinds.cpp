// Made by AI
#include <algorithm>
#include <cmath>
#include <stdexcept>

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

BlockKind turned(BlockKind kind, BlockTurn turn) {
    const Rotation& way = rotationOf(turn);
    for (auto& piece : kind.parts) {
        piece.position = turned(piece.position, turn);
        piece.turn = turnOf(combine(way, rotation(piece.turn)));
    }
    const auto turnLight = [&](Light& light, const Vec3& middle) {
        light.position = minus(turned(plus(light.position, middle), turn), middle);
        if (light.towards) light.towards = apply(way, *light.towards);
    };
    if (kind.light) turnLight(*kind.light, {0, 0.5, 0});
    for (auto& light : kind.glow) turnLight(light, {});
    return kind;
}

PicturePoint BlockKinds::place(const Image& skin) {
    constexpr int usualWidth = 768, largest = 8192;
    const auto up = [](int value, int step) { return (value + step - 1) / step * step; };
    // Starts on a whole square, so its squares line up with the others.
    int x = up(rowX_, skin.square);
    if (x > 0 && x + skin.width > usualWidth) {
        x = 0;
        rowY_ += rowHeight_;
        rowHeight_ = 0;
    }
    const int y = up(rowY_, skin.square);
    rowX_ = x + skin.width;
    rowHeight_ = std::max(rowHeight_, y - rowY_ + skin.height);

    Image larger;
    larger.square = picture_ ? std::min(picture_->square, skin.square) : skin.square;
    const int step = std::max(picture_ ? picture_->square : 1, skin.square);
    larger.width = up(std::max({picture_ ? picture_->width : 0, x + skin.width}), step);
    larger.height = up(std::max({picture_ ? picture_->height : 0, y + skin.height}), step);
    if (larger.width > largest || larger.height > largest) throw std::runtime_error("The skins of all blocks together are too large");
    larger.pixels.resize(static_cast<std::size_t>(larger.width) * static_cast<std::size_t>(larger.height) * 4);
    const auto copy = [&](const Image& from, int toX, int toY) {
        for (int line = 0; line < from.height; ++line) {
            for (int across = 0; across < from.width; ++across) {
                larger.take(static_cast<std::size_t>(toY + line) * static_cast<std::size_t>(larger.width) + static_cast<std::size_t>(toX + across),
                            from, static_cast<std::size_t>(line) * static_cast<std::size_t>(from.width) + static_cast<std::size_t>(across));
            }
        }
    };
    if (picture_) copy(*picture_, 0, 0);
    copy(skin, x, y);
    picture_ = std::make_shared<const Image>(std::move(larger));
    return {static_cast<float>(x), static_cast<float>(y)};
}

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
        const bool skinned = piece.skin && !mesh.facePicture.empty();
        PicturePoint start;
        if (skinned) {
            const auto known_ = std::find_if(placed_.begin(), placed_.end(), [&](const auto& entry) { return entry.first.lock() == piece.skin; });
            if (known_ != placed_.end()) start = known_->second;
            else placed_.emplace_back(piece.skin, start = place(*piece.skin));
        }
        for (std::size_t f = 0; f < mesh.faces.size(); ++f) {
            const auto& corners = mesh.faces[f];
            Face face{{}, piece.color, {}, {}, -1};
            if (!mesh.cornerNormals.empty()) {
                for (const auto& n : mesh.cornerNormals.at(f)) face.normals.push_back(unit(apply(turned, {n.x / piece.size.x, n.y / piece.size.y, n.z / piece.size.z})));
            }
            if (skinned) {
                for (const auto& at : mesh.facePicture.at(f)) {
                    face.skin.push_back({start.x + at.x * static_cast<float>(piece.skin->width), start.y + at.y * static_cast<float>(piece.skin->height)});
                }
            }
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
    anyLight_ = anyLight_ || kind.light || !kind.glow.empty();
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
