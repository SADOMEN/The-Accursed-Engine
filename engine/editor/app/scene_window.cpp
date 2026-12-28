// Made by AI
#include "scene_window.hpp"

#include <commctrl.h>
#include <commdlg.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <utility>

#include "accursed/editor/game_maker.hpp"
#include "accursed/editor/model_editor.hpp"
#include "ask_dialog.hpp"
#include "keys.hpp"
#include "wide_text.hpp"

namespace accursed {

namespace fs = std::filesystem;

namespace {

enum Id : int {
    idScenes = 100, idSave, idUndo, idRedo, idMove, idTurn, idResize, idStepLabel, idStep,
    idAddLabel = 120, idThings, idHelp,
    idObjectsLabel = 140, idObjects, idNameLabel, idName, idPositionLabel, idPosition, idTurnLabel, idTurnBox, idSizeLabel, idSize,
    idBodyLabel, idBody, idTouchLabel, idTouch, idGround, idColor, idDaylight, idDuplicate, idDelete, idLook, idCode, idStatus, idLocked, idGroup, idBox, idAll, idShapeLabel, idShape
};
// Everything that is only there while a scene is open.
constexpr std::array<int, 38> onlyOpen{idShapeLabel, idShape, idLocked, idGroup, idBox, idSave, idUndo, idRedo, idMove, idTurn, idResize, idStepLabel, idStep, idAddLabel, idThings, idHelp, idObjectsLabel, idObjects, idNameLabel, idName, idPositionLabel, idPosition,
                                       idTurnLabel, idTurnBox, idSizeLabel, idSize, idBodyLabel, idBody, idTouchLabel, idTouch, idGround, idColor, idDaylight, idDuplicate, idDelete, idLook, idCode, idStatus};
constexpr std::array<int, 5> boxes{idName, idPosition, idTurnBox, idSize, idTouch};

constexpr std::array<std::pair<const char*, double>, 5> steps{{{"1/2 meter", 0.5}, {"1 meter", 1}, {"1/4 meter", 0.25}, {"1/10 meter", 0.1}, {"Free", 0}}};
struct ShapeName {
    const char* shown;
    BuildShape shape;
    int wide;
};
constexpr std::array<ShapeName, 5> shapes{{{"Block by block", BuildShape::blocks, 1}, {"Filled box", BuildShape::box, 1}, {"Walls", BuildShape::walls, 1}, {"Ball, 3 wide", BuildShape::ball, 3}, {"Ball, 5 wide", BuildShape::ball, 5}}};
struct BodyKindName {
    const char *shown, *value;
};
constexpr std::array<BodyKindName, 5> bodies{{{"Usual", ""}, {"Stands still", "still"}, {"Moves and falls", "moving"}, {"Can be touched", "sensor"}, {"Nothing hits it", "none"}}};

} // namespace

SceneWindow::SceneWindow(bool dark, HWND inside) {
    INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_STANDARD_CLASSES | ICC_TREEVIEW_CLASSES};
    InitCommonControlsEx(&controls);
    const HINSTANCE program = GetModuleHandleW(nullptr);
    WNDCLASSEXW description{};
    description.cbSize = sizeof(description);
    description.lpfnWndProc = &SceneWindow::handle;
    description.hInstance = program;
    description.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    description.hbrBackground = GetSysColorBrush(COLOR_BTNFACE);
    description.lpszClassName = L"AccursedScene";
    RegisterClassExW(&description); // fails harmlessly the second time
    window_ = CreateWindowExW(WS_EX_CONTROLPARENT, description.lpszClassName, L"Scene", WS_CHILD | WS_CLIPCHILDREN, 0, 0, 0, 0, inside, nullptr, program, this);
    if (!window_) throw std::runtime_error("Windows could not open the Scene window");

