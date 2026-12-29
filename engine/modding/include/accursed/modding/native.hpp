// Made by AI
#pragma once

// Mods with their own C++ modules. Such a mod is a program, and can do anything that its player
// can, so nothing here is ever loaded before that player has said yes to exactly this file.
//
// Write this in the .cpp file of a DLL, or a .so on Linux, that is linked with the engine's libraries:
//
//   #include "accursed/modding/native.hpp"
//   ACCURSED_MODULE { kernel.add(std::make_unique<MyModule>()); }
//
// It has to be built with the same compiler, and in the same way, as the engine.

#include <filesystem>
#include <string>

#include "accursed/kernel/kernel.hpp"

#define ACCURSED_WORDS_(x) #x
#define ACCURSED_WORDS(x) ACCURSED_WORDS_(x)
#ifdef __clang__
#define ACCURSED_BUILD "accursed 1 clang " ACCURSED_WORDS(__clang_major__)
#elif defined(__GNUC__)
#define ACCURSED_BUILD "accursed 1 gcc " ACCURSED_WORDS(__GNUC__)
#elif defined(_DEBUG)
#define ACCURSED_BUILD "accursed 1 msvc " ACCURSED_WORDS(_MSC_VER) " debug"
#else
#define ACCURSED_BUILD "accursed 1 msvc " ACCURSED_WORDS(_MSC_VER) " release"
#endif

#ifdef _WIN32
#define ACCURSED_SHOWN __declspec(dllexport)
#else
#define ACCURSED_SHOWN __attribute__((visibility("default")))
#endif

#define ACCURSED_MODULE                                                           \
    extern "C" ACCURSED_SHOWN const char* accursedBuild() { return ACCURSED_BUILD; }  \
    extern "C" ACCURSED_SHOWN void accursedModules(accursed::Kernel& kernel)

namespace accursed {

// Stands for exactly these bytes: another file, or a changed one, has another print (SHA-256).
[[nodiscard]] std::string fingerprint(const std::filesystem::path& file);

// Adds the modules of a DLL. wanted is the print that the player said yes to. The file is not
// loaded when it is different by now. Throws a KernelError when it does not fit.
void addNativeModules(Kernel& kernel, const std::filesystem::path& file, const std::string& wanted);

} // namespace accursed
