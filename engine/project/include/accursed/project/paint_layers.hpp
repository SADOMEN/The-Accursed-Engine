// Made by AI
#pragma once

// Layers of paint on a part, like clear sheets on top of each other. The first
// one is at the bottom. A part without any layers just has its skin, as if
// that were the only layer. With layers, its skin and its grids are what can be
// seen of all of them together, so nothing that draws a model has to know about layers.

#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "accursed/project/model.hpp"

namespace accursed {

constexpr std::size_t mostPaintLayers = 16; // on one part

// At least 1, because a part without layers counts as one.
[[nodiscard]] std::size_t layerCount(const ModelPart& part);
// What a layer is, also when the part has no layers.
[[nodiscard]] PaintLayer layerOf(const ModelPart& part, std::size_t layer);
// Replaces it, and works out again what can be seen.
void setLayer(ModelPart& part, std::size_t layer, PaintLayer changed);
// Puts a clear one above a layer. The part then has layers, if it did not yet.
void addLayer(ModelPart& part, std::size_t above, const std::string& name = "");
void copyLayer(ModelPart& part, std::size_t layer);
void removeLayer(ModelPart& part, std::size_t layer); // one always stays
void moveLayer(ModelPart& part, std::size_t from, std::size_t to);
void mergeDown(ModelPart& part, std::size_t layer); // into the one below it

// Works out the skin and the grids from the layers again. Does nothing without layers.
void flatten(ModelPart& part);

// When the skin was changed in another program, those pixels get a layer of their own on top.
void keepPaint(ModelPart& part, const std::shared_ptr<const Image>& skin, const std::shared_ptr<const Image>& gridSkin);

// Changes a part whose paint has to come along, such as one that gets another shape: change is
// done once for each layer, with a part that has only the paint of that layer.
[[nodiscard]] ModelPart eachLayer(const ModelPart& part, const std::function<ModelPart(ModelPart)>& change);

} // namespace accursed
