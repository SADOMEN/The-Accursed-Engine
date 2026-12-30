// Made by AI
#pragma once

#include <memory>
#include <string>

#include "accursed/kernel/module.hpp"
#include "accursed/rendering/backend.hpp"

namespace accursed {

// The "map" contract: a picture of the world from above. Each pixel is the average color of the highest block there.
// Only shows where the player was. Games use [map] and [landmark].
class WorldMap {
public:
    virtual ~WorldMap() = default;
    // Whether the player was near enough to a place to have it on the map.
    [[nodiscard]] virtual bool isKnown(int x, int z) const = 0;
    // The average color of the highest block there, before any light and shadow. Black where the map is empty.
    [[nodiscard]] virtual Color colorAt(int x, int z) const = 0;
    // A square around a place, so many blocks and so many pixels wide. North, which is +z, is at the top.
    [[nodiscard]] virtual Image picture(int x, int z, int across, int pixels) const = 0;
    // Opens the map around the player.
    virtual void open() = 0;
};

[[nodiscard]] std::unique_ptr<Module> makeWorldMap();

} // namespace accursed
