#include "accursed/blocks/block_grid.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

#include "accursed/world/geometry.hpp"

namespace accursed {

using namespace geometry;

namespace {

constexpr double shadeRange = 0.10; // blocks of one kind differ this much in brightness, so they can be told apart

int chunkIndex(int value) { return value >= 0 ? value / chunkSize : (value + 1) / chunkSize - 1; }
int inside(int value) { return value - chunkIndex(value) * chunkSize; }

std::size_t slot(int x, int y, int z) { return static_cast<std::size_t>((z * chunkSize + x) * chunkSize + y); }

float shadeOf(const BlockPlace& p) {
    std::uint32_t h = static_cast<std::uint32_t>(p.x) * 73856093u ^ static_cast<std::uint32_t>(p.y) * 19349663u ^
                      static_cast<std::uint32_t>(p.z) * 83492791u;
    h = (h ^ (h >> 13)) * 0x5BD1E995u;
    return static_cast<float>(1 - shadeRange * ((h >> 16) % 4) / 3);
}

} // namespace

BlockGrid::BlockGrid(std::shared_ptr<const BlockKinds> kinds, std::shared_ptr<const Landscape> landscape, bool flat)
    : kinds_(std::move(kinds)), landscape_(std::move(landscape)), flat_(flat), lowest_(landscape_->lowest()),
      highest_(landscape_->highest()) {}

BlockPlace BlockGrid::chunkOf(const BlockPlace& place) { return {chunkIndex(place.x), chunkIndex(place.y), chunkIndex(place.z)}; }

BlockGrid::Chunk& BlockGrid::chunk(const BlockPlace& at) const {
    const auto [found, isNew] = chunks_.try_emplace(at);
    Chunk& made = found->second;
    if (!isNew) return made;
    const int lowY = at.y * chunkSize;
    if (lowY >= landscape_->highest() || lowY + chunkSize <= landscape_->lowest()) return made;
    for (int z = 0; z < (flat_ ? 1 : chunkSize); ++z) {
        for (int x = 0; x < chunkSize; ++x) {
            const std::span<BlockId, chunkSize> column(&made.blocks[slot(x, 0, z)], chunkSize);
            landscape_->column(at.x * chunkSize + x, at.z * chunkSize + z, lowY, column);
        }
    }
    made.empty = std::all_of(made.blocks.begin(), made.blocks.end(), [](BlockId id) { return id == air; });
    return made;
}

BlockId BlockGrid::at(const BlockPlace& place) const {
    if ((flat_ && place.z != 0) || place.y < lowest_ || place.y >= highest_) return air;
    return chunk(chunkOf(place)).blocks[slot(inside(place.x), inside(place.y), inside(place.z))];
}

void BlockGrid::set(const BlockPlace& place, BlockId block) {
    if (flat_ && place.z != 0) return;
    Chunk& changed = chunk(chunkOf(place));
    changed.blocks[slot(inside(place.x), inside(place.y), inside(place.z))] = block;
    changed.changed = true;
    if (block == air) return;
    changed.empty = false;
    lowest_ = std::min(lowest_, place.y);
    highest_ = std::max(highest_, place.y + 1);
}

Vec3 BlockGrid::chunkMiddle(const BlockPlace& at) const {
    constexpr double half = (chunkSize - 1) / 2.0;
    return {at.x * chunkSize + half, at.y * chunkSize + chunkSize / 2.0, flat_ ? 0 : at.z * chunkSize + half};
}

int BlockGrid::hiddenSides(const Chunk& own, const BlockPlace& at, int x, int y, int z) const {
    int hidden = 0;
    for (int side = 0; side < 6; ++side) {
        const int way = side % 2 == 0 ? -1 : 1;
        const int nx = x + (side / 2 == 0 ? way : 0), ny = y + (side / 2 == 1 ? way : 0), nz = z + (side / 2 == 2 ? way : 0);
        const bool here = nx >= 0 && ny >= 0 && nz >= 0 && nx < chunkSize && ny < chunkSize && nz < chunkSize;
        const BlockId other = here ? own.blocks[slot(nx, ny, nz)]
                                   : this->at({at.x * chunkSize + nx, at.y * chunkSize + ny, at.z * chunkSize + nz});
        if (other != air && kinds_->covers(other, side ^ 1)) hidden |= 1 << side;
    }
    return hidden;
}

std::vector<Light> BlockGrid::chunkLights(const BlockPlace& at) const {
    std::vector<Light> lights;
    if (!kinds_->anyLight()) return lights;
    const Chunk& own = chunk(at);
    if (own.empty) return lights;
    const Vec3 middle = chunkMiddle(at);
    for (int z = 0; z < (flat_ ? 1 : chunkSize); ++z) {
        for (int x = 0; x < chunkSize; ++x) {
            for (int y = 0; y < chunkSize; ++y) {
                const BlockId id = own.blocks[slot(x, y, z)];
                if (id == air || !kinds_->kind(id).light || hiddenSides(own, at, x, y, z) == 63) continue;
                Light light = *kinds_->kind(id).light;
                const Vec3 inWorld{static_cast<double>(at.x * chunkSize + x), at.y * chunkSize + y + 0.5, static_cast<double>(at.z * chunkSize + z)};
                light.position = plus(light.position, minus(inWorld, middle));
                lights.push_back(light);
            }
        }
    }
    return lights;
}

std::shared_ptr<const Mesh> BlockGrid::chunkMesh(const BlockPlace& at, bool onlyFronts) const {
    const Chunk& own = chunk(at); // stays where it is, even if a neighbour is made
    if (own.empty) return nullptr;
    const Vec3 middle = chunkMiddle(at);
    Mesh mesh;
    for (int z = 0; z < (flat_ ? 1 : chunkSize); ++z) {
        for (int x = 0; x < chunkSize; ++x) {
            for (int y = 0; y < chunkSize; ++y) {
                const BlockId id = own.blocks[slot(x, y, z)];
                if (id == air) continue;
                const BlockPlace place{at.x * chunkSize + x, at.y * chunkSize + y, at.z * chunkSize + z};
                const int hidden = hiddenSides(own, at, x, y, z);
                if (hidden == 63) continue;
                for (const auto& face : kinds_->faces(id)) {
                    if (face.side >= 0 && (hidden >> face.side & 1) != 0) continue;
                    if (onlyFronts && !(cross(minus(face.points[1], face.points[0]), minus(face.points[2], face.points[0])).z < 0)) continue;
                    Mesh::Face corners;
                    for (const auto& point : face.points) {
                        corners.push_back(static_cast<std::uint32_t>(mesh.points.size()));
                        const Vec3 inWorld{place.x + point.x, place.y + point.y, place.z + point.z};
                        mesh.points.push_back(times(minus(inWorld, middle), 1.0 / chunkSize));
                    }
                    mesh.faces.push_back(std::move(corners));
                    const float shade = face.skin.empty() ? shadeOf(place) : 1; // a skin has its own shades
                    if (const auto& picture = kinds_->picture()) {
                        std::vector<PicturePoint> inSkin(face.points.size());
                        for (std::size_t i = 0; i < face.skin.size(); ++i) {
                            inSkin[i] = {face.skin[i].x / static_cast<float>(picture->width), face.skin[i].y / static_cast<float>(picture->height)};
                        }
                        mesh.facePicture.push_back(std::move(inSkin));
                    }
                    if (kinds_->anyLight()) mesh.faceGlows.push_back(kinds_->kind(id).light.has_value());
                    mesh.faceColors.push_back({face.color.red * shade, face.color.green * shade, face.color.blue * shade});
                }
            }
        }
    }
    return mesh.faces.empty() ? nullptr : std::make_shared<const Mesh>(std::move(mesh));
}

void BlockGrid::forget(const BlockPlace& near_, int further) {
    std::erase_if(chunks_, [&](const auto& entry) {
        const BlockPlace& p = entry.first;
        return !entry.second.changed &&
               std::max({std::abs(p.x - near_.x), std::abs(p.y - near_.y), std::abs(p.z - near_.z)}) > further;
    });
}

std::optional<BlockHit> firstBlock(const BlockGrid& grid, Vec3 from, Vec3 direction, double furthest) {
    // Moves from one block's edge to the next, so none can be skipped.
    from.x += 0.5; // now every block starts at a whole number
    from.z += 0.5;
    BlockPlace at{static_cast<int>(std::floor(from.x)), static_cast<int>(std::floor(from.y)), static_cast<int>(std::floor(from.z))};
    BlockPlace before = at;
    std::array<int*, 3> index{&at.x, &at.y, &at.z};
    std::array<double, 3> next{}, step{};
    for (int d = 0; d < 3; ++d) {
        const auto i = static_cast<std::size_t>(d);
        const double speed = part(direction, d);
        constexpr double never = std::numeric_limits<double>::infinity();
        step[i] = speed == 0 ? never : 1 / std::abs(speed);
        const double whole = std::floor(part(from, d));
        next[i] = speed == 0 ? never : (speed > 0 ? whole + 1 - part(from, d) : part(from, d) - whole) * step[i];
    }
    for (double distance = 0; distance <= furthest;) {
        if (grid.at(at) != air) return BlockHit{at, before};
        before = at;
        const auto d = static_cast<std::size_t>(std::min_element(next.begin(), next.end()) - next.begin());
        distance = next[d];
        next[d] += step[d];
        *index[d] += part(direction, static_cast<int>(d)) > 0 ? 1 : -1;
    }
    return std::nullopt;
}

} // namespace accursed
