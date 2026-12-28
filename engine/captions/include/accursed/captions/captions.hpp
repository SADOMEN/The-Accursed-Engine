// Made by AI
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "accursed/kernel/module.hpp"
#include "accursed/rendering/backend.hpp"

namespace accursed {

struct CaptionLine {
    std::string text;
    double loudness = 0; // from 0 to 1
    double side = 0;     // -1 is left and 1 is right
    double distance = 0, volume = 0; // meters
    double left = 0;     // seconds until it goes away
};

// The "captions" contract: shows what can be heard as text, for people who do
// not hear well. An arrow points to the side that a sound comes from.
class Captions {
public:
    virtual ~Captions() = default;
    // The action "captions" does the same, which is the C key at first.
    virtual void show(bool shown) = 0;
    [[nodiscard]] virtual bool shown() const = 0;
    // Also shows distances and loudness, and sounds that are too far away. For testing.
    virtual void showDistances(bool shown) = 0;
    // What there is to show, also while captions are off.
    [[nodiscard]] virtual const std::vector<CaptionLine>& lines() const = 0;
};

// Draws the lines as one picture. textHeight is in pixels.
[[nodiscard]] Image captionPicture(const std::vector<CaptionLine>& lines, int textHeight, bool distances);

// The Captions module that comes with the engine.
[[nodiscard]] std::unique_ptr<Module> makeCaptions(bool shown = true);

} // namespace accursed
