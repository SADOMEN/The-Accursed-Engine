// Made by AI
#pragma once

#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "accursed/kernel/module.hpp"

namespace accursed {

class PlatformError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// On the screen, in pixels, with the border of the window.
struct WindowPlace {
    int x = 0, y = 0, width = 0, height = 0;
};

struct WindowSettings {
    std::string title = "The Accursed Engine";
    int width = 1280;
    int height = 720;
    bool visible = true;
    // Another window to live inside, such as an editor's. An HWND on Windows, and the number of a window on Linux.
    void* inside = nullptr;
    // Where to open, in place of where the desktop would. Linux only uses the size.
    std::optional<WindowPlace> place = {};
};

struct WindowSize {
    int width = 0;
    int height = 0;
};

// One keyboard, mouse or controller. The number stays the same until the program ends.
using DeviceId = int;
inline constexpr DeviceId unknownDevice = 0;

struct Device {
    DeviceId id = unknownDevice;
    std::string name; // such as "keyboard 2"
    std::string mark; // what the computer knows it by, which is the same the next time in the same plug
};

// The keys that are reported: "a" to "z", "0" to "9", "left", "space", "shift" and so on.
[[nodiscard]] const std::vector<std::string>& keyboardKeys();

// Sent once when a key goes down and once when it comes up, for each keyboard.
// For what a key does in a game, use the actions of the Input module instead.
struct KeyChanged {
    std::string key;
    bool down = false;
    DeviceId device = unknownDevice;
};

// What was typed, as UTF-8, with the keyboard's own layout and Shift. For writing, not for playing.
struct TextTyped {
    std::string text;
};

// The mouse, in pixels from the top left of the drawing area.
struct MouseMoved {
    int x = 0, y = 0;
};
enum class MouseButton { left, middle, right };
struct MouseButtonChanged {
    MouseButton button = MouseButton::left;
    bool down = false;
    int x = 0, y = 0;
    bool shift = false; // whether Shift was held
    DeviceId device = unknownDevice;
};
// How far the mouse went, in pixels, while the pointer is held. There is no MouseMoved then.
struct MouseTurned {
    double x = 0, y = 0;
};
struct MouseWheelTurned {
    double steps = 0; // positive is away from you
};

// The "platform" contract: everything the engine asks of the operating system.
class Platform {
public:
    virtual ~Platform() = default;

    // The size of the drawing area in pixels. Zero while the window is minimised.
    [[nodiscard]] virtual WindowSize windowSize() const = 0;
    [[nodiscard]] virtual bool closeRequested() const = 0;
    // Whether the keyboard belongs to this window now. A hidden window always counts, for tests.
    [[nodiscard]] virtual bool focused() const = 0;
    // The Device::mark of each keyboard that is plugged in, used or not. Some mice with extra
    // buttons count as a keyboard for Windows, so there can be more than you see.
    [[nodiscard]] virtual std::vector<std::string> attachedKeyboards() const = 0;
    // The keyboards and mice that were used so far.
    [[nodiscard]] virtual std::vector<Device> devices() const = 0;
    virtual void setTitle(const std::string& title) = 0;
    // Without a border, over the whole screen. F11, and Alt with Enter, do this too. Not for a window inside another.
    virtual void setFullScreen(bool /*full*/) {}
    [[nodiscard]] virtual bool fullScreen() const { return false; }
    // Hides the pointer and keeps it in the window, so that the mouse can turn something without an end. It
    // is free while another window is used, and back where it was when this ends.
    virtual void holdPointer(bool /*hold*/) {}
    [[nodiscard]] virtual double secondsSinceStart() const = 0;
    // The operating system's own handle, for a graphics backend. An HWND on Windows,
    // and a LinuxWindow* on Linux, see linux_window.hpp.
    [[nodiscard]] virtual void* nativeWindow() const = 0;
};

// The Platform module for this operating system: windows_platform.cpp or linux_platform.cpp.
[[nodiscard]] std::unique_ptr<Module> makePlatform(WindowSettings settings = {});

} // namespace accursed
