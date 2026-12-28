// Made by AI
#pragma once

#include <memory>

#include "accursed/kernel/module.hpp"

namespace accursed {

// The "sprites" module: the setting 'picture' of an object, and the ones for its frames.
[[nodiscard]] std::unique_ptr<Module> makeSprites();

} // namespace accursed
