// Made by AI
#include "accursed/project/paint_layers.hpp"

#include <algorithm>
#include <cmath>

namespace accursed {

namespace {

using Picture = std::shared_ptr<const Image>;

Picture clearLike(const Image& image) {
    Image clear{image.width, image.height, std::vector<std::uint8_t>(image.pixels.size()), image.square, image.smooth};
    return std::make_shared<const Image>(std::move(clear));
}

// Lays one picture over another. Both have the same size.
void layOver(Image& under, const Image& over, double strength) {
    for (std::size_t i = 0; i < under.pixels.size() / 4; ++i) {
        const auto* from = &over.pixels[i * 4];
        if (from[3] == 0) continue;
        auto* to = &under.pixels[i * 4];
        const double share = from[3] / 255.0 * strength, left = to[3] / 255.0 * (1 - share), after = share + left;
        if (after <= 0) continue;
        for (std::size_t d = 0; d < 3; ++d) to[d] = static_cast<std::uint8_t>(std::lround((from[d] * share + to[d] * left) / after));
        to[3] = static_cast<std::uint8_t>(std::lround(after * 255));
        // A pixel glows or it does not, and has one material, so thin paint lets those under it through.
        if (over.glowAt(i) != Glow::none) under.setGlow(i, over.glowAt(i));
        else if (share >= 0.5) under.setGlow(i, Glow::none);
        if (share >= 0.5 || over.surfaceAt(i) != Surface{}) under.setSurface(i, over.surfaceAt(i));
    }
}

Picture together(const std::vector<PaintLayer>& layers, std::shared_ptr<const Image> PaintLayer::*which) {
    Picture any, only;
    std::size_t seen = 0;
    for (const auto& layer : layers) {
        const Picture& picture = layer.*which;
        if (!picture) continue;
        any = picture;
        if (layer.shown && layer.strength > 0) ++seen, only = layer.strength == 1 ? picture : nullptr;
    }
    if (!any) return nullptr;
    if (seen == 1 && only) return only; // no need for another copy of it
    Image result = *clearLike(*any);
    for (const auto& layer : layers) {
        if (layer.shown && layer.*which) layOver(result, *(layer.*which), layer.strength);
    }
    return std::make_shared<const Image>(std::move(result));
}

void giveLayers(ModelPart& part) {
    if (part.layers.empty()) part.layers.push_back(layerOf(part, 0));
}

std::string freeName(const ModelPart& part, const std::string& wanted) {
    const auto taken = [&](const std::string& name) {
        return std::any_of(part.layers.begin(), part.layers.end(), [&](const PaintLayer& layer) { return layer.name == name; });
    };
    if (!wanted.empty() && !taken(wanted)) return wanted;
    const std::string start = wanted.empty() ? "Layer" : wanted;
    std::size_t number = wanted.empty() ? part.layers.size() + 1 : 2;
    while (taken(start + " " + std::to_string(number))) ++number;
    return start + " " + std::to_string(number);
}

} // namespace

std::size_t layerCount(const ModelPart& part) { return std::max<std::size_t>(part.layers.size(), 1); }

PaintLayer layerOf(const ModelPart& part, std::size_t layer) {
    if (part.layers.empty()) return {.name = "Layer 1", .skin = part.skin, .gridSkin = part.gridSkin};
    PaintLayer result = part.layers.at(layer);
    if (!result.skin && part.skin) result.skin = clearLike(*part.skin);
    if (!result.gridSkin && part.gridSkin) result.gridSkin = clearLike(*part.gridSkin);
    return result;
}

void setLayer(ModelPart& part, std::size_t layer, PaintLayer changed) {
    changed.strength = std::clamp(changed.strength, 0.0, 1.0);
    const bool plain = changed.shown && changed.strength == 1 && changed.name == "Layer 1";
    if (part.layers.empty() && plain) {
        part.skin = std::move(changed.skin);
        part.gridSkin = std::move(changed.gridSkin);
        return;
    }
    giveLayers(part);
    PaintLayer& old = part.layers.at(layer);
    const bool look = old.shown != changed.shown || old.strength != changed.strength, skin = old.skin != changed.skin, grids = old.gridSkin != changed.gridSkin;
    old = std::move(changed);
    if (look || skin) part.skin = together(part.layers, &PaintLayer::skin);
    if (look || grids) part.gridSkin = together(part.layers, &PaintLayer::gridSkin);
}

void addLayer(ModelPart& part, std::size_t above, const std::string& name) {
    giveLayers(part);
    if (part.layers.size() >= mostPaintLayers) return;
    const auto at = static_cast<std::ptrdiff_t>(std::min(above + 1, part.layers.size()));
    PaintLayer layer{.name = freeName(part, name)};
    part.layers.insert(part.layers.begin() + at, std::move(layer));
}

void copyLayer(ModelPart& part, std::size_t layer) {
    giveLayers(part);
    if (part.layers.size() >= mostPaintLayers) return;
    PaintLayer copy = part.layers.at(layer);
    copy.name = freeName(part, copy.name);
    part.layers.insert(part.layers.begin() + static_cast<std::ptrdiff_t>(layer) + 1, std::move(copy));
    flatten(part);
}

void removeLayer(ModelPart& part, std::size_t layer) {
    if (part.layers.size() < 2 || layer >= part.layers.size()) return;
    // The others may all be clear, and the skin still has its number of pixels.
    PaintLayer& next = part.layers[layer == 0 ? 1 : 0];
    if (part.skin && !next.skin) next.skin = clearLike(*part.skin);
    if (part.gridSkin && !next.gridSkin) next.gridSkin = clearLike(*part.gridSkin);
    part.layers.erase(part.layers.begin() + static_cast<std::ptrdiff_t>(layer));
    flatten(part);
}

void moveLayer(ModelPart& part, std::size_t from, std::size_t to) {
    if (from >= part.layers.size() || to >= part.layers.size() || from == to) return;
    PaintLayer moved = std::move(part.layers[from]);
    part.layers.erase(part.layers.begin() + static_cast<std::ptrdiff_t>(from));
    part.layers.insert(part.layers.begin() + static_cast<std::ptrdiff_t>(to), std::move(moved));
    flatten(part);
}

void mergeDown(ModelPart& part, std::size_t layer) {
    if (layer == 0 || layer >= part.layers.size()) return;
    const std::vector<PaintLayer> two{part.layers[layer - 1], part.layers[layer]};
    PaintLayer& below = part.layers[layer - 1];
    below.skin = together(two, &PaintLayer::skin);
    below.gridSkin = together(two, &PaintLayer::gridSkin);
    below.shown = two[0].shown || two[1].shown;
    below.strength = 1; // it is in the paint now
    part.layers.erase(part.layers.begin() + static_cast<std::ptrdiff_t>(layer));
    flatten(part);
}

void flatten(ModelPart& part) {
    if (part.layers.empty()) return;
    part.skin = together(part.layers, &PaintLayer::skin);
    part.gridSkin = together(part.layers, &PaintLayer::gridSkin);
}

void keepPaint(ModelPart& part, const std::shared_ptr<const Image>& skin, const std::shared_ptr<const Image>& gridSkin) {
    if (part.layers.empty()) return;
    PaintLayer extra;
    const auto compare = [](const Picture& now, const Picture& wanted, Picture& kept) {
        if (!now || !wanted || now->pixels.size() != wanted->pixels.size()) return;
        std::shared_ptr<Image> changed;
        for (std::size_t i = 0; i < now->pixels.size() / 4; ++i) {
            if (std::equal(&now->pixels[i * 4], &now->pixels[i * 4] + 4, &wanted->pixels[i * 4]) && now->glowAt(i) == wanted->glowAt(i) && now->surfaceAt(i) == wanted->surfaceAt(i)) continue;
            if (!changed) changed = std::make_shared<Image>(*clearLike(*now));
            changed->take(i, *wanted, i);
        }
        kept = std::move(changed);
    };
    compare(part.skin, skin, extra.skin);
    compare(part.gridSkin, gridSkin, extra.gridSkin);
    if (!extra.skin && !extra.gridSkin) return;
    extra.name = freeName(part, "Changed outside");
    part.layers.push_back(std::move(extra));
    flatten(part);
}

ModelPart eachLayer(const ModelPart& part, const std::function<ModelPart(ModelPart)>& change) {
    if (part.layers.empty()) return change(part);
    ModelPart result;
    std::vector<PaintLayer> layers;
    for (std::size_t i = 0; i < part.layers.size(); ++i) {
        PaintLayer layer = layerOf(part, i);
        ModelPart one = part;
        one.layers.clear();
        one.skin = std::move(layer.skin);
        one.gridSkin = std::move(layer.gridSkin);
        one = change(std::move(one));
        layer.skin = one.skin;
        layer.gridSkin = one.gridSkin;
        layers.push_back(std::move(layer));
        if (i == 0) result = std::move(one);
    }
    result.layers = std::move(layers);
    flatten(result);
    return result;
}

} // namespace accursed
