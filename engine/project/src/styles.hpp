// Made by AI
#pragma once

// Styles, such as bricks, stairs or a wall, that take the look of whatever material is put into them. A game
// says once what bricks are, and once what granite is, and everything that both make together follows from that.
//
//     [substance granite]                [style bricks]
//     group = rock                       takes = rock
//     block = granite                    block = *_bricks
//                                        title = * bricks
//                                        model = block/bricks

#include <array>
#include <map>
#include <memory>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "accursed/project/model.hpp"
#include "accursed/project/text_file.hpp"

namespace accursed {

// Takes every [substance] and [style] out, and puts in the [block], [item] and [recipe] of each two that go
// together. One with such a name that is there already stays as it is.
void useStyles(std::vector<Section>& sections);
// Makes the round block of each [block] with 'grown = round', which trees have of it when they grow by themselves.
void useGrown(std::vector<Section>& sections);

// How each block looks, for others that are made of it.
struct BlockLooks {
    // Of a style above a material. Materials with the same pixels in another color, such as the wood of a hundred trees, share them.
    using Skins = std::map<std::tuple<std::array<double, 12>, const Image*, const Image*>, std::pair<std::array<std::shared_ptr<const Image>, 2>, std::shared_ptr<const Image>>>;
    std::map<std::string, Model> models;
    std::shared_ptr<Skins> skins = std::make_shared<Skins>();
};
// The model of a style with the pixels of a material below its own, each at its place in the block.
[[nodiscard]] Model madeOf(Model style, const Model& material, BlockLooks::Skins& skins);

} // namespace accursed
