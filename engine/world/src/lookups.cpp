// Made by AI
#include "lookups.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <unordered_map>

namespace accursed {

namespace {

double distanceSquared(const Vec3& a, const Vec3& b) {
    const double x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
    return x * x + y * y + z * z;
}

struct Item {
    ObjectId id;
    Vec3 position;
};

struct CellHash {
    std::size_t operator()(const RegionId& cell) const {
        std::uint64_t hash = 0;
        for (const auto part : {cell.x, cell.y, cell.z}) {
            hash = (hash ^ static_cast<std::uint64_t>(part)) * 0x9E3779B97F4A7C15ull;
            hash ^= hash >> 32;
        }
        return static_cast<std::size_t>(hash);
    }
};

class GridLookup final : public Lookup {
public:
    GridLookup(double cellSize, bool levels) : cellSize_(cellSize), levels_(levels) {}

    void insert(ObjectId id, Vec3 position) override {
        remove(id);
        positions_[id] = position;
        cells_[cellAt(position)].push_back({id, position});
    }

    void remove(ObjectId id) override {
        const auto found = positions_.find(id);
        if (found == positions_.end()) return;
        const auto cell = cells_.find(cellAt(found->second));
        std::erase_if(cell->second, [&](const Item& item) { return item.id == id; });
        if (cell->second.empty()) cells_.erase(cell);
        positions_.erase(found);
    }

    std::vector<ObjectId> nearby(Vec3 position, double radius) const override {
        std::vector<ObjectId> result;
        const auto collect = [&](const std::vector<Item>& items) {
            for (const auto& item : items) {
                if (distanceSquared(item.position, position) <= radius * radius) result.push_back(item.id);
            }
        };
        // A wide search can cover far more cells than are in use, so then only visit those in use.
        const double across = 2 * radius / cellSize_ + 2;
        const double deep = levels_ ? 2 * radius + 2 : 1;
        if (across * across * deep > static_cast<double>(cells_.size())) {
            for (const auto& [cell, items] : cells_) collect(items);
            return result;
        }
        const RegionId low = cellAt({position.x - radius, position.y - radius, position.z - radius});
        const RegionId high = cellAt({position.x + radius, position.y + radius, position.z + radius});
        for (auto x = low.x; x <= high.x; ++x) {
            for (auto y = low.y; y <= high.y; ++y) {
                for (auto z = low.z; z <= high.z; ++z) {
                    if (const auto cell = cells_.find({x, y, z}); cell != cells_.end()) collect(cell->second);
                }
            }
        }
        return result;
    }

private:
    RegionId cellAt(const Vec3& position) const {
        return {static_cast<std::int64_t>(std::floor(position.x / cellSize_)),
                static_cast<std::int64_t>(std::floor(position.y / cellSize_)),
                levels_ ? static_cast<std::int64_t>(std::floor(position.z)) : 0};
    }

    double cellSize_;
    bool levels_;
    std::unordered_map<ObjectId, Vec3> positions_;
    std::unordered_map<RegionId, std::vector<Item>, CellHash> cells_;
};

class TreeLookup final : public Lookup {
public:
    void insert(ObjectId id, Vec3 position) override {
        remove(id);
        while (!root_->holds(position)) grow(position);
        positions_[id] = position;
        root_->insert({id, position});
    }

    void remove(ObjectId id) override {
        const auto found = positions_.find(id);
        if (found == positions_.end()) return;
        root_->remove(id, found->second);
        positions_.erase(found);
    }

    std::vector<ObjectId> nearby(Vec3 position, double radius) const override {
        std::vector<ObjectId> result;
        root_->nearby(position, radius, result);
        return result;
    }

private:
    struct Box {
        static constexpr std::size_t fullAt = 8;
        static constexpr double smallest = 0.5;

        Vec3 centre;
        double half;
        std::vector<Item> items; // only used while the box has no children
        std::array<std::unique_ptr<Box>, 8> children;
        bool split = false;

        Box(Vec3 middle, double halfSize) : centre(middle), half(halfSize) {}

        bool holds(const Vec3& p) const {
            return p.x >= centre.x - half && p.x < centre.x + half && p.y >= centre.y - half &&
                   p.y < centre.y + half && p.z >= centre.z - half && p.z < centre.z + half;
        }

        std::size_t childIndex(const Vec3& p) const {
            return (p.x >= centre.x ? 1u : 0u) + (p.y >= centre.y ? 2u : 0u) + (p.z >= centre.z ? 4u : 0u);
        }

        Box& childFor(const Vec3& p) {
            const std::size_t index = childIndex(p);
            if (!children.at(index)) {
                const double step = half / 2;
                const Vec3 middle{centre.x + (index & 1 ? step : -step), centre.y + (index & 2 ? step : -step),
                                  centre.z + (index & 4 ? step : -step)};
                children.at(index) = std::make_unique<Box>(middle, step);
            }
            return *children.at(index);
        }

        void insert(const Item& item) {
            if (split) {
                childFor(item.position).insert(item);
                return;
            }
            items.push_back(item);
            if (items.size() <= fullAt || half <= smallest) return;
            split = true;
            const auto moving = std::move(items);
            items.clear();
            for (const auto& moved : moving) childFor(moved.position).insert(moved);
        }

        void remove(ObjectId id, const Vec3& position) {
            if (!split) {
                std::erase_if(items, [&](const Item& item) { return item.id == id; });
                return;
            }
            auto& child = children.at(childIndex(position));
            child->remove(id, position);
            if (!child->split && child->items.empty()) child.reset();
            if (std::none_of(children.begin(), children.end(), [](const auto& box) { return box != nullptr; })) {
                split = false;
            }
        }

        void nearby(const Vec3& position, double radius, std::vector<ObjectId>& result) const {
            const auto gap = [&](double value, double middle) {
                return std::max(std::abs(value - middle) - half, 0.0);
            };
            const Vec3 outside{gap(position.x, centre.x), gap(position.y, centre.y), gap(position.z, centre.z)};
            if (distanceSquared(outside, {}) > radius * radius) return;
            for (const auto& item : items) {
                if (distanceSquared(item.position, position) <= radius * radius) result.push_back(item.id);
            }
            for (const auto& child : children) {
                if (child) child->nearby(position, radius, result);
            }
        }
    };

    // Doubles the tree towards the position. The old root becomes one of the new root's children.
    void grow(const Vec3& towards) {
        const Vec3 old = root_->centre;
        const double half = root_->half;
        const Vec3 middle{old.x + (towards.x >= old.x ? half : -half), old.y + (towards.y >= old.y ? half : -half),
                          old.z + (towards.z >= old.z ? half : -half)};
        auto bigger = std::make_unique<Box>(middle, half * 2);
        if (root_->split || !root_->items.empty()) {
            bigger->split = true;
            bigger->children.at(bigger->childIndex(old)) = std::move(root_);
        }
        root_ = std::move(bigger);
    }

    std::unique_ptr<Box> root_ = std::make_unique<Box>(Vec3{}, 64.0);
    std::unordered_map<ObjectId, Vec3> positions_;
};

} // namespace

std::unique_ptr<Lookup> makeGridLookup(double cellSize, bool levels) {
    return std::make_unique<GridLookup>(cellSize, levels);
}

std::unique_ptr<Lookup> makeTreeLookup() { return std::make_unique<TreeLookup>(); }

} // namespace accursed
