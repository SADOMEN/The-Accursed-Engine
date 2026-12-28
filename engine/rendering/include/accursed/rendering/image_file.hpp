// Made by AI
#pragma once

#include <filesystem>

#include "accursed/rendering/backend.hpp"

namespace accursed {

// Reads PNG, and the other kinds of pictures that Windows knows.
[[nodiscard]] Image readImage(const std::filesystem::path& path);
// Writes a PNG. Replaces the file in one go, so a running game never reads half of it.
void writeImage(const Image& image, const std::filesystem::path& path);

} // namespace accursed
