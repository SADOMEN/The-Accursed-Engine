// Made by AI
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numeric>
#include <vector>

#include "accursed/rendering/backend.hpp"
#include "accursed/rendering/mesh.hpp"

namespace accursed {

// Sides that one can see through only mix right with what is behind them when that was drawn before. This puts the faces of
// one shape in that order, the furthest first, for where the eye is.
class DrawOrder {
public:
    // Both backends draw a face of n corners as n - 2 triangles, one face after the other.
    explicit DrawOrder(const Mesh& mesh) {
        std::uint32_t corner = 0;
        for (const auto& face : mesh.faces) {
            Vec3 middle;
            for (const auto point : face) middle = geometry::plus(middle, geometry::times(mesh.points.at(point), 1.0 / static_cast<double>(face.size())));
            const auto corners = static_cast<std::uint32_t>(face.size() < 3 ? 0 : (face.size() - 2) * 3);
            faces_.push_back({middle, corner, corners});
            corner += corners;
        }
        for (const auto& point : mesh.points) {
            low_ = {std::min(low_.x, point.x), std::min(low_.y, point.y), std::min(low_.z, point.z)};
            high_ = {std::max(high_.x, point.x), std::max(high_.y, point.y), std::max(high_.z, point.z)};
        }
        corners_.reserve(corner);
    }

    // place is where the shape is, measured from the eye. False when the order is still the same.
    bool look(const Matrix& place) {
        Vec3 eye = eyeIn(place);
        // Further away the order is the same as right next to the shape.
        const auto near_ = [](double at, double low, double high) { return std::clamp(at, low - apart, high + apart); };
        eye = {near_(eye.x, low_.x, high_.x), near_(eye.y, low_.y, high_.y), near_(eye.z, low_.z, high_.z)};
        if (!corners_.empty() && steps(eye, seen_) < apart) return false;
        seen_ = eye;
        // Counted along x, y and z, not straight, which is right for everything that is made of blocks.
        order_.clear();
        for (std::size_t i = 0; i < faces_.size(); ++i) order_.emplace_back(-steps(faces_[i].middle, eye), i);
        std::sort(order_.begin(), order_.end());
        corners_.clear();
        for (const auto& [distance, i] : order_) {
            for (std::uint32_t c = 0; c < faces_[i].corners; ++c) corners_.push_back(faces_[i].first + c);
        }
        return true;
    }
    [[nodiscard]] const std::vector<std::uint32_t>& corners() const { return corners_; }

private:
    static constexpr double apart = 1.0 / 32; // of the shape: half a block for a chunk of blocks
    struct Face {
        Vec3 middle;
        std::uint32_t first = 0, corners = 0;
    };
    static double steps(const Vec3& a, const Vec3& b) { return std::abs(a.x - b.x) + std::abs(a.y - b.y) + std::abs(a.z - b.z); }
    // Where the eye is for the shape itself, before it was stretched, turned and moved.
    static Vec3 eyeIn(const Matrix& m) {
        const Vec3 x{m[0], m[4], m[8]}, y{m[1], m[5], m[9]}, z{m[2], m[6], m[10]}, eye{-m[3], -m[7], -m[11]};
        const double all = geometry::dot(x, geometry::cross(y, z));
        if (std::abs(all) < 1e-12) return {};
        return geometry::times({geometry::dot(eye, geometry::cross(y, z)), geometry::dot(x, geometry::cross(eye, z)), geometry::dot(x, geometry::cross(y, eye))}, 1 / all);
    }

    std::vector<Face> faces_;
    std::vector<std::pair<double, std::size_t>> order_;
    std::vector<std::uint32_t> corners_;
    Vec3 low_{1e9, 1e9, 1e9}, high_{-1e9, -1e9, -1e9}, seen_;
};

} // namespace accursed