    const DWORD stop = WS_TABSTOP;
    const auto label = [&](const char* text, int id) { control(L"STATIC", text, SS_LEFT | SS_CENTERIMAGE | SS_NOPREFIX, id); };
    const auto button = [&](const char* text, int id) { control(L"BUTTON", text, BS_PUSHBUTTON | stop, id); };
    const auto edit = [&](int id) { control(L"EDIT", "", ES_AUTOHSCROLL | stop, id, WS_EX_CLIENTEDGE); };
    control(L"COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | stop, idScenes);
    button("Save", idSave);
    button("Undo", idUndo);
    button("Redo", idRedo);
    for (const auto& [id, text] : {std::pair{idMove, "Move"}, {idTurn, "Turn"}, {idResize, "Resize"}}) control(L"BUTTON", text, BS_RADIOBUTTON | BS_PUSHLIKE | stop, id);
    label("Steps of", idStepLabel);
    control(L"COMBOBOX", "", CBS_DROPDOWNLIST | stop, idStep);
    for (const auto& [text, step] : steps) SendMessageW(item(idStep), CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(wide(text).c_str()));
    SendMessageW(item(idStep), CB_SETCURSEL, 0, 0);

    label("Build", idShapeLabel);
    control(L"COMBOBOX", "", CBS_DROPDOWNLIST | stop, idShape);
    for (const auto& shape : shapes) SendMessageW(item(idShape), CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(wide(shape.shown).c_str()));
    SendMessageW(item(idShape), CB_SETCURSEL, 0, 0);

    label("Add to the scene", idAddLabel);
    control(WC_TREEVIEWW, "", TVS_HASBUTTONS | TVS_LINESATROOT | TVS_SHOWSELALWAYS | TVS_FULLROWSELECT | stop, idThings, WS_EX_CLIENTEDGE);
    control(L"STATIC", "Choose something, and click in the picture where it should go. Each click adds one more. Escape stops.", SS_LEFT | SS_NOPREFIX, idHelp);

    label("In this scene", idObjectsLabel);
    control(L"LISTBOX", "", LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | LBS_EXTENDEDSEL | WS_VSCROLL | stop, idObjects, WS_EX_CLIENTEDGE);
    label("Name", idNameLabel);
    edit(idName);
    label("Position", idPositionLabel);
    edit(idPosition);
    label("Turn", idTurnLabel);
    edit(idTurnBox);
    label("Size", idSizeLabel);
    edit(idSize);
    label("Body", idBodyLabel);
    control(L"COMBOBOX", "", CBS_DROPDOWNLIST | stop, idBody);
    for (const auto& body : bodies) SendMessageW(item(idBody), CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(wide(body.shown).c_str()));
    label("When touched", idTouchLabel);
    edit(idTouch);
    SendMessageW(item(idTouch), EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(L"such as: disappear"));
    control(L"BUTTON", "Stands on the ground", BS_AUTOCHECKBOX | stop, idGround);
    control(L"BUTTON", "Locked", BS_AUTOCHECKBOX | stop, idLocked);
    button("Color...", idColor);
    button("Daylight...", idDaylight);
    button("Group", idGroup);
    button("Select box", idBox);
    button("Copy", idDuplicate);
    button("Delete", idDelete);
    button("Look at it", idLook);
    button("See the code", idCode);
    control(L"STATIC", "", SS_LEFT | SS_CENTERIMAGE | SS_NOPREFIX | SS_ENDELLIPSIS, idStatus);
    makeFont();
    theme_.use(dark, window_);
    fillScenes();
    layOut();
}

SceneWindow::~SceneWindow() {
    view_.reset();
    if (window_) {
        SetWindowLongPtrW(window_, GWLP_USERDATA, 0);
        DestroyWindow(window_);
    }
    if (font_) DeleteObject(font_);
}

HWND SceneWindow::control(const wchar_t* type, const std::string& text, DWORD style, int id, DWORD more) {
    const HWND made = CreateWindowExW(more, type, wide(text).c_str(), WS_CHILD | WS_VISIBLE | style, 0, 0, 0, 0, window_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
    if (!made) throw std::runtime_error("Windows could not open the Scene window");
    return made;
}

void SceneWindow::makeFont() {
    NONCLIENTMETRICSW metrics{};
    metrics.cbSize = sizeof(metrics);
    SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0, GetDpiForWindow(window_));
    const HFONT old = std::exchange(font_, CreateFontIndirectW(&metrics.lfMessageFont));
    for (HWND child = GetWindow(window_, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
    if (old) DeleteObject(old);
}

void SceneWindow::useNewSize() {
    makeFont();
    layOut();
}

// Every size here is in pixels on an ordinary screen, and grows on a sharper one.
void SceneWindow::layOut() {
    RECT area{};
    GetClientRect(window_, &area);
    const int dpi = static_cast<int>(GetDpiForWindow(window_));
    const auto putAt = [&](HWND child, int x, int y, int width, int height) {
        MoveWindow(child, MulDiv(x, dpi, 96), MulDiv(y, dpi, 96), MulDiv(std::max(width, 0), dpi, 96), MulDiv(std::max(height, 0), dpi, 96), TRUE);
    };
    const int width = MulDiv(area.right, 96, dpi), height = MulDiv(area.bottom, 96, dpi);
    constexpr int gap = 8, row = 26, left = 220, right = 270, top = rowHeight;
    for (const int id : onlyOpen) ShowWindow(item(id), isOpen() ? SW_SHOWNA : SW_HIDE);

    int at = gap;
    const auto next = [&](int id, int size, int tall = 26) {
        putAt(item(id), at, 6, size, tall);
        at += size + 4;
    };
    next(idScenes, 240, 400);
    at += 8;
    for (const int id : {idSave, idUndo, idRedo}) next(id, 60);
    at += 8;
    for (const int id : {idMove, idTurn, idResize}) next(id, 66);
    at += 8;
    next(idStepLabel, 52);
    next(idStep, 96, 200);
    at += 8;
    next(idShapeLabel, 34);
    next(idShape, 120, 200);
    if (!isOpen()) return;

    putAt(item(idAddLabel), gap, top, left - gap, 20);
    putAt(item(idThings), gap, top + 22, left - 2 * gap, height - top - 22 - 30 - 62);
    putAt(item(idHelp), gap, height - 30 - 56, left - 2 * gap, 54);
    putAt(item(idStatus), gap, height - 25, width - 2 * gap, 20);
    putAt(static_cast<HWND>(view_->nativeWindow()), left, top, width - left - right, height - top - 30);

    const int x = width - right + gap, across = right - 2 * gap, names = 90;
    const int fields = 6 * (row + 4) + 5 * (row + 4) + 6, list = std::max(height - top - 22 - 30 - fields, 60);
    putAt(item(idObjectsLabel), x, top, across, 20);
    putAt(item(idObjects), x, top + 22, across, list);
    int y = top + 22 + list + 6;
    for (const auto& [name, box] : {std::pair{idNameLabel, idName}, {idPositionLabel, idPosition}, {idTurnLabel, idTurnBox}, {idSizeLabel, idSize}, {idBodyLabel, idBody}, {idTouchLabel, idTouch}}) {
        putAt(item(name), x, y, names, row);
        putAt(item(box), x + names, y, across - names, box == idBody ? 200 : row);
        y += row + 4;
    }
    putAt(item(idLocked), x, y, names - 4, row);
    putAt(item(idGround), x + names, y, across - names, row);
    y += row + 4;
    const int half = (across - 4) / 2;
    for (const auto& [one, two] : {std::pair{idColor, idDaylight}, {idGroup, idBox}, {idDuplicate, idDelete}, {idLook, idCode}}) {
        putAt(item(one), x, y, half, row);
        putAt(item(two), x + half + 4, y, half, row);
        y += row + 4;
    }
    InvalidateRect(window_, nullptr, TRUE);
}

// ---- Which scene is open ----

void SceneWindow::useGame(const fs::path& game) {
    game_ = game;
    view_.reset();
    listed_.clear();
    fillScenes();
    layOut();
}

void SceneWindow::fillScenes() {
    scenes_ = game_.empty() ? std::vector<std::string>{} : modelNames(game_ / "scenes");
    const HWND list = item(idScenes);
    SendMessageW(list, CB_RESETCONTENT, 0, 0);
    SendMessageW(list, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Blank scene"));
    std::size_t now = 0;
    for (std::size_t i = 0; i < scenes_.size(); ++i) {
        SendMessageW(list, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(wide("Scene: " + scenes_[i]).c_str()));
        if (scenes_[i] == scene()) now = i + 1;
    }
    SendMessageW(list, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"New scene..."));
    SendMessageW(list, CB_SETCURSEL, now, 0);
}

void SceneWindow::open(const std::string& scene) {
    view_.reset();
    listed_.clear();
    if (!scene.empty()) {
        const HCURSOR before = SetCursor(LoadCursorW(nullptr, IDC_WAIT));
        try {
            view_ = std::make_unique<SceneView>(game_, scene, window_, [this] { return extras ? extras() : GameExtras{}; });
        } catch (const std::exception& error) {
            SetCursor(before);
            // Where the mistake is can only be seen in the code.
            const std::wstring text = L"This scene cannot be opened yet.\n\n" + wide(error.what()) + L"\n\nLook at the code of the scene?";
            const bool look = MessageBoxW(GetAncestor(window_, GA_ROOT), text.c_str(), L"Scene", MB_YESNO | MB_ICONWARNING) == IDYES;
            fillScenes();
            layOut();
            if (onOpened) onOpened();
            if (look && onCode) onCode(game_ / "scenes" / toPath(scene + ".txt"), "");
            return;
        }
        SetCursor(before);
        view_->onChange = [this] { changed_ = true; };
        view_->onMenu = [this](int x, int y) { menu_ = POINT{x, y}; }; // opened once the picture is done with the click
        view_->onTake = [this](const BuiltBlocks& blocks) { take_ = blocks; };
        const ShapeName& shape = shapes[static_cast<std::size_t>(std::max<LRESULT>(SendMessageW(item(idShape), CB_GETCURSEL, 0, 0), 0))];
        view_->buildShape = shape.shape;
        view_->ballWidth = shape.wide;
        view_->step = steps[static_cast<std::size_t>(std::max<LRESULT>(SendMessageW(item(idStep), CB_GETCURSEL, 0, 0), 0))].second;
        fillThings();
    }
    fillScenes();
    layOut();
    show();
    if (onOpened) onOpened();
    if (view_) SetFocus(static_cast<HWND>(view_->nativeWindow()));
}

void SceneWindow::addTo(GameExtras& all) const {
    if (view_ && view_->changed()) all.scenes[view_->scene()] = view_->text().text();
}

void SceneWindow::refresh() {
    fillScenes();
    if (!view_) return;
    view_->refresh();
    refill_ = true; // once it has read them
}

void SceneWindow::lookAtDisk() {
    if (view_) view_->lookAtDisk();
}

bool SceneWindow::mayLeave() {
    if (!changed()) return true;
    const int answer = MessageBoxW(GetAncestor(window_, GA_ROOT), wide("Save the changes to the scene " + scene() + "?").c_str(), L"Scene", MB_YESNOCANCEL | MB_ICONQUESTION);
    if (answer == IDCANCEL) return false;
    if (answer == IDYES) save();
    return answer == IDNO || !changed();
}

void SceneWindow::save() {
    if (!view_) return;
    const HWND focus = GetFocus();
    for (const int id : boxes) {
        if (focus == item(id)) use(id); // what is still being typed
    }
    view_->update(0);
    view_->save();
    if (onSaved) onSaved(view_->file());
    show();
}

// ---- Every frame ----

void SceneWindow::update() {
    if (!view_) return;
    view_->hold(GetKeyState(VK_CONTROL) < 0, GetKeyState(VK_SHIFT) < 0);
    view_->update();
    if (std::exchange(refill_, false)) fillThings();
    if (std::exchange(changed_, false)) show();
    if (const auto at = std::exchange(menu_, std::nullopt)) menuAt(at->x, at->y);
    if (const auto blocks = std::exchange(take_, std::nullopt)) saveBuilding(*blocks);
}

// What was built by hand becomes a file that can be put down again, and grow in landscapes.
void SceneWindow::saveBuilding(const BuiltBlocks& blocks) {
    std::vector<AskField> fields{{.label = "Name", .value = "house"}, {.kind = AskField::Kind::note, .label = std::to_string(blocks.size()) + " blocks. It goes in the folder structures of the game."}};
    const bool yes = ask(GetAncestor(window_, GA_ROOT), theme_.dark(), "Save as a building", fields, "Save", [&](const std::vector<AskField>& all) -> std::string {
        const std::string& name = all[0].value;
        if (const std::string problem = problemWithName(name); !problem.empty()) return problem;
        const fs::path file = game_ / "structures" / toPath(name + ".txt");
        if (fs::exists(file)) return "There is already a building named " + name;
        saveText(file, structureText(blocks));
        return "";
    });
    if (!yes) return;
    view_->place(std::nullopt);
    refresh();
    if (onSaved) onSaved(game_ / "structures" / toPath(fields[0].value + ".txt"));
}

bool SceneWindow::handles(MSG& message) {
    if (!view_ || !IsWindowVisible(window_) || (message.message != WM_KEYDOWN && message.message != WM_SYSKEYDOWN)) return false;
    const bool ctrl = GetKeyState(VK_CONTROL) < 0, shift = GetKeyState(VK_SHIFT) < 0;
    if (ctrl && message.wParam == 'S') {
        PostMessageW(window_, WM_COMMAND, idSave, 0);
        return true;
    }
    const HWND focus = GetFocus();
    if (isTextBox(focus)) {
        const auto box = std::find_if(boxes.begin(), boxes.end(), [&](int id) { return item(id) == focus; });
        if (box == boxes.end()) return false;
        if (message.wParam == VK_RETURN) {
            use(*box);
            return true;
        }
        if (message.wParam == VK_ESCAPE) {
            SetFocus(static_cast<HWND>(view_->nativeWindow())); // which puts it back as it was
            return true;
        }
        return false;
    }
    if (message.message != WM_KEYDOWN || SendMessageW(focus, CB_GETDROPPEDSTATE, 0, 0)) return false;
    if (ctrl && (message.wParam == 'Z' || message.wParam == 'Y')) {
        message.wParam == 'Z' && !shift ? view_->undo() : view_->redo();
        return true;
    }
    const bool lists = focus == item(idObjects) || focus == item(idThings);
    std::string name = keyName(message.wParam);
    for (const auto& [key, way] : {std::pair{VK_LEFT, "left"}, {VK_RIGHT, "right"}, {VK_UP, "up"}, {VK_DOWN, "down"}}) {
        if (static_cast<WPARAM>(key) == message.wParam && !lists) name = way;
    }
    if (name == "period" || name == "numperiod") name = "f";
    if (name.empty() || (name == "enter" && !view_->busy())) return false;
    // A key that is held down only counts for moving the camera.
    if ((message.lParam & (1 << 30)) != 0 && name != "left" && name != "right" && name != "up" && name != "down") return true;
    return view_->key(name, shift, ctrl);
}

// ---- The lists ----

void SceneWindow::fillThings() {
    things_ = view_->thingsToBuild();
    const auto others = thingsToPlace(game_, !view_->threeDirections());
    things_.insert(things_.end(), others.begin(), others.end());
    const HWND list = item(idThings);
    filling_ = true;
    SendMessageW(list, WM_SETREDRAW, FALSE, 0);
    SendMessageW(list, TVM_DELETEITEM, 0, reinterpret_cast<LPARAM>(TVI_ROOT));
    nodes_.clear();
    std::vector<std::pair<std::string, HTREEITEM>> groups;
    const auto add = [&](HTREEITEM under, const std::string& text) {
        std::wstring name = wide(text);
        TVINSERTSTRUCTW line{};
        line.hParent = under;
        line.hInsertAfter = TVI_LAST;
        line.item.mask = TVIF_TEXT;
        line.item.pszText = name.data();
        return reinterpret_cast<HTREEITEM>(SendMessageW(list, TVM_INSERTITEMW, 0, reinterpret_cast<LPARAM>(&line)));
    };
    for (std::size_t i = 0; i < things_.size(); ++i) {
        auto group = std::find_if(groups.begin(), groups.end(), [&](const auto& each) { return each.first == things_[i].group; });
        if (group == groups.end()) group = groups.insert(groups.end(), {things_[i].group, add(TVI_ROOT, things_[i].group)});
        nodes_[add(group->second, things_[i].title)] = i;
    }
    for (const auto& [name, node] : groups) SendMessageW(list, TVM_EXPAND, TVE_EXPAND, reinterpret_cast<LPARAM>(node));
    if (!groups.empty()) SendMessageW(list, TVM_ENSUREVISIBLE, 0, reinterpret_cast<LPARAM>(groups.front().second));
    SendMessageW(list, WM_SETREDRAW, TRUE, 0);
    filling_ = false;
}

void SceneWindow::fillObjects() {
    lines_.assign(1, 0);
    std::vector<std::string> names{"The scene itself"};
    const auto mark = [&](int heading) {
        const auto group = view_->text().get(heading, "group");
        return (group ? "  (in " + *group + ")" : "") + (view_->locked(heading) ? "  (locked)" : "");
    };
    for (const auto& section : view_->text().sections()) {
        if (section.kind != "object" && section.kind != "light") continue;
        lines_.push_back(section.line);
        names.push_back((section.name.empty() ? "(" + section.kind + " without a name)" : section.kind == "light" ? section.name + "  (light)" : section.name) + mark(section.line));
    }
    std::string all;
    for (const auto& name : names) all += name + "\n";
    const HWND list = item(idObjects);
    if (all != std::exchange(listed_, all)) {
        SendMessageW(list, WM_SETREDRAW, FALSE, 0);
        const LRESULT top = SendMessageW(list, LB_GETTOPINDEX, 0, 0);
        SendMessageW(list, LB_RESETCONTENT, 0, 0);
        for (const auto& name : names) SendMessageW(list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(wide(name).c_str()));
        SendMessageW(list, LB_SETTOPINDEX, static_cast<WPARAM>(top), 0);
        SendMessageW(list, WM_SETREDRAW, TRUE, 0);
        InvalidateRect(list, nullptr, TRUE);
    }
    const auto& chosen = view_->chosen();
    std::optional<std::size_t> first;
    bool seen = false;
    for (std::size_t i = 0; i < lines_.size(); ++i) {
        const bool wanted = i == 0 ? chosen.empty() : std::find(chosen.begin(), chosen.end(), lines_[i]) != chosen.end();
        if ((SendMessageW(list, LB_GETSEL, i, 0) > 0) != wanted) {
            SendMessageW(list, LB_SETSEL, wanted, static_cast<LPARAM>(i));
            if (wanted && !first) first = i;
        }
        RECT place{}, all_{};
        SendMessageW(list, LB_GETITEMRECT, i, reinterpret_cast<LPARAM>(&place));
        GetClientRect(list, &all_);
        if (wanted && place.top >= 0 && place.bottom <= all_.bottom) seen = true;
    }
    if (first && !seen) SendMessageW(list, LB_SETTOPINDEX, *first, 0);
}

// ---- The boxes ----

std::string SceneWindow::textIn(int id) const {
    std::wstring text(static_cast<std::size_t>(GetWindowTextLengthW(item(id))) + 1, L'\0');
    text.resize(static_cast<std::size_t>(GetWindowTextW(item(id), text.data(), static_cast<int>(text.size()))));
    const std::string all = narrow(text);
    const auto first = all.find_first_not_of(" \t");
    return first == std::string::npos ? "" : all.substr(first, all.find_last_not_of(" \t") - first + 1);
}

void SceneWindow::put(int id, const std::string& text) {
    shown_[id] = text;
    if (textIn(id) != text) SetWindowTextW(item(id), wide(text).c_str());
}

void SceneWindow::show() {
    if (!view_) return;
    filling_ = true;
    fillObjects();
    const SceneText& text = view_->text();
    const int at = target();
    const bool some = at > 0, light = some && text.kind(at) == "light";
    const auto get = [&](const std::string& key) { return text.get(at, key).value_or(""); };
    const bool model = some && view_->isModel(at), several = view_->chosen().size() > 1, free = some && !view_->locked(at);
    // A box that is being typed in keeps its text, except when something else was selected.
    static int before = -1;
    const bool other = std::exchange(before, at) != at;
    const auto fill = [&](int id, const std::string& value, bool on) {
        if (other || GetFocus() != item(id) || textIn(id) == shown_[id]) put(id, value);
        EnableWindow(item(id), on);
    };
    fill(idName, some ? text.name(at) : view_->scene(), free && !several);
    fill(idPosition, some ? vectorText(view_->position(), view_->threeDirections()) : "", free);
    fill(idTurnBox, some ? get("turn") : "", free && !light);
    SetWindowTextW(item(idSizeLabel), light ? L"Reach" : model ? L"Scale" : L"Size");
    std::string size = some ? get(light ? "reach" : model ? "scale" : "size") : "";
    if (some && size.empty()) size = light ? "8" : model ? "1" : vectorText(view_->size(), view_->threeDirections());
    fill(idSize, size, free);
    fill(idTouch, some ? get("when touched") : "", free && !light);

    const std::string body = lowercase(get("body"));
    const auto kind = std::find_if(bodies.begin(), bodies.end(), [&](const BodyKindName& each) { return body == each.value; });
    SendMessageW(item(idBody), CB_SETCURSEL, static_cast<WPARAM>(!some || kind == bodies.end() ? 0 : kind - bodies.begin()), 0);
    EnableWindow(item(idBody), free && !light);
    const std::string ground = lowercase(get("on ground"));
    const bool person = !get("controls").empty();
    SendMessageW(item(idGround), BM_SETCHECK, some && view_->hasGround() && (ground.empty() ? person : ground == "yes") ? BST_CHECKED : BST_UNCHECKED, 0);
    EnableWindow(item(idGround), free && view_->hasGround());
    SendMessageW(item(idLocked), BM_SETCHECK, some && view_->locked(at) ? BST_CHECKED : BST_UNCHECKED, 0);
    EnableWindow(item(idLocked), some);
    SetWindowTextW(item(idGroup), view_->grouped() ? L"Ungroup" : L"Group");
    EnableWindow(item(idGroup), several || view_->grouped());
    SetWindowTextW(item(idColor), some ? L"Color..." : L"Sky color...");
    EnableWindow(item(idColor), !some || (free && !model));
    EnableWindow(item(idDaylight), !some);
    for (const int id : {idDuplicate, idLook}) EnableWindow(item(id), some);
    EnableWindow(item(idDelete), some && (several || free));

    for (const int id : {idShapeLabel, idShape}) EnableWindow(item(id), view_->hasGround());
    EnableWindow(item(idSave), view_->changed());
    EnableWindow(item(idUndo), view_->canUndo());
    EnableWindow(item(idRedo), view_->canRedo());
    for (const auto& [id, tool] : {std::pair{idMove, SceneTool::move}, {idTurn, SceneTool::turn}, {idResize, SceneTool::resize}}) {
        SendMessageW(item(id), BM_SETCHECK, view_->tool() == tool ? BST_CHECKED : BST_UNCHECKED, 0);
    }
    if (!view_->placing()) SendMessageW(item(idThings), TVM_SELECTITEM, TVGN_CARET, 0);
    const std::string status = view_->status();
    if (textIn(idStatus) != status) SetWindowTextW(item(idStatus), wide(status).c_str());
    filling_ = false;
}

void SceneWindow::use(int id) {
    if (!view_ || !view_->selected() || filling_) return;
    const std::string now = textIn(id);
    if (now == shown_[id]) return;
    shown_[id] = now;
    const std::string size = view_->text().kind(target()) == "light" ? "reach" : textIn(idSizeLabel) == "Scale" ? "scale" : "size";
    if (id == idName) {
        if (!now.empty() && now.find_first_of("[]") == std::string::npos) view_->rename(now);
    } else if (id == idPosition) view_->moveTo(now);
    else if (id == idSize) {
        // Only what has the same kind of size.
        const std::string kind = view_->text().kind(target());
        const bool model = size == "scale";
        view_->setAll(size, now, [&](int heading) { return view_->text().kind(heading) == kind && view_->isModel(heading) == model; });
    } else view_->setAll(id == idTurnBox ? "turn" : "when touched", now, [&](int heading) { return view_->text().kind(heading) == "object"; });
    changed_ = true;
}

void SceneWindow::chooseColor(const std::string& key) {
    static std::array<COLORREF, 16> kept{};
    const int at = target();
    COLORREF start = RGB(204, 204, 204);
    if (const auto given = view_->text().get(at, key)) {
        Section section{.settings = {{key, *given, "", 0}}};
        try {
            const Color color = Fields(section).color(key, {});
            const auto part = [](float value) { return static_cast<BYTE>(std::lround(std::clamp(value, 0.0f, 1.0f) * 255)); };
            start = RGB(part(color.red), part(color.green), part(color.blue));
        } catch (const std::exception&) {
            // It starts with gray then.
        }
    }
    CHOOSECOLORW question{};
    question.lStructSize = sizeof(question);
    question.hwndOwner = GetAncestor(window_, GA_ROOT);
    question.rgbResult = start;
    question.lpCustColors = kept.data();
    question.Flags = CC_FULLOPEN | CC_RGBINIT;
    if (!ChooseColorW(&question)) return;
    char code[16];
    std::snprintf(code, sizeof(code), "#%02X%02X%02X", GetRValue(question.rgbResult), GetGValue(question.rgbResult), GetBValue(question.rgbResult));
    if (at > 0) return view_->setAll(key, code, [&](int heading) { return !view_->isModel(heading); });
    SceneText text = view_->text();
    text.set(at, key, code);
    view_->change(std::move(text));
}

// ---- Commands ----

void SceneWindow::menuAt(int x, int y) {
    const HWND picture = static_cast<HWND>(view_->nativeWindow());
    POINT at{x, y};
    ClientToScreen(picture, &at);
    const HMENU menu = CreatePopupMenu();
    const bool some = view_->selected().has_value();
    const auto line = [&](int id, const wchar_t* text, bool on = true) { AppendMenuW(menu, MF_STRING | (on ? 0u : MF_GRAYED), static_cast<UINT_PTR>(id), text); };
    line(idDuplicate, L"&Copy\tShift+D", some);
    line(idDelete, L"&Delete\tX", some);
    line(idLook, L"&Look at it\tF", some);
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    line(idAll, L"Select &all\tA");
    line(idBox, L"Select with a &box\tB");
    line(idGroup, view_->grouped() ? L"Un&group\tCtrl+Shift+G" : L"&Group\tCtrl+G", view_->grouped() || view_->chosen().size() > 1);
    line(idLocked, some && view_->locked(target()) ? L"Unloc&k" : L"Loc&k", some);
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    line(idMove, L"&Move\tG");
    line(idTurn, L"&Turn\tR");
    line(idResize, L"&Resize\tS");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    line(idCode, L"&See the code");
    line(idUndo, L"&Undo\tCtrl+Z", view_->canUndo());
    const int id = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, at.x, at.y, 0, window_, nullptr);
    DestroyMenu(menu);
    if (id != 0) command(id, 0);
}

void SceneWindow::command(int id, int notice) {
    if (id == idScenes) {
        if (notice != CBN_SELCHANGE) return;
        const auto line = static_cast<std::size_t>(std::max<LRESULT>(SendMessageW(item(idScenes), CB_GETCURSEL, 0, 0), 0));
        const std::string wanted = line > 0 && line <= scenes_.size() ? scenes_[line - 1] : "";
        const bool makes = line > scenes_.size();
        fillScenes(); // as it was, until it is sure
        if ((!makes && wanted == scene()) || !mayLeave()) return;
        if (makes) {
            if (onNew) onNew();
        } else open(wanted);
        return;
    }
    if (!view_ || filling_) return;
    if (std::find(boxes.begin(), boxes.end(), id) != boxes.end()) {
        if (notice == EN_KILLFOCUS) use(id);
        return;
    }
    const auto picture = [&] { SetFocus(static_cast<HWND>(view_->nativeWindow())); }; // so that the keys work
    switch (id) {
    case idSave: save(); break;
    case idUndo: view_->undo(); picture(); break;
    case idRedo: view_->redo(); picture(); break;
    case idMove: view_->setTool(SceneTool::move); picture(); break;
    case idTurn: view_->setTool(SceneTool::turn); picture(); break;
    case idResize: view_->setTool(SceneTool::resize); picture(); break;
    case idStep:
        if (notice == CBN_SELCHANGE) view_->step = steps[static_cast<std::size_t>(SendMessageW(item(idStep), CB_GETCURSEL, 0, 0))].second;
        break;
    case idShape:
        if (notice == CBN_SELCHANGE) {
            const ShapeName& shape = shapes[static_cast<std::size_t>(SendMessageW(item(idShape), CB_GETCURSEL, 0, 0))];
            view_->buildShape = shape.shape;
            view_->ballWidth = shape.wide;
            picture();
        }
        break;
    case idObjects:
        if (notice == LBN_SELCHANGE) {
            const HWND list = item(idObjects);
            const auto last = static_cast<std::size_t>(SendMessageW(list, LB_GETCARETINDEX, 0, 0));
            std::vector<int> chosen;
            for (std::size_t i = 1; i < lines_.size(); ++i) {
                if (i != last && SendMessageW(list, LB_GETSEL, i, 0) > 0) chosen.push_back(lines_[i]);
            }
            if (last > 0 && last < lines_.size() && SendMessageW(list, LB_GETSEL, last, 0) > 0) chosen.push_back(lines_[last]);
            view_->select(std::move(chosen));
        } else if (notice == LBN_DBLCLK) view_->frameSelected();
        break;
    case idBody:
        if (notice == CBN_SELCHANGE) view_->setAll("body", bodies[static_cast<std::size_t>(SendMessageW(item(idBody), CB_GETCURSEL, 0, 0))].value, [&](int heading) { return view_->text().kind(heading) == "object"; });
        break;
    case idGround:
        view_->stand(SendMessageW(item(idGround), BM_GETCHECK, 0, 0) == BST_CHECKED);
        break;
    case idLocked: view_->lock(!view_->locked(target())); break;
    case idGroup: view_->grouped() ? view_->ungroup() : view_->group(); picture(); break;
    case idBox: view_->boxSelect(); picture(); break;
    case idAll: view_->selectAll(); picture(); break;
    case idColor: chooseColor(view_->selected() ? "color" : "background"); break;
    case idDaylight: chooseColor("daylight"); break;
    case idDuplicate: view_->duplicate(); picture(); break;
    case idDelete: view_->remove(); picture(); break;
    case idLook: view_->frameSelected(); picture(); break;
    case idCode:
        if (onCode) {
            const auto& text = view_->text();
            onCode(view_->file(), target() > 0 ? text.kind(target()) + (text.name(target()).empty() ? "" : " " + text.name(target())) : "");
        }
        break;
    default: return;
    }
    changed_ = true;
}

LRESULT SceneWindow::receive(UINT message, WPARAM first, LPARAM second) {
    switch (message) {
    case WM_COMMAND: command(LOWORD(first), HIWORD(first)); return 0;
    case WM_NOTIFY: {
        const auto* news = reinterpret_cast<const NMHDR*>(second);
        if (const auto drawn = theme_.paintCheck(*news)) return *drawn;
        if (news->idFrom == idThings && news->code == TVN_SELCHANGEDW && !filling_ && view_) {
            const auto chosen = nodes_.find(reinterpret_cast<const NMTREEVIEWW*>(second)->itemNew.hItem);
            if (chosen != nodes_.end()) view_->place(things_[chosen->second]);
        }
        return 0;
    }
    case WM_MOUSEWHEEL:
        if (view_) view_->kernel().messages().publish(MouseWheelTurned{GET_WHEEL_DELTA_WPARAM(first) / double{WHEEL_DELTA}});
        return 0;
    case WM_ERASEBKGND: {
        RECT area{};
        GetClientRect(window_, &area);
        FillRect(reinterpret_cast<HDC>(first), &area, theme_.back());
        return 1;
    }
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN:
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORLISTBOX: {
        const HBRUSH brush = theme_.paint(message, reinterpret_cast<HDC>(first));
        return brush ? reinterpret_cast<LRESULT>(brush) : DefWindowProcW(window_, message, first, second);
    }
    case WM_SIZE:
        if (font_) layOut();
        return 0;
    default: return DefWindowProcW(window_, message, first, second);
    }
}

LRESULT CALLBACK SceneWindow::handle(HWND window, UINT message, WPARAM first, LPARAM second) {
    if (message == WM_NCCREATE) {
        auto* made = static_cast<SceneWindow*>(reinterpret_cast<const CREATESTRUCTW*>(second)->lpCreateParams);
        made->window_ = window;
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(made));
    }
    auto* self = reinterpret_cast<SceneWindow*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (!self) return DefWindowProcW(window, message, first, second);
    // Errors must not travel through Windows' own code, so they are shown here.
    try {
        return self->receive(message, first, second);
    } catch (const std::exception& error) {
        MessageBoxW(window, wide(error.what()).c_str(), L"Something went wrong", MB_OK | MB_ICONWARNING);
        return 0;
    }
}

} // namespace accursed
