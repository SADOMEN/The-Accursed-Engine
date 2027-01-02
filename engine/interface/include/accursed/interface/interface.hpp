// Made by AI
#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "accursed/interface/painter.hpp"
#include "accursed/kernel/module.hpp"
#include "accursed/kernel/part_shelf.hpp"

namespace accursed {

// The colors and letters of everything on the screen. One [theme] in a file.
struct GameTheme {
    std::string font = "Segoe UI";
    double textSize = 1; // 2 is twice as large
    Color text{0.93f, 0.93f, 0.95f}, title{1, 0.84f, 0.43f};
    Color back{0.09f, 0.10f, 0.12f}, button{0.17f, 0.19f, 0.23f}, chosen{0.15f, 0.33f, 0.55f};
    double solid = 0.92; // how much the back hides of the game, from 0 to 1
};

// A line of text about the choice.
struct MenuDetail {
    enum class Look { usual, title, good, bad } look = Look::usual;
    std::string text; // empty leaves some room
};

// Where a choice is in a tree. When any choice of a menu has one, the menu shows a tree, with the
// choices that have none in a row below it. The arrow keys go to the nearest box that way.
struct MenuSpot {
    double column = 0, row = 0;          // the lowest row is 0
    std::vector<std::size_t> after = {}; // the choices that come before it, by their number. A line goes to each of them
    enum class Look { closed, open, begun, done } look = Look::closed;
};

// One line of a menu that can be chosen.
struct MenuChoice {
    std::string text;
    std::function<void()> chosen;
    bool closes = true; // the menu, before chosen is called

    // ---- For long lists ----
    std::vector<std::string> path = {};                      // its category, the category inside that, and so on
    std::function<std::vector<MenuDetail>()> details = {};   // written at the side while it is chosen
    bool dim = false;                                        // cannot be chosen now

    // ---- For lines that set something ----
    std::function<std::string()> value = {};                 // shown at the right
    std::function<void(int)> turned = {};                    // goes on to the next one with 1, or back with -1
    std::function<void(const std::string&)> typed = {};      // makes it a text box, and gets the whole new text. Enter goes on to the next line, or chooses it when it has chosen
    std::size_t longest = 40;                                // letters in the box
    bool last = false;                                       // comes after the [button]s of the menu

    // ---- For a tree, such as of perks ----
    std::optional<MenuSpot> spot = {};                       // with one, it is a box in a tree instead of a line. See MenuSpot
};

// A list of choices in the middle of the screen, for the keyboard, the mouse and controllers.
struct MenuData {
    std::string title, text; // either can be empty
    std::vector<MenuChoice> choices;
    bool pauses = true;    // the game stands still behind it
    bool canClose = true;  // with escape
    bool atBottom = false; // for conversations
    std::string name = {};    // so that each [button] with this menu is in it too
    bool atSide = false;      // at the left, without the rest of the interface, so that there is something to see next to it
    bool alone = false;       // hides everything else on the screen, with a large title, such as for a main menu
    std::string picture = {}; // fills the window behind it, from the folder pictures
    std::function<std::shared_ptr<const Image>()> image = {}; // at the left of the choices, as large as fits. Asked for each time, such as for a map
    std::function<void(double x, double y)> dragged = {}; // the picture was pulled that far with a mouse button, to the right and down. 1 is all of its width or height
    std::function<void(int by)> scrolled = {};            // the wheel was turned over the picture, 1 is up

    // ---- Tabs, and lists that change while the menu is open ----
    std::vector<std::string> tabs = {};
    std::size_t tab = 0;                          // the open one
    std::function<void(MenuData&)> refill = {};   // makes the text and the choices again: at the start, for another tab, and after each choice
    double again = 0;                             // and after so many seconds, when this is more than 0

    // ---- A box to search in, for long lists. A click on it or / starts typing ----
    bool searches = false;
    std::string sought = {}; // what is typed there. refill can look at it, and the menu leaves out what does not fit by itself
};

// Whether a text has all the words that somebody searches for, or parts of them, in any order.
[[nodiscard]] bool isSought(const std::string& sought, const std::string& text);

// The "interface" contract: everything that is written over the game.
// Games use [text], [bar], [image], [button], [menu], [theme] and [language].
class Interface {
public:
    virtual ~Interface() = default;

    // Opens a menu on top of the one that is open, if any. Closing it goes back to that one.
    virtual void open(MenuData menu) = 0;
    // The [menu] with this name.
    virtual void openNamed(const std::string& menu) = 0;
    virtual void close() = 0;
    virtual void closeAll() = 0;
    [[nodiscard]] virtual const MenuData* menu() const = 0; // the one that is open, or null
    // Moves the choice up or down, and chooses it. The keys do this by themselves.
    virtual void move(int by) = 0;
    virtual void choose() = 0;
    [[nodiscard]] virtual std::size_t chosen() const = 0;
    // With categories, menu() has the choices of the open one. Choosing a category opens it, and
    // this goes back out of it. False when there is nothing to go back to.
    virtual bool back() = 0;
    [[nodiscard]] virtual const std::vector<std::string>& path() const = 0; // of the open category
    virtual void openTab(std::size_t tab) = 0;

    // While this is on, the keys are for something else, such as the console.
    virtual void lendKeys(bool lent) = 0;

    // Shows a line of text for a moment. More than one wait for each other.
    virtual void say(const std::string& text) = 0;
    [[nodiscard]] virtual const std::string& said() const = 0; // now, or empty
    // What a [text] says now, or empty when it is hidden.
    [[nodiscard]] virtual std::string textOfItem(const std::string& name) const = 0;

    // Looks a text up in languages/<language>.txt. Without a translation it stays the same.
    [[nodiscard]] virtual std::string translate(const std::string& text) const = 0;
    virtual void setLanguage(const std::string& language) = 0; // empty for the game's own
    [[nodiscard]] virtual const std::string& language() const = 0;

    // A picture that a module makes while the game runs, for an [image] with 'shows' and this name. Null takes it away.
    virtual void givePicture(const std::string& name, std::shared_ptr<const Image> picture) = 0;

    // Mods add their own ways to draw here. "letters" is there already.
    [[nodiscard]] virtual PartShelf<Painter>& painters() = 0;
};

[[nodiscard]] std::unique_ptr<Module> makeInterface();

} // namespace accursed
