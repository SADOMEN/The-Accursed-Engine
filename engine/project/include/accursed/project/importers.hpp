// Made by AI
#pragma once

// Reading models that were made in other programs.

#include <filesystem>
#include <functional>
#include <map>
#include <string>

#include "accursed/project/model.hpp"

namespace accursed {

// How to read models with each ending, such as ".obj". Both the editor's Import button and games
// start with these. To add a format, write a function like readObj and give it a line in importers.cpp.
using ModelImporters = std::map<std::string, std::function<Model(const std::filesystem::path& file, const std::string& name)>>;
[[nodiscard]] const ModelImporters& modelImporters();

// OBJ files, which nearly every 3D program can export. Shapes, colors and one picture for each
// material come along. Throws a ProjectError with the line that is wrong.
[[nodiscard]] Model readObj(const std::filesystem::path& file, const std::string& name);

} // namespace accursed
