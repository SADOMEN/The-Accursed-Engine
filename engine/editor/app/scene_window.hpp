// Made by AI
#pragma once

// The Scene place of the engine's window: which scene is open, what can be put in it, and the
// settings of what is selected. What the mouse does in the picture is in scene_view.cpp.

#include <windows.h>

#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "accursed/editor/scene_view.hpp"
#include "theme.hpp"

namespace accursed {

class SceneWindow {
public:
    // Things that are not saved yet, such as the open model.
    std::function<GameExtras()> extras;
    std::function<void()> onOpened;                                           // another scene, or none
    std::function<void()> onNew;                                              // New scene was chosen
    std::function<void(const std::filesystem::path&, const std::string& heading)> onCode; // wants to be seen in the Code place
    std::function<void(const std::filesystem::path&)> onSaved;

    // Lies inside another window. That one gives it its place, and shows and hides it.
    SceneWindow(bool dark, HWND inside);
    ~SceneWindow();
    SceneWindow(const SceneWindow&) = delete;
    SceneWindow& operator=(const SceneWindow&) = delete;

    [[nodiscard]] HWND window() const { return window_; }
    static constexpr int rowHeight = 40; // all that is needed without a scene, on an ordinary screen

    void useGame(const std::filesystem::path& game); // starts without a scene
    void open(const std::string& scene);             // or empty for none
    [[nodiscard]] bool isOpen() const { return view_ != nullptr; }
    [[nodiscard]] std::string scene() const { return view_ ? view_->scene() : ""; }
    [[nodiscard]] bool changed() const { return view_ && view_->changed(); }
    // The scene as it is here, for trying it out before it is saved.
    void addTo(GameExtras& extras) const;
    void refresh();    // models or scenes were made or changed
    void lookAtDisk(); // call when it is seen again
    void update();     // every frame while it is seen
    [[nodiscard]] bool mayLeave(); // asks about what is not saved. False when the person wants to stay
    void useDark(bool dark) { theme_.use(dark, window_); }
    void useNewSize();
    bool handles(MSG& message); // true when the message was meant for this

private:
    HWND control(const wchar_t* type, const std::string& text, DWORD style, int id, DWORD more = 0);
    [[nodiscard]] HWND item(int id) const { return GetDlgItem(window_, id); }
    void makeFont();
    void layOut();
    void fillScenes();
    void fillThings();
    void fillObjects();
    void show();           // the selected thing in the boxes
    void use(int id);      // what was typed in a box
    void chooseColor(const std::string& key);
    void menuAt(int x, int y);
    void saveBuilding(const BuiltBlocks& blocks);
    void command(int id, int notice);
    void save();
    [[nodiscard]] std::string textIn(int id) const;
    void put(int id, const std::string& text);
    [[nodiscard]] int target() const { return view_ ? view_->selected().value_or(0) : 0; } // or the top of the scene

    LRESULT receive(UINT message, WPARAM first, LPARAM second);
    static LRESULT CALLBACK handle(HWND window, UINT message, WPARAM first, LPARAM second);

    HWND window_ = nullptr;
    HFONT font_ = nullptr;
    Theme theme_;
    std::filesystem::path game_;
    std::vector<std::string> scenes_;
    std::vector<NewThing> things_;
    std::map<HTREEITEM, std::size_t> nodes_; // the things in the list
    std::vector<int> lines_;                 // of the list of objects, by their headings
    std::string listed_;                     // what the list shows, to see when it has to change
    std::unique_ptr<SceneView> view_;
    bool filling_ = false, changed_ = false, refill_ = false;
    std::optional<BuiltBlocks> take_; // to ask a name for, once the picture is done with the click
    std::optional<POINT> menu_;
    std::map<int, std::string> shown_; // the text in each box, as it was put there
};

} // namespace accursed
