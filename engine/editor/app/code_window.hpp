// Made by AI
#pragma once

// The Code place of the engine's window: everything in a game in a list, and the text behind it.
// What is in the list is decided in game_code.cpp.

#include <windows.h>

#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "accursed/editor/game_code.hpp"
#include "theme.hpp"

struct ITextDocument;

namespace accursed {

class CodeWindow {
public:
    // Looks for mistakes in the whole game, and fails with the first one.
    std::function<void()> check;
    // A file was changed here.
    std::function<void(const std::filesystem::path&)> onSaved;
    // It has something to show, and wants to be seen.
    std::function<void()> onShow;

    // Lies inside another window, hidden at first. That one gives it its place, and shows and hides it.
    CodeWindow(bool dark, HWND inside);
    ~CodeWindow();
    CodeWindow(const CodeWindow&) = delete;
    CodeWindow& operator=(const CodeWindow&) = delete;

    void useGame(const std::filesystem::path& game);
    void useDark(bool dark);
    void useNewSize(); // the sharpness of the screen changed
    [[nodiscard]] HWND window() const { return window_; }
    void focus(); // gives it the keyboard
    void lookAtDisk(); // call when it is seen again, because another program may have changed the file
    [[nodiscard]] const std::filesystem::path& file() const { return file_; }
    [[nodiscard]] bool empty() const { return file_.empty() && title_.empty(); }
    [[nodiscard]] bool changed() const { return !readOnly_ && text() != loaded_; }
    // Reads the game's files again, such as after a model was saved.
    void refresh();

    // Opens the window with this file. With a heading, such as "part head", it goes to that part of it.
    void show(const std::filesystem::path& file, const std::string& heading = "");
    // Opens the window with text that has no file yet, only to look at.
    void showText(const std::string& title, const std::string& text, const std::string& heading = "");

    // False when the person wants to stay with what was typed.
    [[nodiscard]] bool mayLeave();
    // Gives a message to the window. True when it was meant for it.
    bool handles(MSG& message);

private:
    struct Place {
        std::filesystem::path file;
        int line = 1;
    };

    void open(bool dark, HWND inside);
    HWND control(const wchar_t* type, const std::string& text, DWORD style, int id, DWORD more = 0);
    [[nodiscard]] HWND item(int id) const { return GetDlgItem(window_, id); }
    void makeFont();
    void layOut();
    void bringUp();

    void fillList();
    void choose(std::size_t line);  // an item was clicked in the list
    void markInList();              // selects the item that the shown lines belong to
    [[nodiscard]] const CodeItem* shownItem() const;

    bool load(const std::filesystem::path& file); // false when the person stays with the old one
    void put(const std::string& text);
    void goTo(int line, int last, bool remember = true, bool mark = true);
    void goToHeading(const std::string& heading);
    void back();
    void save();
    void typed();
    void colorLines(int first, int last);
    void showEngineCode();
    void findNext();
    void codeMenu(POINT at);
    void command(int id, int notice);
    void drawNumbers(HDC to, const RECT& area) const;
    void showWhere();
    void say(const std::string& text, bool wrong = false);

    [[nodiscard]] std::string text() const;
    [[nodiscard]] int lines() const;
    [[nodiscard]] int caretLine() const;

    LRESULT receive(UINT message, WPARAM first, LPARAM second);
    static LRESULT CALLBACK handle(HWND window, UINT message, WPARAM first, LPARAM second);
    static LRESULT CALLBACK handleCode(HWND window, UINT message, WPARAM first, LPARAM second, UINT_PTR id, DWORD_PTR self);
    static LRESULT CALLBACK handleNumbers(HWND window, UINT message, WPARAM first, LPARAM second, UINT_PTR id, DWORD_PTR self);

    HWND window_ = nullptr, code_ = nullptr;
    HMODULE richText_ = nullptr;
    ITextDocument* document_ = nullptr;
    HFONT font_ = nullptr, codeFont_ = nullptr;
    Theme theme_;

    std::filesystem::path game_, engine_;
    std::vector<CodeItem> items_;
    std::vector<HTREEITEM> nodes_; // one for each item, or null while the search hides it
    bool filling_ = false;

    std::filesystem::path file_; // the shown one, or empty
    std::string title_;          // of text without a file
    std::string loaded_;         // as it is in the file, with \n at the end of lines
    bool windowsLines_ = false, mark_ = false, readOnly_ = true, wrong_ = false;
    int lit_ = 0, litLast_ = 0; // the lines that stand out
    int count_ = 1;             // of lines, to see when one was added
    std::vector<Place> before_; // to go back to
    LONG numbersTop_ = -1;
    int numbersFirst_ = -1;
};

} // namespace accursed
