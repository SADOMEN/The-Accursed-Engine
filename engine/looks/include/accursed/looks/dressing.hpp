// Made by AI
#pragma once

// Changes how a body looks without changing the body: other colors, paint on its skin, and things that it wears.

#include <memory>
#include <set>
#include <string>
#include <vector>

#include "accursed/project/model.hpp"

namespace accursed {

// Another color in place of one of the body's.
struct Recolor {
    Color from, to;
    std::set<std::string> parts; // or empty for all of them
    bool same = false;           // it stays as it is, and no other color takes its place either
};

// A part of worn with the name of a part of the body is painted over that one, where it has paint. All others are
// added, and go along with the part they are attached to. scale is that of the body.
[[nodiscard]] Model dressed(Model body, const std::vector<std::shared_ptr<const Model>>& worn, const std::vector<Recolor>& colors, double scale = 1);

} // namespace accursed
