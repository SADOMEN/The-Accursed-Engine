// Made by AI
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "accursed/kernel/module.hpp"
#include "accursed/rendering/rendering.hpp"

namespace accursed {

// The "controls" contract: the settings that players open over the game, to change their keys and
// their default keyboard, or to quit. The action "settings" opens it, which is Escape at first.
// Choosing to quit sends the action "quit". It works with the keyboard, the mouse or a controller.
class ControlsMenu {
public:
    virtual ~ControlsMenu() = default;
    virtual void open(bool shown) = 0;
    [[nodiscard]] virtual bool isOpen() const = 0;
    // Asks for a key on the keyboard that should be number 1.
    virtual void askForKeyboard() = 0;
    // One more line above Quit, such as to go to the main menu. An empty title takes it away.
    virtual void setMore(std::string title, std::function<void()> chosen) = 0;
};

[[nodiscard]] std::unique_ptr<Module> makeControlsMenu();

// "kb_2-s" becomes "KB_2-S", and "pad left bumper" becomes "Left bumper".
[[nodiscard]] std::string titleOfKey(const std::string& key);

// ---- What the menu looks like ----
struct MenuRow {
    std::string title, keys, pad;
    bool waiting = false; // for a key to be pressed
};
struct MenuLook {
    std::string title;
    bool columns = true; // or each row is only a line of text
    std::vector<MenuRow> rows; // the ones that fit
    std::size_t chosen = 0;    // which of them
    bool above = false, below = false; // whether there are more
    std::string message, help;
};
// The menu is made of lines of this height: a title, the rows, and then two lines of text.
[[nodiscard]] int menuLine(int textHeight);
[[nodiscard]] int menuWidth(int textHeight);
[[nodiscard]] Image menuPicture(const MenuLook& look, int textHeight);

} // namespace accursed