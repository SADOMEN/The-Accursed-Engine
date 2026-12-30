// Made by AI
#pragma once

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "accursed/input/controllers.hpp"
#include "accursed/kernel/module.hpp"
#include "accursed/kernel/part_shelf.hpp"
#include "accursed/platform/platform.hpp"

namespace accursed {

class InputError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// ---- Keys ----
// A key is anything that can be pressed: a key of the keyboard such as "space", a button
// of the mouse such as "mouse left", or a part of a controller such as "pad a" or
// "pad left stick up".
// "s" is that key on any keyboard, and "kb_2-s" is the one on the second keyboard only.

[[nodiscard]] const std::vector<std::string>& mouseKeys();
[[nodiscard]] const std::vector<std::string>& controllerKeys();
[[nodiscard]] bool isKey(const std::string& name);
[[nodiscard]] bool isControllerKey(const std::string& name);
// The number and the key of "kb_2-s", or 0 and the same name for anything else.
[[nodiscard]] std::pair<int, std::string> keyboardOf(const std::string& name);
// "space, pad a", or "none". Throws InputError for a key that does not exist.
[[nodiscard]] std::vector<std::string> parseKeys(const std::string& text);
[[nodiscard]] std::string textOfKeys(const std::vector<std::string>& keys);

// ---- Actions ----

// Something the player can do, such as "jump".
struct GameAction {
    std::string name;
    std::string title; // for players to read, or empty to leave it out of menus
    std::vector<std::string> keys; // any of these does it
};

// Sent when a device starts or stops doing an action.
struct ActionChanged {
    std::string action;
    bool down = false;
    std::string key; // such as "kb_2-s"
    DeviceId device = unknownDevice; // which keyboard, mouse or controller
};

// Sent for every key of every device, also those that do nothing. For menus that ask for a key.
struct InputPress {
    std::string key;   // such as "s"
    std::string exact; // such as "kb_2-s", or the same as key when it is not from a known keyboard
    bool down = false;
    DeviceId device = unknownDevice;
};

// Where the player points, in pixels from the top left of the drawing area.
struct Pointer {
    double x = 0, y = 0;
    bool byController = false;
};

inline constexpr DeviceId anyDevice = -1;
inline constexpr DeviceId firstController = 1000; // controllers have this number and higher

// The "input" contract: what players do, whatever they do it with.
class Input {
public:
    virtual ~Input() = default;

    // Adds an action, or replaces the one with its name. Keys that the player chose stay.
    virtual void setAction(GameAction action) = 0;
    // In the order they were added, with the keys they have now.
    [[nodiscard]] virtual std::vector<GameAction> actions() const = 0;

    // From 0 to 1. Keys are one or the other, and sticks and triggers can be in between.
    [[nodiscard]] virtual double amount(const std::string& action, DeviceId device = anyDevice) const = 0;
    [[nodiscard]] virtual bool held(const std::string& action, DeviceId device = anyDevice) const = 0;

    // A key of one keyboard, such as "kb_2-s", wins over the plain "s" there: that keyboard's S then
    // only does what "kb_2-s" is for.

    // The player's own keys for an action. They win over the ones it came with.
    virtual void setKeys(const std::string& action, std::vector<std::string> keys) = 0;
    virtual void resetKeys(const std::string& action) = 0;
    // Only what the player changed, by action, so that it can be saved.
    [[nodiscard]] virtual const std::map<std::string, std::vector<std::string>>& changes() const = 0;

    // The keyboards in the order of their numbers, by Device::mark. A new one gets the next
    // number when it is first used. Save these, so that keyboard 2 stays keyboard 2.
    virtual void setKeyboards(std::vector<std::string> marks) = 0;
    [[nodiscard]] virtual const std::vector<std::string>& keyboards() const = 0;
    // Makes a keyboard number 1. It changes places with the one that was. False if it is not known.
    virtual bool setDefaultKeyboard(DeviceId device) = 0;

    // While this is on there are no actions, only InputPress messages. For menus.
    virtual void onlyPresses(bool on) = 0;
    [[nodiscard]] virtual bool givesActions() const = 0;

    [[nodiscard]] virtual std::optional<Pointer> pointer() const = 0;
    virtual void setPointer(Pointer pointer) = 0;
    // Keeps the pointer in one place, such as the middle, and hides the one of the mouse. The mouse then sends
    // MouseTurned messages. Nothing lets it go again.
    virtual void holdPointer(std::optional<Pointer> at) = 0;

    // Every keyboard, mouse and controller that was used so far.
    [[nodiscard]] virtual std::vector<Device> devices() const = 0;
    // The ways to read controllers, by name. Each one that is on this shelf at the start is used.
    [[nodiscard]] virtual PartShelf<ControllerReader>& controllers() = 0;
};

[[nodiscard]] std::unique_ptr<Module> makeInput();

} // namespace accursed