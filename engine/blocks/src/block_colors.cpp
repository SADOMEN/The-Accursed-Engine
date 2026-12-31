// Made by AI
#include "accursed/blocks/block_grid.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace accursed {

namespace {

void addTo(std::array<double, 3>& sum, double& weight, const BlockKinds::Face& face, const Image* skins) {
    const std::array<double, 3> plain{face.color.red, face.color.green, face.color.blue};
    if (face.skin.empty() || !skins) {
        for (std::size_t i = 0; i < 3; ++i) sum[i] += plain[i];
        weight += 1;
        return;
    }
    float left = 1e9f, top = 1e9f, right = -1e9f, bottom = -1e9f;
    for (const auto& at : face.skin) {
        left = std::min(left, at.x);
        right = std::max(right, at.x);
        top = std::min(top, at.y);
        bottom = std::max(bottom, at.y);
    }
    const int x0 = std::clamp(static_cast<int>(std::floor(left)), 0, skins->width - 1), x1 = std::clamp(static_cast<int>(std::ceil(right)), x0 + 1, skins->width);
    const int y0 = std::clamp(static_cast<int>(std::floor(top)), 0, skins->height - 1), y1 = std::clamp(static_cast<int>(std::ceil(bottom)), y0 + 1, skins->height);
    std::array<double, 3> own{};
    double all = 0;
    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            const std::uint8_t* pixel = &skins->pixels[(static_cast<std::size_t>(y) * static_cast<std::size_t>(skins->width) + static_cast<std::size_t>(x)) * 4];
            const double covers = pixel[3] / 255.0;
            for (std::size_t i = 0; i < 3; ++i) own[i] += covers * pixel[i] / 255.0 + (1 - covers) * plain[i];
            all += 1;
        }
    }
    for (std::size_t i = 0; i < 3; ++i) sum[i] += own[i] / all;
    weight += 1;
}

} // namespace

Color colorFromAbove(const BlockKinds& kinds, BlockId id) {
    std::array<double, 3> sum{};
    double weight = 0;
    for (const bool any : {false, true}) {
        if (weight > 0) break;
        for (const auto& face : kinds.faces(id)) {
            if (any || face.side == 3) addTo(sum, weight, face, kinds.picture().get());
        }
    }
    if (weight <= 0) return {0, 0, 0};
    return {static_cast<float>(sum[0] / weight), static_cast<float>(sum[1] / weight), static_cast<float>(sum[2] / weight)};
}

} // namespace accursed
