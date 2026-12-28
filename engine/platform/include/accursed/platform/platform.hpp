#pragma once

#include <memory>
#include <stdexcept>
#include <string>

#include "accursed/kernel/module.hpp"

namespace accursed {

class PlatformError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

struct WindowSettings {
    std::string title = "The Accursed Engine";
    int width = 1280;
    int height = 720;
    bool visible = true;
};

struct WindowSize {
    int width = 0;
    int height = 0;
};

// Sent once when a key goes down and once when it comes up.
// Keys are named "a" to "z", "0" to "9", "left", "right", "up", "down",
// "space", "enter" and "escape". Other keys are not reported yet.
// An Input module will later turn these into game actions such as "jump".
struct KeyChanged {
    std::string key;
    bool down = false;
};

// The "platform" contract: everything the engine asks of the operating system.
class Platform {
public:
    virtual ~Platform() = default;

    // The size of the drawing area in pixels. Zero while the window is minimised.
    [[nodiscard]] virtual WindowSize windowSize() const = 0;
    [[nodiscard]] virtual bool closeRequested() const = 0;
    virtual void setTitle(const std::string& title) = 0;
    [[nodiscard]] virtual double secondsSinceStart() const = 0;
    // The operating system's own handle, for a graphics backend. An HWND on Windows.
    [[nodiscard]] virtual void* nativeWindow() const = 0;
};

// The Platform module for Windows.
[[nodiscard]] std::unique_ptr<Module> makeWindowsPlatform(WindowSettings settings = {});

} // namespace accursed
