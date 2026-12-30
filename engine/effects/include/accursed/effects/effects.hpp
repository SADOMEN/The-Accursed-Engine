// Made by AI
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "accursed/kernel/module.hpp"
#include "accursed/rendering/rendering.hpp"

namespace accursed {

// Small bits that fly around for a moment, such as sparks, smoke or rain. One [effect] in a file.
struct EffectKind {
    std::string name;
    int count = 20;        // how many appear at once, for a burst
    double each = 0;       // how many appear each second, for an effect that goes on
    double life = 1;       // seconds
    double speed = 3;      // meters per second
    Vec3 direction{0, 1, 0};
    double spread = 60;    // degrees around that direction. 360 is every way
    double gravity = 0;    // meters per second, each second. More than 0 is down
    double size = 0.1, endSize = 0; // meters
    Color color, endColor;
    Vec3 area;             // appear anywhere in a box of this size
    double tall = 1;       // how many times as high as wide, such as 12 for rain
    bool outside = false;  // only under the open sky, and gone where they reach a block. The wind takes them along
};

// The "effects" contract. Games use [effect], [material] and [screen], and the settings
// 'effect' and 'material' of an object.
class Effects {
public:
    virtual ~Effects() = default;

    // Replaces one with the same name.
    virtual void setKind(EffectKind kind) = 0;
    // Once, at a place of the current scene. Throws a RenderingError when there is no such effect.
    virtual void burst(const std::string& effect, Vec3 at) = 0;
    // For as long as the object is there. An empty name ends it.
    virtual void attach(ObjectId object, const std::string& effect) = 0;
    // Goes on around a place for this many seconds, such as rain around a player. Call it each frame.
    virtual void around(const std::string& effect, Vec3 at, double seconds) = 0;
    // In meters per second, for effects that are outside.
    virtual void setWind(Vec3 wind) = 0;
    [[nodiscard]] virtual std::size_t count() const = 0; // of the bits flying around now

    // Slowly covers the picture with a color, from 0 for not at all to 1 for completely.
    virtual void fade(double amount, double seconds, Color color = {0, 0, 0}) = 0;
};

[[nodiscard]] std::unique_ptr<Module> makeEffects();

} // namespace accursed
