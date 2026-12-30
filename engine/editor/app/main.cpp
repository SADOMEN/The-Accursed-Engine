// Made by AI
// The Accursed Engine's window. It opens on a blank scene, with a bar of places to go to:
// the models, the code, and a world to try it all in.
//
//   accursed_engine.exe                 works on the game it had open last
//   accursed_engine.exe <game folder>   works on that game
//
// To add a place: give it a name in Place, a button in open(), its controls in showLayer(),
// where they go in layOut(), and a line in command() that calls go().
//
// What the buttons do to a model is in model_editor.cpp, and what the mouse
// does in the picture is in viewport.cpp.

#include <windows.h>

#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cwchar>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "accursed/editor/game_maker.hpp"
#include "accursed/editor/test_view.hpp"
#include "accursed/editor/viewport.hpp"
#include "accursed/log/log.hpp"
#include "accursed/game/packing.hpp"
#include "accursed/physics/physics.hpp"
#include "accursed/project/importers.hpp"
#include "accursed/project/paint_layers.hpp"
#include "accursed/rendering/image_file.hpp"
#include "ask_dialog.hpp"
#include "code_window.hpp"
#include "keys.hpp"
#include "scene_window.hpp"
#include "theme.hpp"
#include "wide_text.hpp"

// Modern-looking buttons and lists.
#pragma comment(linker, "\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

using namespace accursed;
namespace fs = std::filesystem;

namespace {

// The colours offered at first. "More colors" makes any other.
constexpr std::array<COLORREF, 24> palette{
    RGB(255, 255, 255), RGB(201, 209, 220), RGB(139, 144, 156), RGB(74, 79, 92),   RGB(34, 36, 43),    RGB(94, 62, 40),
    RGB(138, 90, 52),   RGB(169, 130, 90),  RGB(216, 164, 127), RGB(240, 205, 175), RGB(219, 64, 64),   RGB(242, 140, 40),
    RGB(226, 179, 60),  RGB(250, 226, 105), RGB(93, 165, 72),   RGB(48, 105, 62),   RGB(88, 198, 217),  RGB(63, 143, 181),
    RGB(59, 74, 122),   RGB(60, 100, 210),  RGB(140, 90, 191),  RGB(194, 75, 110),  RGB(237, 140, 178), RGB(20, 60, 60)};

enum Id : int {
    idKind = 100, // one for each mode
    idBases = 200, idNew, idModels, idOpen, idEmpty = 220, idGame,
    idName = 204, idSave, idParts, idAdd, idCopy, idMirror, idDelete, idPartName,
    idMove = 300, idResize, idPaint, idUndo, idRedo, idStep,
    idCorner, idFront, idSide, idTop, idCompare, idPlay,
    idRotate, idGrid, idShape, idEditShape, idPoints, idEdges, idFaces, idExtrude, idInset, idLoopCut, idSubdivide,
    idShapeLayer = 350, idSkinLayer, idBrush, idErase, idFill, idPick, idBrushSize, idStrength, idSoft, idBothSides, idGuides,
    idDetail, idClearSkin, idSheet, idInsertGrid, idRemoveGrid, idGridFaces, idGridWidth, idGridHeight,
    idGlow, idGlowStrength, idGlowReach, idDarkness,
    idRigLayer, idParent, idGuess, idClip,
    idJoint = 380, // three boxes
    idFacing = 384, // three boxes
    idType = 477, idTogether,
    idGoScene = 480, idGoModels, // the others in the bar are idCode, idTest and idPlay
    idCode = 390, idTest, idSound, idVolume, idCaptions, idRange,
    idNumbers = 400, // nine boxes: position, size and turn
    idAnimateLayer = 420, idBend, idMoveJoints, idAttach, idStraight, idRole, idJointTop, idJointMiddle, idJointBottom, idJointUsual, idPoseHelp, idClipNote,
    idAnimation = 440, idAnimationName, idAnimationSave, idLength, idRepeat, idKeys, idKeyCopy, idKeyPaste, idKeyDelete, idKeyStraight,
    idPlayClip, idTimeline, idKeyBefore, idKeyAfter, idTime, idBending, idChain, idMenuJoin, idMenuBend, // and the next two
    idMenuBendLast = idMenuBend + 2,
    idMenuSplit = 464, // plus the number of joints, up to mostSplit
    idColors = 500,  // the palette
    idMoreColors = 600,
    idTransparency = 605, idTransparencyNumber,
    // Only in menus, or on keys.
    idMenuMove = 700, idMenuRotate, idMenuScale, idMenuDuplicate, idMenuAll, idMenuNone, idMenuBox, idMenuFrame, idMenuFrameAll, idPerspective,
    idRename, idMenuColor, idFillHere, idPickHere, idGridHere, idGridEvery, idBesideThis, idShowFile, idSettings, idDark, idPartCode, idSavedCode, idControls,
    idFaceCopy, idFacePaste, idFaceToMatching,
    idMenuAdd = 750, // one for each shape
    idMenuGlow = 780, // one for each kind
    idMenuMoveTo = 790, // one for each mode
    idMainMenu = 796, idExport,
    idPaintShape = 601, idFaceTurn, idFaceFlip, idFaceFlipDown,
    idLayers = 610, idLayerNew, idLayerCopy, idLayerMerge, idLayerDelete, idLayerUp, idLayerDown, idLayerName, idLayerShown, idLayerStrength,
    idMaterial, idHeight, idPattern, idStamp, idStampSave,
    idBevel = 640, idKnife, idMerge, idMergeClose, idSeparate, idJoin, idSmooth, idLiveMirror, idSculpt, idSculptTool, idSculptSize, idDetailMore, idImport,
    idNoMirror = 660, idHalvesAlike, idCopyAlike, // in the order of the list
    idKeysPage = 670, idPhysicsPage, idSubstance, idSoftness, idSpringsBack, idWobble, // three sliders, and then their numbers
    idSoftnessNumber, idSpringsBackNumber, idWobbleNumber, idHold, idFall, idHitFrom, idHitTime, idHitSpeed,
    idPaintPage, idSoftWhat, idSoftAmount, idSoftStrength, idSoftAmountNumber, idSoftStrengthNumber, idSoftSize, idSoftSmooth, idSoftBothSides, idSoftFill, idSoftClear, idRipples,
    idMenuTest = 800  // one for each world to view, and then one for each scene
};

constexpr std::array<std::pair<const wchar_t*, double>, 5> steps{
    {{L"1/16 block", 1.0 / 16}, {L"1/8 block", 1.0 / 8}, {L"1/4 block", 1.0 / 4}, {L"1/2 block", 1.0 / 2}, {L"Free", 0}}};

// The slider for the volume of a sound, which is how many meters away it can be heard.
constexpr std::array<const char*, 3> mirrorNames{"No live mirror", "Both halves alike", "Copy on other side"};
constexpr std::array<std::pair<const char*, int>, 5> sculptSizes{{{"Small brush", 30}, {"Medium brush", 60}, {"Large brush", 110}, {"Huge brush", 200}, {"Tiny brush", 15}}}; // pixels
constexpr std::array<const char*, 2> softNames{"How soft: 0 firm, 100 softest", "How much it wobbles"}; // in the order of SoftBrush::What
constexpr std::array<int, 10> layerStrengths{100, 90, 80, 70, 60, 50, 40, 30, 20, 10}; // percent
constexpr int mostVolume = 60, volumeSteps = 2; // steps in each meter

constexpr std::array<const char*, 3> bendings{"Each joint on its own", "Together, like a fist", "In a wave, like a fish tail"}; // as in Bending
constexpr std::array<const char*, 3> holdNames{"Stiff, as in the animation", "Springy, swings back", "Loose, hangs down"}; // as in Hold
constexpr std::array<const char*, 6> hitNames{"Nothing", "Ball from above", "Ball from the front", "Ball from the back", "Ball from the left", "Ball from the right"}; // as in Happening::Hit
constexpr int substanceStep = 5; // of the sliders that go from 0 to 100
constexpr int barHeight = 38; // pixels on an ordinary screen
constexpr int mostSplit = 12; // joints to split a part into
constexpr double timeStep = 0.05; // seconds between two places of the slider in the animate layer

constexpr int glowKinds = static_cast<int>(Glow::back) + 1;
constexpr std::array<int, 7> brushSizes{1, 2, 3, 4, 8, 16, 32};
constexpr std::array<int, 5> strengths{100, 75, 50, 25, 10}; // percent

std::string trimmed(const std::string& text) {
    const auto first = text.find_first_not_of(" \t");
    return first == std::string::npos ? "" : text.substr(first, text.find_last_not_of(" \t") - first + 1);
}

COLORREF toWindows(const Color& color) {
    const auto part = [](float value) { return static_cast<BYTE>(std::lround(std::clamp(value, 0.0f, 1.0f) * 255)); };
    return RGB(part(color.red), part(color.green), part(color.blue));
}

Color fromWindows(COLORREF color) {
    return {GetRValue(color) / 255.0f, GetGValue(color) / 255.0f, GetBValue(color) / 255.0f};
}

fs::path programFolder() {
    std::vector<wchar_t> file(32768);
    GetModuleFileNameW(nullptr, file.data(), static_cast<DWORD>(file.size()));
    return fs::path(file.data()).parent_path();
}

fs::path documents() {
    wchar_t* path = nullptr;
    const fs::path folder = SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &path)) ? fs::path(path) : programFolder();
    CoTaskMemFree(path);
    return folder;
}

bool isGame(const fs::path& folder) {
    std::error_code problem;
    return !folder.empty() && fs::exists(folder / "game.txt", problem);
}

// What the editor remembers, in a small file next to the program.
struct Settings {
    fs::path game; // the one that was open last
    bool dark = true, captions = true;

    static fs::path file() { return programFolder() / "editor-settings.txt"; }

    static Settings read() {
        Settings settings;
        std::ifstream from(file());
        for (std::string line; std::getline(from, line);) {
            const auto equals = line.find('=');
            if (equals == std::string::npos) continue;
            const std::string name = trimmed(line.substr(0, equals)), value = trimmed(line.substr(equals + 1));
            if (name == "game" && isGame(toPath(value))) settings.game = toPath(value);
            if (name == "dark") settings.dark = value != "no";
            if (name == "captions") settings.captions = value != "no";
        }
        return settings;
    }

    // Where the program's own folder cannot be written to, nothing is remembered.
    void write() const {
        std::ofstream to(file());
        if (!game.empty()) to << "game = " << toText(game) << "\n";
        to << "dark = " << (dark ? "yes" : "no") << "\n";
        to << "captions = " << (captions ? "yes" : "no") << "\n";
    }
};

// The same for a model from another program.
fs::path askForModel(HWND window) {
    std::string endings;
    for (const auto& [ending, importer] : modelImporters()) endings += (endings.empty() ? "*" : ";*") + ending;
    std::wstring filter = wide("Models (" + endings + ")") + L'\0' + wide(endings) + L'\0';
    std::vector<wchar_t> file(32768);
    OPENFILENAMEW question{};
    question.lStructSize = sizeof(question);
    question.hwndOwner = window;
    question.lpstrFilter = filter.c_str();
    question.lpstrFile = file.data();
    question.nMaxFile = static_cast<DWORD>(file.size());
    question.lpstrTitle = L"Choose a model from another program";
    question.Flags = OFN_FILEMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
    return GetOpenFileNameW(&question) ? fs::path(file.data()) : fs::path();
}

// Empty when the person cancels.
fs::path askForGame(HWND window) {
    std::vector<wchar_t> file(32768);
    OPENFILENAMEW question{};
    question.lStructSize = sizeof(question);
    question.hwndOwner = window;
    question.lpstrFilter = L"Game (game.txt)\0game.txt\0";
    question.lpstrFile = file.data();
    question.nMaxFile = static_cast<DWORD>(file.size());
    question.lpstrTitle = L"Choose the game.txt of the game to make models for";
    question.Flags = OFN_FILEMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
    return GetOpenFileNameW(&question) ? fs::path(file.data()).parent_path() : fs::path();
}

class EditorWindow {
    // What fills the window under the bar.
    enum class Place { scene, models, code, world };
    static constexpr std::array<std::pair<int, const char*>, 4> layerNames{{{idShapeLayer, "Model"}, {idSkinLayer, "Texture"}, {idRigLayer, "Rig"}, {idAnimateLayer, "Animate"}}};

public:
    // The game may be empty. Then one is asked for when it is needed.
    explicit EditorWindow(fs::path game, Settings settings) : game_(std::move(game)), settings_(std::move(settings)) {
        open();
        theme_.use(settings_.dark, window_);
        kernel_.add(makePlatform({.width = 400, .height = 300, .inside = window_}));
        kernel_.add(std::make_unique<WorldModule>(EnvironmentChoice{.environment = "3D"}));
        kernel_.add(makePhysics());
        kernel_.add(makeRendering());
        kernel_.start();
        view_ = std::make_unique<Viewport>(kernel_, editor_);
        view_->onChange = [this] { showModel(); };
        view_->onSoftChange = [this] { physicsUndo_.push_back(true), physicsRedo_.clear(); };
        view_->onMenu = [this](int x, int y) { menuAt_ = {x, y}; }; // opened once the picture is done with the click
        layOut();
        showGames();
        scene_ = std::make_unique<SceneWindow>(settings_.dark, window_);
        scene_->extras = [this] {
            GameExtras result;
            addOpenModel(result);
            return result;
        };
        scene_->onOpened = [this] { go(Place::scene); };
        scene_->onNew = [this] { newScene(); };
        scene_->onCode = [this](const fs::path& file, const std::string& heading) {
            if (scene_->isOpen() && !scene_->mayLeave()) return; // the code is about what is saved
            code().show(file, heading);
        };
        scene_->onSaved = [this](const fs::path&) {
            if (code_) code_->refresh();
        };
        scene_->useGame(game_);
        chooseKind(0);
        go(Place::scene);
        remember();
        ShowWindow(window_, SW_SHOW);
    }
    ~EditorWindow() {
        test_.reset();
        scene_.reset();
        view_.reset(); // before the modules it uses stop
        if (window_) SetWindowLongPtrW(window_, GWLP_USERDATA, 0);
        if (pictures_) ImageList_Destroy(pictures_);
    }
    EditorWindow(const EditorWindow&) = delete;
    EditorWindow& operator=(const EditorWindow&) = delete;

    void run() {
        const std::array<ACCEL, 7> keys{{{FVIRTKEY, VK_F2, idRename},
                                         {FVIRTKEY | FCONTROL, 'S', idSave},
                                         {FVIRTKEY | FCONTROL, 'Z', idUndo},
                                         {FVIRTKEY | FCONTROL, 'Y', idRedo},
                                         {FVIRTKEY | FCONTROL, 'D', idCopy},
                                         {FVIRTKEY | FCONTROL, 'M', idMirror},
                                         {FVIRTKEY, VK_DELETE, idDelete}}};
        const HACCEL shortcuts = CreateAcceleratorTableW(const_cast<ACCEL*>(keys.data()), static_cast<int>(keys.size()));
        while (!done_) {
            MSG message;
            while (!done_ && PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
                if (placeKey(message)) continue;
                if (code_ && code_->handles(message)) continue;
                if (editsScene() && !test_ && scene_->handles(message)) continue;
                if (testKey(message)) continue;
                // While typing, Delete and Ctrl+Z belong to the text box.
                const bool typing = typingIn(GetFocus());
                if (!typing && menuKey(message)) continue;
                if (!typing && pictureKey(message)) continue;
                const bool saving = message.message == WM_KEYDOWN && message.wParam == 'S';
                if ((!typing || saving) && TranslateAcceleratorW(window_, shortcuts, &message)) continue;
                if (IsDialogMessageW(window_, &message)) continue;
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
            logBeat();
            if (IsIconic(window_)) Sleep(20);
            else if (test_) runTest();
            else if (place_ == Place::code) MsgWaitForMultipleObjects(0, nullptr, FALSE, 50, QS_ALLINPUT); // nothing moves there
            else if (editsScene()) scene_->update();
            else {
                kernel_.update(1.0 / 60);
                const double now = kernel_.get<Platform>().secondsSinceStart();
                view_->advance(std::min(now - std::exchange(shownAt_, now), 0.1));
                if (view_->playing()) showTime();
            }
            if (const auto at = std::exchange(menuAt_, std::nullopt); at && !test_) {
                POINT point{at->first, at->second};
                ClientToScreen(static_cast<HWND>(kernel_.get<Platform>().nativeWindow()), &point);
                showMenu(point);
            }
        }
        DestroyAcceleratorTable(shortcuts);
    }

private:
    // Gives a key to the picture. True when it was used there.
    bool pictureKey(const MSG& message) {
        const bool alt = message.message == WM_SYSKEYDOWN;
        if (message.message != WM_KEYDOWN && !alt) return false;
        if ((place_ != Place::scene && place_ != Place::models) || editsScene()) return false;
        if (SendMessageW(GetFocus(), CB_GETDROPPEDSTATE, 0, 0)) return false; // choosing from an open list
        const std::string name = keyName(message.wParam);
        const bool busy = view_->busy(), held = (message.lParam & (1 << 30)) != 0;
        if (name.empty()) return busy && !alt;
        if (held && name != "backspace") return busy;
        const auto down = [](int key) { return GetKeyState(key) < 0; };
        return view_->key(name, down(VK_SHIFT), down(VK_CONTROL), alt);
    }

    // ---- Menus ----

    // The menu key, or Shift+F10, opens the menu of the picture where the mouse is.
    bool menuKey(const MSG& message) {
        const bool pressed = (message.message == WM_KEYDOWN && message.wParam == VK_APPS) ||
                             (message.message == WM_SYSKEYDOWN && message.wParam == VK_F10 && GetKeyState(VK_SHIFT) < 0);
        if (!pressed || view_->busy() || view_->painting() || (place_ != Place::scene && place_ != Place::models) || editsScene()) return false;
        const HWND picture = static_cast<HWND>(kernel_.get<Platform>().nativeWindow());
        RECT area{};
        GetClientRect(picture, &area);
        POINT point{};
        GetCursorPos(&point);
        ScreenToClient(picture, &point);
        if (PtInRect(&area, point)) view_->selectAt(point.x, point.y);
        else point = {area.right / 2, area.bottom / 2};
        menuAt_ = {point.x, point.y};
        return true;
    }

    // Puts a menu together. What a line does is in command(), under its id.
    class Menu {
    public:
        Menu() : menu_(CreatePopupMenu()) {}
        ~Menu() {
            if (menu_) DestroyMenu(menu_);
        }
        Menu(const Menu&) = delete;
        Menu& operator=(const Menu&) = delete;

        // The letter after & chooses the line. The key that does the same is shown at the right.
        Menu& line(int id, const std::string& text, const std::string& key = "", bool on = true, bool checked = false) {
            AppendMenuW(menu_, MF_STRING | (on ? 0u : MF_GRAYED) | (checked ? MF_CHECKED : 0u), static_cast<UINT_PTR>(id), wide(key.empty() ? text : text + "\t" + key).c_str());
            return *this;
        }
        Menu& title(const std::string& text) {
            std::string shown;
            for (const char letter : text) shown += letter == '&' ? "&&" : std::string(1, letter);
            AppendMenuW(menu_, MF_STRING | MF_DISABLED, 0, wide(shown).c_str());
            return gap();
        }
        Menu& gap() {
            AppendMenuW(menu_, MF_SEPARATOR, 0, nullptr);
            return *this;
        }
        Menu& more(const std::string& text, Menu& inside) {
            AppendMenuW(menu_, MF_POPUP, reinterpret_cast<UINT_PTR>(std::exchange(inside.menu_, nullptr)), wide(text).c_str());
            return *this;
        }
        // The id of the chosen line, or 0.
        [[nodiscard]] int ask(HWND window, POINT at) const {
            return TrackPopupMenu(menu_, TPM_RETURNCMD | TPM_RIGHTBUTTON, at.x, at.y, 0, window, nullptr);
        }

    private:
        HMENU menu_;
    };

    // Ways to make a chain of joints, such as a tail.
    void addChainLines(Menu& menu) {
        const auto* part = editor_.selectedPart();
        const std::size_t count = editor_.selection().size();
        Menu split;
        for (int i = 2; i <= mostSplit; ++i) split.line(idMenuSplit + i, std::to_string(i) + " joints");
        if (count == 1) menu.more("Split " + part->name + " in&to", split);
        else menu.line(idMenuSplit, "Split in&to joints", "", false);
        menu.line(idMenuJoin, count > 1 ? "Make a &chain of these " + std::to_string(count) + " parts" : "Make a &chain of the selected parts", "", count > 1);
    }

    void choose(const Menu& menu, POINT at) {
        if (const int id = menu.ask(window_, at)) SendMessageW(window_, WM_COMMAND, static_cast<WPARAM>(id), 0);
    }

    // The menu for whatever is selected, in the way of the current layer.
    void showMenu(POINT at) {
        POINT inPicture = at;
        RECT picture{};
        GetClientRect(static_cast<HWND>(kernel_.get<Platform>().nativeWindow()), &picture);
        ScreenToClient(static_cast<HWND>(kernel_.get<Platform>().nativeWindow()), &inPicture);
        const bool here = PtInRect(&picture, inPicture); // and not on a list
        clicked_ = inPicture;
        const auto* part = editor_.selectedPart();
        const std::size_t count = editor_.selection().size(), all = editor_.model().parts.size();
        Menu menu, add, look, layers;
        for (const auto& [id, name] : layerNames) layers.line(id, name, "", true, id == layer());
        std::string used; // the letters that already choose a shape
        for (std::size_t i = 0; i < shapeKinds().size(); ++i) {
            std::string name = shapeKinds()[i].name;
            for (std::size_t k = 0; k < name.size(); ++k) {
                const char letter = name[k] >= 'A' && name[k] <= 'Z' ? static_cast<char>(name[k] + 32) : name[k];
                if (letter == ' ' || used.find(letter) != std::string::npos) continue;
                used += letter;
                name.insert(k, "&");
                break;
            }
            add.line(idMenuAdd + static_cast<int>(i), name);
        }
        look.line(idFront, "&Front", "Num 1").line(idSide, "&Side", "Num 3").line(idTop, "&Top", "Num 7").line(idCorner, "&Corner").gap();
        look.line(idPerspective, "&Perspective", "Num 5", true, !view_->orbit().flat);
        if (place_ == Place::scene) {
            menu.title("Blank scene");
            menu.line(idGoModels, "&Models").more("Models, in the la&yer", layers).line(idCode, "&Code", "Shift+F11");
            menu.line(idTest, "View in ed&itor", "F5").line(idPlay, "&Play game", "", !game_.empty()).gap();
            menu.line(idMenuFrameAll, "Loo&k from the start again", "Home").more("&View", look);
            choose(menu, at);
            return;
        }
        look.line(idGrid, "Floor &grid", "", true, view_->gridShown());

        if (view_->paintingSkins()) {
            const bool box = part && isCuboid(*part), grid = view_->activeGrid().has_value();
            menu.title(part ? "Skin of " + part->name : "Skin");
            menu.line(idPickHere, "&Pick this color", "", part && here).line(idFillHere, "&Fill here", "", part && here).gap();
            menu.line(idFaceCopy, "&Copy this face", "Ctrl+C", part && here).line(idFacePaste, "Pas&te on this face", "Ctrl+V", part && here && view_->canPaste());
            menu.line(idFaceToMatching, "Put this face on all that &match", "", part && here);
            menu.line(idFaceTurn, "Tu&rn the paint of this face", "R", part && here).line(idFaceFlip, "Flip it left to ri&ght", "F", part && here).line(idFaceFlipDown, "Flip it &upside down", "Shift+F", part && here).gap();
            menu.line(idBrush, "&Brush", "B", true, view_->skinTool == SkinTool::brush).line(idErase, "&Erase", "E", true, view_->skinTool == SkinTool::erase).gap();
            Menu glow;
            for (int i = 0; i < glowKinds; ++i) glow.line(idMenuGlow + i, glowName(static_cast<Glow>(i)), "", true, static_cast<int>(view_->glow) == i);
            const std::size_t sheetCount = part ? layerCount(*part) : 0;
            Menu sheets;
            sheets.line(idLayerNew, "&New layer", "", part && sheetCount < mostPaintLayers).line(idLayerCopy, "&Copy this layer", "", part && sheetCount < mostPaintLayers);
            sheets.line(idLayerUp, "Move it &up", "", view_->layer() + 1 < sheetCount).line(idLayerDown, "Move it &down", "", view_->layer() > 0);
            sheets.line(idLayerMerge, "&Merge with the one below", "", view_->layer() > 0).line(idLayerDelete, "De&lete this layer", "", sheetCount > 1);
            menu.more("L&ayers of paint", sheets);
            menu.line(idStampSave, "Keep this face as a sta&mp...", "", part && here && !game_.empty());
            menu.more("G&low of the paint", glow).line(idDarkness, "See it in the &dark", "", true, view_->darkShown()).gap();
            menu.line(idGridHere, "&Insert grid on this face", "", part && here && !box && !grid).line(idGridEvery, "Insert grid on e&very face", "", part && here && !box);
            menu.line(idRemoveGrid, "&Remove this grid", "", grid).gap();
            menu.line(idBothSides, "Paint both &sides", "", true, view_->bothSides).line(idGuides, "&Guides", "", true, view_->guidesShown());
            menu.line(idClearSkin, "Clear s&kin", "", part && (part->skin || part->gridSkin)).gap();
            menu.more("&View", look).line(idMenuFrame, "&Look at it", ".", part).gap().more("La&yer", layers);
        } else if (view_->editingRig()) {
            const RigTool tool = view_->rigTool();
            menu.title(part ? "Rig of " + part->name : "Rig");
            menu.line(idGuess, "&Rig it for me", "", all > 0).line(idStraight, "&Stand straight", "", view_->bent() || view_->previewing()).gap();
            menu.line(idBend, "&Bend parts", "", true, tool == RigTool::bend).line(idMoveJoints, "&Move joints", "", true, tool == RigTool::joint).line(idAttach, "&Attach", "", true, tool == RigTool::attach).gap();
            addChainLines(menu);
            Menu bend;
            for (int i = 0; i < static_cast<int>(bendings.size()); ++i) bend.line(idMenuBend + i, bendings[static_cast<std::size_t>(i)], "", true, part && static_cast<int>(view_->bending()) == i);
            if (part) menu.more("How they be&nd", bend);
            menu.gap();
            menu.line(idJointUsual, "&Usual place for its joint", "", part).line(idPartCode, "See its c&ode", "", part).gap();
            menu.more("&View", look).line(idMenuFrame, "&Look at it", ".", part).gap().more("La&yer", layers);
        } else if (view_->animating()) {
            menu.title("Animation at " + number(view_->time()) + " seconds");
            menu.line(idPlayClip, view_->playing() ? "&Stop" : "&Play", "Space", all > 0).gap();
            menu.line(idKeyCopy, "&Copy pose", "", all > 0).line(idKeyPaste, "Paste p&ose", "", !copied_.empty()).line(idKeyStraight, "Stand s&traight here", "", !view_->clips.clip().joints.empty()).gap();
            menu.line(idKeyDelete, "&Delete key", "Delete", keyHere()).gap();
            menu.more("&View", look).line(idMenuFrame, "&Look at it", ".", part).gap().more("La&yer", layers);
        } else if (view_->editingShape()) {
            const Element element = view_->element();
            const bool chosen = view_->elementsSelected() > 0, face = element == Element::face;
            const std::array<const char*, 3> names{"point", "edge", "face"};
            const std::string name = names[static_cast<std::size_t>(element)];
            const std::size_t some = view_->elementsSelected();
            menu.title(some == 0 ? "Nothing selected" : std::to_string(some) + " " + name + (some == 1 ? "" : "s"));
            menu.line(idExtrude, "&Extrude", "E", chosen && element != Element::point);
            menu.line(idInset, "&Inset", "I", chosen && face).line(idLoopCut, "&Loop cut", "Ctrl+R").line(idSubdivide, "Subdi&vide", "", chosen && face);
            menu.line(idBevel, "&Bevel", "Ctrl+B", chosen).line(idKnife, "&Knife", "K");
            menu.line(idMerge, "Merge to one poin&t", "M", chosen).line(idMergeClose, "Merge points that nearly touc&h").line(idSeparate, "Make this a part of its o&wn", "P", chosen);
            menu.line(idGridFaces, "Insert &grid", "", chosen && face).gap();
            menu.line(idMenuMove, "&Move", "G", chosen).line(idMenuRotate, "&Rotate", "R", chosen).line(idMenuScale, "&Scale", "S", chosen).gap();
            menu.line(idPoints, "&Points", "1", true, element == Element::point).line(idEdges, "E&dges", "2", true, element == Element::edge);
            menu.line(idFaces, "&Faces", "3", true, face).gap();
            menu.line(idMenuAll, "Select &all", "A").line(idMenuFrame, "L&ook at it", ".", chosen).more("&View", look).gap();
            menu.line(idEditShape, "&Done editing", "Tab").line(idDelete, "Delete", "X", chosen);
        } else if (part) {
            menu.title(count == 1 ? part->name : std::to_string(count) + " parts");
            menu.line(idEditShape, "&Edit shape", "Tab").line(idSkinLayer, "&Paint its skin").line(idRigLayer, "Ri&g it").line(idMenuColor, "Use the &color").gap();
            menu.line(idMenuMove, "&Move", "G").line(idMenuRotate, "&Rotate", "R").line(idMenuScale, "&Scale", "S").gap();
            Menu alike;
            for (int i = 0; i < 3; ++i) alike.line(idNoMirror + i, mirrorNames[static_cast<std::size_t>(i)], "", true, mirrorNow() == i);
            menu.line(idSculpt, "Sc&ulpt", "", true, view_->sculpting()).line(idSmooth, "Smoot&h", "", true, part->smooth).more("Li&ve mirror", alike);
            menu.line(idMenuDuplicate, "&Duplicate", "Shift+D").line(idMirror, "M&irror", "Ctrl+M").line(idJoin, "&Join", "Ctrl+J", count > 1).line(idRename, "Re&name", "F2").more("&Add", add).gap();
            menu.line(idMenuAll, "Select a&ll", "A").line(idMenuFrame, "Loo&k at it", ".").more("&View", look).gap();
            menu.line(idPartCode, "See its c&ode").more("La&yer", layers).gap();
            menu.line(idDelete, "Delete", "X", count < all);
        } else {
            menu.title(all == 0 ? "Empty scene" : "Nothing selected");
            menu.more("&Add", add).line(idImport, "&Import a model...").gap();
            menu.line(idMenuAll, "Select a&ll", "A", all > 0).line(idMenuBox, "&Box select", "B", all > 0).gap();
            menu.line(idMenuFrameAll, "Loo&k at everything", "Home").more("&View", look).more("La&yer", layers).gap();
            menu.line(idTest, "View in ed&itor", "F5").line(idCode, all == 0 ? "See the game's c&ode" : "See the c&ode", "Shift+F11");
        }
        choose(menu, at);
    }

    // A right click on one of the lists. (-1, -1) means that a key asked for it.
    bool listMenu(HWND list, POINT at) {
        if (list == item(idParts) && !editor_.model().parts.empty()) {
            POINT inside = at;
            ScreenToClient(list, &inside);
            if (at.x == -1 && at.y == -1) {
                inside = {8, 8};
                at = inside;
                ClientToScreen(list, &at);
            } else if (const auto line = SendMessageW(list, LB_ITEMFROMPOINT, 0, MAKELPARAM(inside.x, inside.y)); HIWORD(line) == 0) {
                if (!editor_.isSelected(LOWORD(line))) editor_.select(static_cast<std::size_t>(LOWORD(line)));
                view_->refresh();
                showModel();
            }
            // Opened once the picture shows what is selected.
            ScreenToClient(static_cast<HWND>(kernel_.get<Platform>().nativeWindow()), &at);
            menuAt_ = {at.x, at.y};
            return true;
        }
        if (list == item(idModels)) {
            const auto line = SendMessageW(list, LVM_GETNEXTITEM, static_cast<WPARAM>(-1), LVNI_SELECTED);
            if (line < 0) return true;
            if (at.x == -1 && at.y == -1) {
                at = {8, 8};
                ClientToScreen(list, &at);
            }
            Menu menu;
            menu.title(saved_.at(static_cast<std::size_t>(line)).name).line(idOpen, "&Open", "Enter");
            menu.line(idBesideThis, "Show &next to the open model").gap();
            Menu kinds;
            const std::size_t now = saved_.at(static_cast<std::size_t>(line)).kind;
            for (std::size_t i = 0; i < modelKinds().size(); ++i) kinds.line(idMenuMoveTo + static_cast<int>(i), "&" + modelKinds()[i].title, "", i != now, i == now);
            menu.more("&Move to another type", kinds).gap().line(idSavedCode, "See the &code").line(idShowFile, "Show the &file");
            choose(menu, at);
            return true;
        }
        return false;
    }

    // ---- Building the window ----

    void open() {
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_STANDARD_CLASSES | ICC_LISTVIEW_CLASSES | ICC_BAR_CLASSES};
        InitCommonControlsEx(&controls);

        const HINSTANCE program = GetModuleHandleW(nullptr);
        WNDCLASSEXW description{};
        description.cbSize = sizeof(description);
        description.lpfnWndProc = &EditorWindow::handle;
        description.hInstance = program;
        description.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        description.hbrBackground = GetSysColorBrush(COLOR_BTNFACE);
        description.lpszClassName = L"AccursedModelEditor";
        RegisterClassExW(&description);
        window_ = CreateWindowExW(WS_EX_CONTROLPARENT, description.lpszClassName, L"The Accursed Engine",
                                  WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT, 1280, 860, nullptr,
                                  nullptr, program, this);
        if (!window_) throw std::runtime_error("Windows could not open the editor");
        const int dpi = static_cast<int>(GetDpiForWindow(window_));
        SetWindowPos(window_, nullptr, 0, 0, MulDiv(1280, dpi, 96), MulDiv(860, dpi, 96), SWP_NOMOVE | SWP_NOZORDER);
        makeFont();

        const DWORD group = WS_GROUP | WS_TABSTOP;
        // The bar, which is the same in every place.
        for (const auto& [id, text] : {std::pair{idGoScene, "Scene"}, {idGoModels, "Models"}, {idCode, "Code"}, {idTest, "View in editor"}}) {
            control(L"BUTTON", text, BS_RADIOBUTTON | BS_PUSHLIKE | WS_TABSTOP | (id == idGoScene ? WS_GROUP : 0), id);
        }
        button("Play game", idPlay);
        button("Main menu", idMainMenu);
        button("Export", idExport);
        label("Game");
        control(L"COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_GROUP | WS_TABSTOP, idGame);
        button("Settings", idSettings);
        label("Make a");
        for (int i = 0; i < static_cast<int>(modelKinds().size()); ++i) {
            control(L"BUTTON", modelKinds()[static_cast<std::size_t>(i)].title, BS_AUTORADIOBUTTON | BS_PUSHLIKE | (i == 0 ? group : 0), idKind + i);
        }
        label("Layer: what to work on");
        for (const auto& [id, name] : layerNames) control(L"BUTTON", name, BS_AUTORADIOBUTTON | BS_PUSHLIKE | (id == idShapeLayer ? group : 0), id);
        label("Start from");
        list(idBases);
        button("New from this", idNew);
        label("Saved models");
        control(WC_LISTVIEWW, "", LVS_ICON | LVS_SINGLESEL | LVS_SHOWSELALWAYS | LVS_AUTOARRANGE | WS_GROUP | WS_TABSTOP, idModels);
        SendMessageW(item(idModels), LVM_SETEXTENDEDLISTVIEWSTYLE, LVS_EX_DOUBLEBUFFER, LVS_EX_DOUBLEBUFFER);
        button("Open", idOpen);
        button("Import...", idImport);
        button("Empty scene", idEmpty);

        label("Model name");
        edit(idName);
        button("Save", idSave);
        label("Type");
        control(L"COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, idType);
        for (const auto& each : modelKinds()) SendMessageW(item(idType), CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(wide(each.title).c_str()));
        label("Parts");
        control(L"LISTBOX", "", LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | LBS_EXTENDEDSEL | WS_VSCROLL | WS_GROUP | WS_TABSTOP, idParts);
        control(L"COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, idShape);
        button("Add", idAdd);
        button("Copy", idCopy);
        button("Mirror", idMirror);
        button("Join", idJoin);
        button("Delete", idDelete);
        label("Part name");
        edit(idPartName);
        for (const char* text : {"Position", "Size", "Turn"}) label(text);
        for (int i = 0; i < 9; ++i) edit(idNumbers + i);
        for (const char* text : {"left / right", "up / down", "front / back"}) label(text);
        label("Pixels");
        control(L"COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, idDetail);
        button("Clear skin", idClearSkin);
        label("Width");
        edit(idGridWidth);
        label("Height");
        edit(idGridHeight);
        for (const int id : {idGridWidth, idGridHeight}) SendMessageW(item(id), EM_SETLIMITTEXT, 3, 0);
        WNDCLASSEXW sheet{};
        sheet.cbSize = sizeof(sheet);
        sheet.lpfnWndProc = &EditorWindow::handleSheet;
        sheet.hInstance = program;
        sheet.hCursor = LoadCursorW(nullptr, IDC_CROSS);
        sheet.lpszClassName = L"AccursedSkinSheet";
        RegisterClassExW(&sheet);
        SetWindowLongPtrW(control(sheet.lpszClassName, "", 0, idSheet), GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
        for (const auto& [text, id] : {std::pair{"New", idLayerNew}, {"Copy", idLayerCopy}, {"Merge", idLayerMerge}, {"Delete", idLayerDelete}, {"Up", idLayerUp}, {"Down", idLayerDown}}) button(text, id);
        list(idLayers);
        edit(idLayerName);
        SendMessageW(item(idLayerName), EM_SETLIMITTEXT, 40, 0);
        control(L"BUTTON", "Shown", BS_AUTOCHECKBOX | BS_PUSHLIKE | group, idLayerShown);
        control(L"COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, idLayerStrength);
        for (const int strength : layerStrengths) SendMessageW(item(idLayerStrength), CB_ADDSTRING, 0, reinterpret_cast<LPARAM>((std::to_wstring(strength) + L"%").c_str()));
        label("Goes along with");
        control(L"COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, idParent);
        label("Joint: left / right, up / down, front / back");
        for (int i = 0; i < 3; ++i) edit(idJoint + i);
        button("Rig it for me", idGuess);
        control(L"STATIC", "", SS_LEFT | SS_NOPREFIX | WS_GROUP, idPoseHelp);
        label("This part is");
        control(L"COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, idRole);
        button("Top", idJointTop);
        button("Middle", idJointMiddle);
        button("Bottom", idJointBottom);
        button("Usual", idJointUsual);
        control(L"BUTTON", "Bend parts", BS_AUTORADIOBUTTON | BS_PUSHLIKE | group, idBend);
        control(L"BUTTON", "Move joints", BS_AUTORADIOBUTTON | BS_PUSHLIKE, idMoveJoints);
        control(L"BUTTON", "Attach", BS_AUTORADIOBUTTON | BS_PUSHLIKE, idAttach);
        button("Chain...", idChain);
        control(L"COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP | group, idBending);
        for (const char* text : bendings) SendMessageW(item(idBending), CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(wide(text).c_str()));
        button("Stand straight", idStraight);
        label("See it move");
        control(L"COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, idClip);
        control(L"STATIC", "", SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS | WS_GROUP, idClipNote);
        label("Animation");
        control(L"COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, idAnimation);
        label("Animation name");
        edit(idAnimationName);
        button("Save", idAnimationSave);
        label("Seconds");
        edit(idLength);
        control(L"BUTTON", "Repeat", BS_AUTOCHECKBOX | BS_PUSHLIKE | group, idRepeat);
        label("Keys: when something is bent");
        list(idKeys);
        button("Copy pose", idKeyCopy);
        button("Paste pose", idKeyPaste);
        button("Delete key", idKeyDelete);
        button("Stand straight", idKeyStraight);
        control(L"BUTTON", "Keys", BS_AUTORADIOBUTTON | BS_PUSHLIKE | group, idKeysPage);
        control(L"BUTTON", "Physics", BS_AUTORADIOBUTTON | BS_PUSHLIKE, idPhysicsPage);
        control(L"BUTTON", "Paint", BS_AUTORADIOBUTTON | BS_PUSHLIKE, idPaintPage);
        label("The brush paints");
        control(L"COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP | group, idSoftWhat);
        for (const char* text : softNames) SendMessageW(item(idSoftWhat), CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(wide(text).c_str()));
        SendMessageW(item(idSoftWhat), CB_SETCURSEL, 0, 0);
        for (const auto& [text, id] : {std::pair{"Amount", idSoftAmount}, {"Each touch", idSoftStrength}}) {
            label(text);
            control(TRACKBAR_CLASSW, "", TBS_HORZ | TBS_NOTICKS | TBS_FIXEDLENGTH | WS_TABSTOP, id);
            SendMessageW(item(id), TBM_SETRANGE, TRUE, MAKELPARAM(0, 100 / substanceStep));
            SendMessageW(item(id), TBM_SETPAGESIZE, 0, 2);
            SendMessageW(item(id), TBM_SETTHUMBLENGTH, static_cast<WPARAM>(MulDiv(18, static_cast<int>(GetDpiForWindow(window_)), 96)), 0);
            control(L"STATIC", "", SS_RIGHT | SS_CENTERIMAGE | WS_GROUP, id + 2);
        }
        control(L"COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, idSoftSize);
        for (const auto& [name, pixels] : sculptSizes) SendMessageW(item(idSoftSize), CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(wide(name).c_str()));
        SendMessageW(item(idSoftSize), CB_SETCURSEL, 1, 0);
        control(L"BUTTON", "Smooth", BS_AUTOCHECKBOX | BS_PUSHLIKE, idSoftSmooth);
        control(L"BUTTON", "Both sides", BS_AUTOCHECKBOX | BS_PUSHLIKE, idSoftBothSides);
        button("Fill the part", idSoftFill);
        button("Clear paint", idSoftClear);
        label("Blue is 0, green is 50 and red is 100.");
        label("This part is made of");
        control(L"COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP | group, idSubstance);
        for (const auto& each : usualSubstances()) SendMessageW(item(idSubstance), CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(wide(each.name).c_str()));
        SendMessageW(item(idSubstance), CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Its own mix"));
        for (const auto& [text, id] : {std::pair{"Softness", idSoftness}, {"Springs back", idSpringsBack}, {"Wobble", idWobble}}) {
            label(text);
            control(TRACKBAR_CLASSW, "", TBS_HORZ | TBS_NOTICKS | TBS_FIXEDLENGTH | WS_TABSTOP, id);
            SendMessageW(item(id), TBM_SETRANGE, TRUE, MAKELPARAM(0, 100 / substanceStep));
            SendMessageW(item(id), TBM_SETPAGESIZE, 0, 2);
            SendMessageW(item(id), TBM_SETTHUMBLENGTH, static_cast<WPARAM>(MulDiv(18, static_cast<int>(GetDpiForWindow(window_)), 96)), 0);
            control(L"STATIC", "", SS_RIGHT | SS_CENTERIMAGE | WS_GROUP, id + 3);
        }
        control(L"BUTTON", "One ripple for each step", BS_AUTOCHECKBOX | BS_PUSHLIKE, idRipples);
        label("Its joint is");
        control(L"COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP | group, idHold);
        for (const char* text : holdNames) SendMessageW(item(idHold), CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(wide(text).c_str()));
        label("Falls from this many meters");
        edit(idFall);
        label("What hits the model");
        control(L"COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, idHitFrom);
        for (const char* text : hitNames) SendMessageW(item(idHitFrom), CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(wide(text).c_str()));
        label("after");
        edit(idHitTime);
        label("seconds, at");
        edit(idHitSpeed);
        label("m/s");
        button("Play", idPlayClip);
        button("<", idKeyBefore);
        control(TRACKBAR_CLASSW, "", TBS_HORZ | TBS_NOTICKS | TBS_FIXEDLENGTH | WS_TABSTOP, idTimeline);
        SendMessageW(item(idTimeline), TBM_SETTHUMBLENGTH, static_cast<WPARAM>(MulDiv(18, static_cast<int>(GetDpiForWindow(window_)), 96)), 0);
        button(">", idKeyAfter);
        control(L"STATIC", "", SS_LEFT | SS_CENTERIMAGE | WS_GROUP, idTime);
        label("See it turn: up / down, around, lean");
        for (int i = 0; i < 3; ++i) edit(idFacing + i);
        label("Color");
        for (int i = 0; i < static_cast<int>(palette.size()); ++i) control(L"BUTTON", "", BS_OWNERDRAW, idColors + i);
        button("More colors...", idMoreColors);
        label("Transparency");
        control(TRACKBAR_CLASSW, "", TBS_HORZ | TBS_NOTICKS | TBS_FIXEDLENGTH | WS_TABSTOP, idTransparency);
        SendMessageW(item(idTransparency), TBM_SETRANGE, TRUE, MAKELPARAM(0, 100 / substanceStep));
        SendMessageW(item(idTransparency), TBM_SETPAGESIZE, 0, 2);
        SendMessageW(item(idTransparency), TBM_SETTHUMBLENGTH, static_cast<WPARAM>(MulDiv(18, static_cast<int>(GetDpiForWindow(window_)), 96)), 0);
        control(L"STATIC", "", SS_RIGHT | SS_CENTERIMAGE | WS_GROUP, idTransparencyNumber);

        control(L"BUTTON", "Move", BS_AUTORADIOBUTTON | BS_PUSHLIKE | group, idMove);
        control(L"BUTTON", "Rotate", BS_AUTORADIOBUTTON | BS_PUSHLIKE, idRotate);
        control(L"BUTTON", "Resize", BS_AUTORADIOBUTTON | BS_PUSHLIKE, idResize);
        control(L"BUTTON", "Paint", BS_AUTORADIOBUTTON | BS_PUSHLIKE, idPaint);
        control(L"BUTTON", "Brush", BS_AUTORADIOBUTTON | BS_PUSHLIKE | group, idBrush);
        control(L"BUTTON", "Erase", BS_AUTORADIOBUTTON | BS_PUSHLIKE, idErase);
        control(L"BUTTON", "Fill", BS_AUTORADIOBUTTON | BS_PUSHLIKE, idFill);
        control(L"BUTTON", "Pick", BS_AUTORADIOBUTTON | BS_PUSHLIKE, idPick);
        control(L"BUTTON", "Insert grid", BS_AUTORADIOBUTTON | BS_PUSHLIKE, idInsertGrid);
        control(L"COMBOBOX", "", CBS_DROPDOWNLIST | WS_TABSTOP, idPaintShape);
        for (const wchar_t* text : {L"Free hand", L"Line", L"Box", L"Filled box"}) SendMessageW(item(idPaintShape), CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(text));
        label("Brush size");
        control(L"COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, idBrushSize);
        label("Strength");
        control(L"COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, idStrength);
        control(L"BUTTON", "Soft", BS_AUTOCHECKBOX | BS_PUSHLIKE | group, idSoft);
        control(L"BUTTON", "Both sides", BS_AUTOCHECKBOX | BS_PUSHLIKE | group, idBothSides);
        control(L"BUTTON", "Guides", BS_AUTOCHECKBOX | BS_PUSHLIKE | group, idGuides);
        control(L"COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, idTogether);
        for (const wchar_t* text : {L"Paint one face", L"Matching, this part", L"Matching, all parts"}) SendMessageW(item(idTogether), CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(text));
        SendMessageW(item(idTogether), CB_SETCURSEL, 0, 0);
        label("Glow");
        control(L"COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, idGlow);
        for (int i = 0; i < glowKinds; ++i) SendMessageW(item(idGlow), CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(wide(glowName(static_cast<Glow>(i))).c_str()));
        label("Light strength");
        edit(idGlowStrength);
        label("Reach");
        edit(idGlowReach);
        control(L"BUTTON", "See it in the dark", BS_AUTOCHECKBOX | BS_PUSHLIKE | group, idDarkness);
        label("Material");
        control(L"COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, idMaterial);
        for (const auto& kind : materialKinds()) SendMessageW(item(idMaterial), CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(wide(kind.name).c_str()));
        control(L"COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, idHeight);
        for (const auto& kind : heightKinds()) SendMessageW(item(idHeight), CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(wide(kind.name).c_str()));
        control(L"COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, idPattern);
        for (int i = 0; i < patternCount; ++i) SendMessageW(item(idPattern), CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(wide(patternName(static_cast<Pattern>(i))).c_str()));
        label("Stamp");
        control(L"COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, idStamp);
        button("Undo", idUndo);
        button("Redo", idRedo);
        label("Step");
        control(L"COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, idStep);
        control(L"BUTTON", "Grid", BS_AUTOCHECKBOX | BS_PUSHLIKE | group, idGrid);
        control(L"BUTTON", "Edit shape", BS_AUTOCHECKBOX | BS_PUSHLIKE | group, idEditShape);
        control(L"BUTTON", "Points", BS_AUTORADIOBUTTON | BS_PUSHLIKE | group, idPoints);
        control(L"BUTTON", "Edges", BS_AUTORADIOBUTTON | BS_PUSHLIKE, idEdges);
        control(L"BUTTON", "Faces", BS_AUTORADIOBUTTON | BS_PUSHLIKE, idFaces);
        button("Extrude", idExtrude);
        button("Inset", idInset);
        button("Loop cut", idLoopCut);
        button("Subdivide", idSubdivide);
        button("Insert grid", idGridFaces);
        control(L"BUTTON", "Sculpt", BS_AUTOCHECKBOX | BS_PUSHLIKE | group, idSculpt);
        control(L"BUTTON", "Smooth", BS_AUTOCHECKBOX | BS_PUSHLIKE | group, idSmooth);
        control(L"COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, idLiveMirror);
        for (const char* text : mirrorNames) SendMessageW(item(idLiveMirror), CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(wide(text).c_str()));
        control(L"COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, idSculptTool);
        for (const auto& name : sculptNames()) SendMessageW(item(idSculptTool), CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(wide(name).c_str()));
        SendMessageW(item(idSculptTool), CB_SETCURSEL, 0, 0);
        control(L"COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, idSculptSize);
        for (const auto& [name, pixels] : sculptSizes) SendMessageW(item(idSculptSize), CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(wide(name).c_str()));
        SendMessageW(item(idSculptSize), CB_SETCURSEL, 1, 0);
        button("More detail", idDetailMore);
        button("Bevel", idBevel);
        button("Knife", idKnife);
        button("Merge", idMerge);
        button("Merge close", idMergeClose);
        button("Separate", idSeparate);
        button("Remove", idRemoveGrid);
        label("View");
        button("Corner", idCorner);
        button("Front", idFront);
        button("Side", idSide);
        button("Top", idTop);
        label("Next to");
        control(L"COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, idCompare);
        label("Sound");
        control(L"COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, idSound);
        label("Volume");
        control(TRACKBAR_CLASSW, "", TBS_HORZ | TBS_NOTICKS | TBS_FIXEDLENGTH | WS_TABSTOP, idVolume);
        SendMessageW(item(idVolume), TBM_SETRANGE, TRUE, MAKELPARAM(0, volumeSteps * mostVolume));
        SendMessageW(item(idVolume), TBM_SETPAGESIZE, 0, volumeSteps * 4);
        SendMessageW(item(idVolume), TBM_SETTHUMBLENGTH, static_cast<WPARAM>(MulDiv(18, static_cast<int>(GetDpiForWindow(window_)), 96)), 0);
        label("Meters");
        control(L"BUTTON", "Captions", BS_AUTOCHECKBOX | BS_PUSHLIKE | group, idCaptions);
        control(L"BUTTON", "Show range", BS_AUTOCHECKBOX | BS_PUSHLIKE | group, idRange);
        SendMessageW(item(idRange), BM_SETCHECK, BST_CHECKED, 0);
        status_ = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_LEFTNOWORDWRAP | SS_NOPREFIX, 0, 0, 0, 0, window_, nullptr, program, nullptr);
        SendMessageW(status_, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);

        for (const auto& [text, step] : steps) SendMessageW(item(idStep), CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(text));
        SendMessageW(item(idStep), CB_SETCURSEL, 0, 0);
        for (const int size : brushSizes) SendMessageW(item(idBrushSize), CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(std::to_wstring(size).c_str()));
        for (const int strength : strengths) SendMessageW(item(idStrength), CB_ADDSTRING, 0, reinterpret_cast<LPARAM>((std::to_wstring(strength) + L"%").c_str()));
        for (const int id : {idBrushSize, idStrength}) SendMessageW(item(id), CB_SETCURSEL, 0, 0);
        for (const int id : {idShapeLayer, idBrush, idGuides}) SendMessageW(item(id), BM_SETCHECK, BST_CHECKED, 0);
        for (const auto& shape : shapeKinds()) SendMessageW(item(idShape), CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(wide(shape.name).c_str()));
        SendMessageW(item(idShape), CB_SETCURSEL, 0, 0);
        SendMessageW(item(idMove), BM_SETCHECK, BST_CHECKED, 0);
        SendMessageW(item(idKind), BM_SETCHECK, BST_CHECKED, 0);
    }

    void makeFont() {
        const UINT dpi = GetDpiForWindow(window_);
        NONCLIENTMETRICSW metrics{};
        metrics.cbSize = sizeof(metrics);
        SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0, dpi);
        const HFONT old = std::exchange(font_, CreateFontIndirectW(&metrics.lfMessageFont));
        EnumChildWindows(window_, [](HWND child, LPARAM font) -> BOOL {
            SendMessageW(child, WM_SETFONT, static_cast<WPARAM>(font), TRUE);
            return TRUE;
        }, reinterpret_cast<LPARAM>(font_));
        if (old) DeleteObject(old);
    }

    HWND control(const wchar_t* type, const std::string& text, DWORD style, int id) {
        const bool boxed = std::wcscmp(type, L"EDIT") == 0 || std::wcscmp(type, L"LISTBOX") == 0 || std::wcscmp(type, WC_LISTVIEWW) == 0;
        const HWND made = CreateWindowExW(boxed ? WS_EX_CLIENTEDGE : 0, type, wide(text).c_str(), WS_CHILD | WS_VISIBLE | style, 0, 0, 0,
                                          0, window_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
        SendMessageW(made, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
        return made;
    }
    void button(const char* text, int id) { control(L"BUTTON", text, BS_PUSHBUTTON | WS_GROUP | WS_TABSTOP, id); }
    void list(int id) { control(L"LISTBOX", "", LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | WS_VSCROLL | WS_GROUP | WS_TABSTOP, id); }
    void edit(int id) { control(L"EDIT", "", ES_AUTOHSCROLL | WS_GROUP | WS_TABSTOP, id); }
    void label(const char* text) { labels_[text] = control(L"STATIC", text, SS_LEFT | SS_CENTERIMAGE | WS_GROUP, 0); }
    [[nodiscard]] HWND item(int id) const { return GetDlgItem(window_, id); }

    // Every size here is in pixels on an ordinary screen, and grows on a sharper one.
    void layOut() {
        RECT area{};
        GetClientRect(window_, &area);
        const int dpi = static_cast<int>(GetDpiForWindow(window_));
        const auto put = [&](HWND child, int x, int y, int width, int height) {
            MoveWindow(child, MulDiv(x, dpi, 96), MulDiv(y, dpi, 96), MulDiv(std::max(width, 0), dpi, 96),
                       MulDiv(std::max(height, 0), dpi, 96), TRUE);
        };
        const int width = MulDiv(area.right, 96, dpi), height = MulDiv(area.bottom, 96, dpi);
        constexpr int left = 230, right = 250, gap = 8, row = 26;

        // The bar, with the place that is open under it.
        int at = gap;
        const auto next = [&](HWND child, int size, int top, int tall = 26) {
            put(child, at, top, size, tall);
            at += size + 4;
        };
        for (const auto& [id, size] : {std::pair{idGoScene, 70}, {idGoModels, 70}, {idCode, 70}, {idTest, 104}}) next(item(id), size, 6);
        at += 12;
        next(item(idPlay), 84, 6);
        next(item(idMainMenu), 84, 6);
        next(item(idExport), 66, 6);
        at = width - gap - 68 - 12 - 184 - 44;
        next(labels_["Game"], 40, 6);
        next(item(idGame), 180, 6, 400);
        put(item(idSettings), width - gap - 68, 6, 68, 26);
        constexpr int first = barHeight + 8;
        const HWND picture = view_ ? static_cast<HWND>(kernel_.get<Platform>().nativeWindow()) : nullptr;
        if (code_) put(code_->window(), 0, barHeight, width, height - barHeight);
        put(status_, gap, height - 24, width - 2 * gap, 20);
        if (scene_) put(scene_->window(), 0, barHeight, width, editsScene() ? height - barHeight : SceneWindow::rowHeight);
        if (place_ == Place::scene && picture) put(picture, 0, barHeight + SceneWindow::rowHeight, width, height - barHeight - SceneWindow::rowHeight - 30);
        if (place_ == Place::world) {
            at = gap; // the tools for sounds
            next(labels_["Sound"], 40, first);
            next(item(idSound), 160, first, 300);
            at += 8;
            next(labels_["Volume"], 46, first);
            next(item(idVolume), 150, first);
            next(labels_["Meters"], 70, first);
            at += 4;
            next(item(idCaptions), 64, first);
            next(item(idRange), 80, first);
            if (test_) put(static_cast<HWND>(test_->nativeWindow()), 0, first + row + 8, width, height - first - row - 8 - 30);
        }
        InvalidateRect(window_, nullptr, TRUE);
        if (place_ != Place::models) return;

        // Left: modes, base models and saved models.
        int y = first;
        put(labels_["Make a"], gap, y, 200, 20);
        y += 22;
        const int piece = (left - 2 * gap - 2 * 4) / 3;
        for (int i = 0; i < static_cast<int>(modelKinds().size()); ++i) {
            put(item(idKind + i), gap + (i % 3) * (piece + 4), y + (i / 3) * (row + 4), piece, row);
        }
        y += (static_cast<int>(modelKinds().size() + 2) / 3) * (row + 4) + 6;
        put(labels_["Layer: what to work on"], gap, y, 200, 20);
        const int two = (left - 2 * gap - 4) / 2;
        int place = 0;
        for (const auto& [id, name] : layerNames) {
            put(item(id), gap + place % 2 * (two + 4), y + 22 + place / 2 * (row + 4), two, row);
            ++place;
        }
        y += 22 + 2 * (row + 4) + 6;
        const int lists = height - y - 2 * (22 + row + 14), bases = lists * 35 / 100, saved = lists - bases;
        put(labels_["Start from"], gap, y, 200, 20);
        put(item(idBases), gap, y + 22, left - 2 * gap, bases);
        put(item(idNew), gap, y + 22 + bases + 4, left - 2 * gap, row);
        y += 22 + bases + row + 14;
        put(labels_["Saved models"], gap, y, 200, 20);
        put(item(idModels), gap, y + 22, left - 2 * gap, saved);
        const int third = (left - 2 * gap - 8) / 3;
        put(item(idOpen), gap, y + 22 + saved + 4, third - 14, row);
        put(item(idImport), gap + third - 10, y + 22 + saved + 4, third, row);
        put(item(idEmpty), gap + 2 * third - 6, y + 22 + saved + 4, left - 2 * gap - 2 * third + 6, row);

        // Right: the model's name, its parts, and the chosen part.
        const int x = width - right + gap, across = right - 2 * gap;
        y = first;
        put(labels_["Model name"], x, y, across, 20);
        put(item(idName), x, y + 22, across - 64, row);
        put(item(idSave), x + across - 60, y + 22, 60, row);
        y += 22 + row + 4;
        put(labels_["Type"], x, y, 44, row);
        put(item(idType), x + 48, y, across - 48, 300);
        y += row + 6;
        const int below = 22 + 3 * (row + 4) + 4 + 22 + row + 8 + 3 * (22 + row + 2) + 20 + 22 + 3 * 28 + row + 12 + row + 4;
        const int partsHeight = std::max(height - y - below, 60);
        put(labels_["Parts"], x, y, across, 20);
        // While painting it is less high, so there is room for the layers of paint and the sheet.
        const int shownParts = view_ && view_->paintingSkins() ? std::min(partsHeight, 76) : partsHeight;
        put(item(idParts), x, y + 22, across, shownParts);
        y += 22 + partsHeight + 4;
        const int half = (across - 4) / 2;
        const int skinTop = y - partsHeight + shownParts;
        put(item(idShape), x, y, half, 300);
        put(item(idAdd), x + half + 4, y, half, row);
        put(item(idCopy), x, y + row + 4, half, row);
        put(item(idMirror), x + half + 4, y + row + 4, half, row);
        put(item(idJoin), x, y + 2 * (row + 4), half, row);
        put(item(idDelete), x + half + 4, y + 2 * (row + 4), half, row);
        y += 3 * (row + 4) + 4;
        put(labels_["Part name"], x, y, across, 20);
        put(item(idPartName), x, y + 22, across, row);
        y += 22 + row + 8;
        const int cell = (across - 8) / 3;
        int column = 0;
        for (const char* text : {"left / right", "up / down", "front / back"}) put(labels_[text], x + column++ * (cell + 4), y, cell, 18);
        y += 18;
        int number = 0;
        for (const char* text : {"Position", "Size", "Turn"}) {
            put(labels_[text], x, y, across, 20);
            for (int i = 0; i < 3; ++i) put(item(idNumbers + number++), x + i * (cell + 4), y + 22, cell, row);
            y += 22 + row + 2;
        }
        y += 4;
        put(labels_["Pixels"], x, skinTop, 44, row);
        put(item(idDetail), x + 48, skinTop, 90, 300);
        put(item(idClearSkin), x + 142, skinTop, across - 142, row);
        const int sizeTop = skinTop + row + 4;
        put(labels_["Width"], x, sizeTop, 44, row);
        put(item(idGridWidth), x + 48, sizeTop, 50, row);
        put(labels_["Height"], x + 112, sizeTop, 44, row);
        put(item(idGridHeight), x + 160, sizeTop, 50, row);
        // The layers of paint, with the top one first, as they lie on each other.
        int layersTop = sizeTop + row + 6;
        int along = x;
        for (const auto& [id, size] : {std::pair{idLayerNew, 34}, {idLayerCopy, 38}, {idLayerMerge, 44}, {idLayerDelete, 44}, {idLayerUp, 26}, {idLayerDown, 40}}) {
            put(item(id), along, layersTop, size, 22);
            along += size + 1;
        }
        put(item(idLayers), x, layersTop + 24, across, 58);
        layersTop += 24 + 58 + 2;
        put(item(idLayerName), x, layersTop, across - 54 - 62 - 8, row - 2);
        put(item(idLayerShown), x + across - 54 - 62 - 4, layersTop, 54, row - 2);
        put(item(idLayerStrength), x + across - 62, layersTop, 62, 300);
        layersTop += row + 4;
        put(item(idSheet), x, layersTop, across, y - layersTop - 6);
        // The rig and animate layers begin with what to do.
        const int helpHeight = 82;
        put(item(idPoseHelp), x, skinTop, across, helpHeight);
        int rigTop = skinTop + helpHeight + 4;
        const auto rigRow = [&](const char* text) {
            put(labels_[text], x, rigTop, across, 20);
            rigTop += 20;
        };
        put(item(idGuess), x, rigTop, across, row);
        rigTop += row + 6;
        rigRow("This part is");
        put(item(idRole), x, rigTop, across, 400);
        rigTop += row + 4;
        rigRow("Goes along with");
        put(item(idParent), x, rigTop, across, 300);
        rigTop += row + 4;
        rigRow("Joint: left / right, up / down, front / back");
        for (int i = 0; i < 3; ++i) put(item(idJoint + i), x + i * (cell + 4), rigTop, cell, row);
        rigTop += row + 4;
        const int quarter = (across - 12) / 4;
        for (int i = 0; i < 4; ++i) put(item(idJointTop + i), x + i * (quarter + 4), rigTop, quarter, row);
        rigTop += row + 8;
        rigRow("See it move");
        put(item(idClip), x, rigTop, across, 300);
        rigTop += row + 2;
        put(item(idClipNote), x, rigTop, across, 18);
        rigTop += 22;
        rigRow("See it turn: up / down, around, lean");
        for (int i = 0; i < 3; ++i) put(item(idFacing + i), x + i * (cell + 4), rigTop, cell, row);
        rigTop = skinTop + helpHeight + 4;
        const int page = (across - 8) / 3;
        put(item(idKeysPage), x, rigTop, page, row);
        put(item(idPhysicsPage), x + page + 4, rigTop, page, row);
        put(item(idPaintPage), x + 2 * (page + 4), rigTop, page, row);
        rigTop += row + 8;
        const int pageTop = rigTop;
        rigRow("The brush paints");
        put(item(idSoftWhat), x, rigTop, across, 300);
        rigTop += row + 6;
        put(labels_["Blue is 0, green is 50 and red is 100."], x, rigTop, across, 20);
        rigTop += 24;
        for (const auto& [text, id] : {std::pair{"Amount", idSoftAmount}, {"Each touch", idSoftStrength}}) {
            put(labels_[text], x, rigTop + 3, 74, 20);
            put(item(id), x + 74, rigTop, across - 74 - 28, row);
            put(item(id + 2), x + across - 28, rigTop, 28, row);
            rigTop += row + 2;
        }
        rigTop += 4;
        put(item(idSoftSize), x, rigTop, across, 300);
        rigTop += row + 6;
        put(item(idSoftSmooth), x, rigTop, half, row);
        put(item(idSoftBothSides), x + half + 4, rigTop, half, row);
        rigTop += row + 6;
        put(item(idSoftFill), x, rigTop, half, row);
        put(item(idSoftClear), x + half + 4, rigTop, half, row);
        rigTop = pageTop;
        rigRow("This part is made of");
        put(item(idSubstance), x, rigTop, across, 300);
        rigTop += row + 6;
        for (const auto& [text, id] : {std::pair{"Softness", idSoftness}, {"Springs back", idSpringsBack}, {"Wobble", idWobble}}) {
            put(labels_[text], x, rigTop + 3, 74, 20);
            put(item(id), x + 74, rigTop, across - 74 - 28, row);
            put(item(id + 3), x + across - 28, rigTop, 28, row);
            rigTop += row + 2;
        }
        put(item(idRipples), x, rigTop + 2, across, row);
        rigTop += row + 6;
        rigRow("Its joint is");
        put(item(idHold), x, rigTop, across, 300);
        rigTop += row + 6;
        put(labels_["Falls from this many meters"], x, rigTop + 4, across - 54, 20);
        put(item(idFall), x + across - 50, rigTop, 50, row);
        rigTop += row + 4;
        rigRow("What hits the model");
        put(item(idHitFrom), x, rigTop, across, 300);
        rigTop += row + 6;
        put(labels_["after"], x, rigTop + 4, 30, 20);
        put(item(idHitTime), x + 32, rigTop, 40, row);
        put(labels_["seconds, at"], x + 78, rigTop + 4, 64, 20);
        put(item(idHitSpeed), x + 144, rigTop, 40, row);
        put(labels_["m/s"], x + 190, rigTop + 4, across - 190, 20);
        rigTop = pageTop;
        rigRow("Animation");
        put(item(idAnimation), x, rigTop, across, 400);
        rigTop += row + 4;
        rigRow("Animation name");
        put(item(idAnimationName), x, rigTop, across - 64, row);
        put(item(idAnimationSave), x + across - 60, rigTop, 60, row);
        rigTop += row + 8;
        put(labels_["Seconds"], x, rigTop, 54, row);
        put(item(idLength), x + 58, rigTop, 50, row);
        put(item(idRepeat), x + half + 4, rigTop, half, row);
        rigTop += row + 4;
        rigRow("Keys: when something is bent");
        const int keyButtons = height - gap - 2 * row - 4;
        put(item(idKeys), x, rigTop, across, keyButtons - 6 - rigTop);
        put(item(idKeyCopy), x, keyButtons, half, row);
        put(item(idKeyPaste), x + half + 4, keyButtons, half, row);
        put(item(idKeyDelete), x, keyButtons + row + 4, half, row);
        put(item(idKeyStraight), x + half + 4, keyButtons + row + 4, half, row);
        put(labels_["Color"], x, y, across, 20);
        y += 22;
        const int swatch = (across - 7 * 4) / 8;
        for (int i = 0; i < static_cast<int>(palette.size()); ++i) {
            put(item(idColors + i), x + (i % 8) * (swatch + 4), y + (i / 8) * 28, swatch, 24);
        }
        put(item(idMoreColors), x, y + 3 * 28 + 2, across, row);
        const int clearTop = y + 3 * 28 + 2 + row + 4;
        put(labels_["Transparency"], x, clearTop + 3, 84, 20);
        put(item(idTransparency), x + 84, clearTop, across - 84 - 28, row);
        put(item(idTransparencyNumber), x + across - 28, clearTop, 28, row);

        // Middle: three rows of buttons, the picture, and a line of help.
        at = left;
        for (const int id : {idBrush, idErase, idFill, idPick}) next(item(id), 56, first);
        at = left;
        for (const int id : {idMove, idRotate, idResize, idPaint}) next(item(id), 56, first);
        at += 12;
        for (const int id : {idUndo, idRedo}) next(item(id), 50, first);
        at += 12;
        put(item(idInsertGrid), at, first, 74, 26);
        put(item(idRemoveGrid), at + 78, first, 60, 26);
        put(item(idPaintShape), at + 208, first, 100, 300);
        next(labels_["Step"], 34, first);
        next(item(idStep), 100, first, 300);
        at += 8;
        next(item(idGrid), 50, first);
        at = left;
        next(labels_["View"], 34, first + row + 6);
        for (const int id : {idCorner, idFront, idSide, idTop}) next(item(id), 54, first + row + 6);
        at += 12;
        next(labels_["Next to"], 48, first + row + 6);
        next(item(idCompare), 240, first + row + 6, 400);
        const int third_ = first + 2 * (row + 6);
        at = left;
        next(labels_["Brush size"], 62, third_);
        next(item(idBrushSize), 60, third_, 300);
        at += 8;
        next(labels_["Strength"], 54, third_);
        next(item(idStrength), 68, third_, 300);
        at += 8;
        for (const auto& [id, size] : {std::pair{idSoft, 50}, {idBothSides, 76}, {idGuides, 58}}) next(item(id), size, third_);
        at += 8;
        next(item(idTogether), 140, third_, 300);
        at = left;
        next(item(idEditShape), 84, third_);
        at += 12;
        for (const int id : {idPoints, idEdges, idFaces}) next(item(id), 54, third_);
        at += 12;
        for (const auto& [id, size] : {std::pair{idExtrude, 62}, {idInset, 50}, {idLoopCut, 66}, {idSubdivide, 72}, {idGridFaces, 74}}) next(item(id), size, third_);
        at = left;
        for (const auto& [id, size] : {std::pair{idBend, 84}, {idMoveJoints, 84}, {idAttach, 84}}) next(item(id), size, third_);
        at += 12;
        next(item(idChain), 70, third_);
        at += 12;
        next(item(idStraight), 96, third_);
        at += 8;
        next(item(idBending), 176, third_, 300);
        at = left;
        next(item(idPlayClip), 60, third_);
        at += 8;
        next(item(idKeyBefore), 28, third_);
        next(item(idTimeline), width - left - right - 60 - 2 * 28 - 100 - 8 - 5 * 4, third_);
        next(item(idKeyAfter), 28, third_);
        next(item(idTime), 100, third_);
        // Painting has a fourth row, for glowing paint
        const int fourth = third_ + row + 6;
        at = left;
        next(labels_["Glow"], 34, fourth);
        next(item(idGlow), 190, fourth, 400);
        at += 8;
        next(labels_["Light strength"], 82, fourth);
        next(item(idGlowStrength), 44, fourth);
        at += 8;
        next(labels_["Reach"], 40, fourth);
        next(item(idGlowReach), 44, fourth);
        at += 8;
        next(item(idDarkness), 116, fourth);
        // As has working on shapes
        at = left;
        next(item(idSculpt), 56, fourth);
        next(item(idSmooth), 58, fourth);
        next(item(idLiveMirror), 146, fourth, 300);
        at += 12;
        const int same = at; // sculpting has other tools in the same place
        for (const auto& [id, size] : {std::pair{idBevel, 54}, {idKnife, 54}, {idMerge, 56}, {idMergeClose, 86}, {idSeparate, 74}}) next(item(id), size, fourth);
        at = same;
        next(item(idSculptTool), 90, fourth, 300);
        next(item(idSculptSize), 110, fourth, 300);
        next(item(idDetailMore), 86, fourth);
        // And a fifth, for what the paint is made of.
        const int fifth = fourth + row + 6;
        at = left;
        next(labels_["Material"], 48, fifth);
        next(item(idMaterial), 110, fifth, 300);
        next(item(idHeight), 112, fifth, 300);
        next(item(idPattern), 90, fifth, 300);
        at += 8;
        next(labels_["Stamp"], 40, fifth);
        next(item(idStamp), 140, fifth, 400);
        const int top = (view_ && view_->paintingSkins() ? fifth : view_ && (view_->editingRig() || view_->animating()) ? third_ : fourth) + row + 8;
        if (picture) put(picture, left, top, width - left - right, height - top - 30);
        put(status_, left, height - 24, width - left - right, 20);
    }

    void showSculpting(bool shape) {
        const bool sculpting = shape && view_->sculpting();
        for (const int id : {idBevel, idKnife, idMerge, idMergeClose, idSeparate}) ShowWindow(item(id), shape && !sculpting ? SW_SHOWNA : SW_HIDE);
        for (const int id : {idSculptTool, idSculptSize, idDetailMore}) ShowWindow(item(id), sculpting ? SW_SHOWNA : SW_HIDE);
    }

    // Shows the tools of the place that is open. Among the models, each layer has its own, in the same places.
    void showLayer() {
        const bool models = place_ == Place::models, world = place_ == Place::world;
        const bool skin = models && view_->paintingSkins(), rig = models && view_->editingRig(), animate = models && view_->animating();
        const bool softPaint = animate && view_->paintingPhysics(), physics = animate && view_->physicsShown() && !softPaint, keys = animate && !physics && !softPaint;
        const bool shape = models && !skin && !rig && !animate;
        const auto show = [&](HWND child, bool on) { ShowWindow(child, on ? SW_SHOWNA : SW_HIDE); };
        for (int i = 0; i < static_cast<int>(modelKinds().size()); ++i) show(item(idKind + i), models);
        for (const auto& [id, name] : layerNames) show(item(id), models);
        for (const int id : {idBases, idNew, idModels, idOpen, idImport, idEmpty, idName, idSave, idType, idParts, idUndo, idRedo, idGrid, idCorner, idFront, idSide, idTop, idCompare}) show(item(id), models);
        for (const char* text : {"Make a", "Layer: what to work on", "Start from", "Saved models", "Model name", "Type", "Parts", "View", "Next to"}) show(labels_[text], models);
        for (const int id : {idSound, idVolume, idCaptions, idRange}) show(item(id), world);
        for (const char* text : {"Sound", "Volume", "Meters"}) show(labels_[text], world);
        show(status_, place_ != Place::code && !editsScene()); // which have a line of their own
        for (const int id : {idShape, idAdd, idCopy, idMirror, idDelete, idPartName, idMove, idRotate, idResize, idPaint, idEditShape,
                             idPoints, idEdges, idFaces, idExtrude, idInset, idLoopCut, idSubdivide, idGridFaces, idJoin, idSculpt, idSmooth, idLiveMirror}) show(item(id), shape);
        showSculpting(shape);
        for (int i = 0; i < 9; ++i) show(item(idNumbers + i), shape);
        for (const char* text : {"Part name", "left / right", "up / down", "front / back", "Position", "Size", "Turn"}) show(labels_[text], shape);
        for (const int id : {idParent, idGuess, idClip, idRole, idJointTop, idJointMiddle, idJointBottom, idJointUsual, idClipNote}) show(item(id), rig);
        for (const int id : {idAnimation, idAnimationName, idAnimationSave, idLength, idRepeat, idKeys, idKeyCopy, idKeyPaste, idKeyDelete, idKeyStraight}) show(item(id), keys);
        for (const char* text : {"Animation", "Animation name", "Seconds", "Keys: when something is bent"}) show(labels_[text], keys);
        for (const auto& [id, on] : {std::pair{idKeysPage, keys}, {idPhysicsPage, physics}, {idPaintPage, softPaint}}) show(item(id), animate), check(id, on);
        for (const int id : {idSoftWhat, idSoftAmount, idSoftStrength, idSoftAmountNumber, idSoftStrengthNumber, idSoftSize, idSoftSmooth, idSoftBothSides, idSoftFill, idSoftClear}) show(item(id), softPaint);
        for (const char* text : {"The brush paints", "Amount", "Each touch", "Blue is 0, green is 50 and red is 100."}) show(labels_[text], softPaint);
        for (const int id : {idSubstance, idSoftness, idSpringsBack, idWobble, idSoftnessNumber, idSpringsBackNumber, idWobbleNumber, idRipples, idHold, idFall, idHitFrom, idHitTime, idHitSpeed}) show(item(id), physics);
        for (const char* text : {"This part is made of", "Softness", "Springs back", "Wobble", "Its joint is", "Falls from this many meters", "What hits the model", "after", "seconds, at", "m/s"}) show(labels_[text], physics);
        if (!view_->physicsShown()) physicsUndo_.clear(), physicsRedo_.clear();
        show(item(idPoseHelp), rig || animate);
        for (int i = 0; i < 3; ++i) show(item(idJoint + i), rig), show(item(idFacing + i), rig);
        for (const char* text : {"This part is", "Goes along with", "Joint: left / right, up / down, front / back", "See it move", "See it turn: up / down, around, lean"}) show(labels_[text], rig);
        show(item(idStep), shape || rig); // joints move in steps as well
        show(labels_["Step"], shape || rig);
        for (int i = 0; i < static_cast<int>(palette.size()); ++i) show(item(idColors + i), shape || skin);
        show(item(idMoreColors), shape || skin);
        for (const int id : {idTransparency, idTransparencyNumber}) show(item(id), shape || skin);
        show(labels_["Transparency"], shape || skin);
        show(labels_["Color"], shape || skin);
        for (const int id : {idBrush, idErase, idFill, idPick, idPaintShape, idBrushSize, idStrength, idSoft, idBothSides, idGuides, idTogether, idDetail, idClearSkin, idSheet, idInsertGrid, idRemoveGrid, idGridWidth, idGridHeight,
                             idGlow, idGlowStrength, idGlowReach, idDarkness, idMaterial, idHeight, idPattern, idStamp, idLayers, idLayerNew, idLayerCopy, idLayerMerge, idLayerDelete,
                             idLayerUp, idLayerDown, idLayerName, idLayerShown, idLayerStrength}) show(item(id), skin);
        for (const char* text : {"Pixels", "Width", "Height", "Brush size", "Strength", "Glow", "Light strength", "Reach", "Material", "Stamp"}) show(labels_[text], skin);
        for (const int id : {idBend, idMoveJoints, idAttach, idStraight, idChain, idBending}) show(item(id), rig);
        for (const int id : {idPlayClip, idKeyBefore, idTimeline, idKeyAfter, idTime}) show(item(id), animate);
        layOut(); // the picture is less high while painting
        for (const auto& [id, name] : layerNames) check(id, id == layer());
        SetFocus(window_);
        InvalidateRect(window_, nullptr, TRUE);
    }

    // Opens a place. The model, the code and what is selected stay as they are in the others.
    void go(Place place) {
        if (view_->busy()) view_->cancel();
        applyBoxes();
        if (place != Place::world) test_.reset();
        place_ = place;
        view_->showBlank(place == Place::scene);
        const bool picture = place == Place::scene || place == Place::models;
        showLayer(); // also gives everything its size
        ShowWindow(static_cast<HWND>(kernel_.get<Platform>().nativeWindow()), picture && !editsScene() ? SW_SHOWNA : SW_HIDE);
        if (scene_) ShowWindow(scene_->window(), place == Place::scene ? SW_SHOWNA : SW_HIDE);
        if (editsScene()) scene_->lookAtDisk();
        if (code_) ShowWindow(code_->window(), place == Place::code ? SW_SHOWNA : SW_HIDE);
        showBar();
        shownAt_ = kernel_.get<Platform>().secondsSinceStart();
        showModel();
        if (picture) sayHelp();
        if (place == Place::scene && !editsScene()) say(game_.empty() ? "Choose a game at the top right, or make a new one there." : "Choose a scene at the top left to build it, or make a new one there. The other places are at the top.");
        if (place == Place::code) {
            code_->focus();
            code_->lookAtDisk();
        }
    }

    void showBar() {
        check(idGoScene, place_ == Place::scene);
        check(idGoModels, place_ == Place::models);
        check(idCode, place_ == Place::code);
        check(idTest, place_ == Place::world);
        const std::string text = test_ ? "Stop viewing" : "View in editor";
        if (textOf(item(idTest)) != text) SetWindowTextW(item(idTest), wide(text).c_str());
    }

    // F5 and Shift+F11 work in every place, also while typing.
    // Whether a scene is open in the Scene place, which has a picture of its own.
    [[nodiscard]] bool editsScene() const { return place_ == Place::scene && scene_ && scene_->isOpen(); }

    bool placeKey(const MSG& message) {
        if (message.message != WM_KEYDOWN || (message.lParam & (1 << 30)) != 0) return false;
        const bool code = message.wParam == VK_F11 && GetKeyState(VK_SHIFT) < 0;
        if (message.wParam != VK_F5 && !code) return false;
        PostMessageW(window_, WM_COMMAND, static_cast<WPARAM>(code ? idCode : idTest), 0);
        return true;
    }

    [[nodiscard]] int layer() const {
        return view_->paintingSkins() ? idSkinLayer : view_->editingRig() ? idRigLayer : view_->animating() ? idAnimateLayer : idShapeLayer;
    }

    void chooseLayer(int id) {
        if (place_ != Place::models) go(Place::models);
        const bool skin = id == idSkinLayer;
        applyBoxes();
        if (skin) showStamps();
        if (id == idAnimateLayer) view_->animate(true);
        else view_->editRig(id == idRigLayer);
        view_->paintSkins(skin);
        if (id == idRigLayer || id == idAnimateLayer) showClips();
        if (skin && view_->tiles) {
            view_->turnTo(0, 0);
            view_->frame();
        }
        showLayer();
        showModel();
        sayHelp();
    }

    // ---- Layers of paint, materials and stamps ----

    void showLayers() {
        const auto* part = editor_.selectedPart();
        const std::size_t count = part ? layerCount(*part) : 0, now = view_->layer();
        std::vector<std::string> names;
        for (std::size_t i = count; i-- > 0;) {
            const PaintLayer layer = layerOf(*part, i);
            names.push_back(layer.name + (layer.shown ? "" : "  (hidden)") + (layer.strength < 1 ? "  " + std::to_string(std::lround(layer.strength * 100)) + "%" : ""));
        }
        if (names != shownLayers_) {
            fill(idLayers, names);
            shownLayers_ = names;
        }
        const LRESULT line = part ? static_cast<LRESULT>(count - 1 - now) : LB_ERR;
        if (SendMessageW(item(idLayers), LB_GETCURSEL, 0, 0) != line) SendMessageW(item(idLayers), LB_SETCURSEL, static_cast<WPARAM>(line), 0);
        const PaintLayer layer = part ? layerOf(*part, now) : PaintLayer{};
        if (!typedIn(idLayerName)) setText(idLayerName, layer.name);
        check(idLayerShown, part && layer.shown);
        const auto strength = std::find(layerStrengths.begin(), layerStrengths.end(), static_cast<int>(std::lround(layer.strength * 100)));
        const LRESULT chosen = part && strength != layerStrengths.end() ? strength - layerStrengths.begin() : CB_ERR;
        if (SendMessageW(item(idLayerStrength), CB_GETCURSEL, 0, 0) != chosen) SendMessageW(item(idLayerStrength), CB_SETCURSEL, static_cast<WPARAM>(chosen), 0);
        for (const int id : {idLayers, idLayerName, idLayerShown, idLayerStrength}) enable(id, part);
        for (const int id : {idLayerNew, idLayerCopy}) enable(id, part && count < mostPaintLayers);
        enable(idLayerDelete, count > 1);
        enable(idLayerUp, now + 1 < count);
        for (const int id : {idLayerDown, idLayerMerge}) enable(id, part && now > 0);

        // What the paint is made of. Picking from the model can also give something that is not in the lists.
        const auto same = [&](int id, const std::vector<NamedSurface>& kinds, const auto& fits) {
            const auto found = std::find_if(kinds.begin(), kinds.end(), [&](const NamedSurface& kind) { return fits(kind.surface); });
            const LRESULT wanted = found == kinds.end() ? CB_ERR : found - kinds.begin();
            if (SendMessageW(item(id), CB_GETCURSEL, 0, 0) != wanted) SendMessageW(item(id), CB_SETCURSEL, static_cast<WPARAM>(wanted), 0);
        };
        same(idMaterial, materialKinds(), [&](const Surface& each) { return each.shine == view_->surface.shine && each.metal == view_->surface.metal; });
        same(idHeight, heightKinds(), [&](const Surface& each) { return each.raised == view_->surface.raised; });
        if (SendMessageW(item(idPattern), CB_GETCURSEL, 0, 0) != static_cast<LRESULT>(view_->pattern)) SendMessageW(item(idPattern), CB_SETCURSEL, static_cast<WPARAM>(view_->pattern), 0);
        if (view_->skinTool != SkinTool::stamp && SendMessageW(item(idStamp), CB_GETCURSEL, 0, 0) != 0) SendMessageW(item(idStamp), CB_SETCURSEL, 0, 0);
    }

    void applyLayerName() {
        if (!typedIn(idLayerName)) return;
        const std::string name = textOf(item(idLayerName));
        SendMessageW(item(idLayerName), EM_SETMODIFY, FALSE, 0);
        const auto* part = editor_.selectedPart();
        if (part && !name.empty() && !view_->busy()) {
            const PaintLayer now = layerOf(*part, view_->layer());
            if (now.name != name) view_->setThisLayer(name, now.shown, now.strength);
        }
        showModel();
    }

    // Stamps are small pictures: those that come with the editor, and then those in the folder stamps of the game.
    void showStamps() {
        stamps_.clear();
        for (const fs::path& folder : {programFolder() / "base-stamps", game_.empty() ? fs::path() : game_ / "stamps"}) {
            std::error_code problem;
            std::vector<fs::path> found;
            for (fs::directory_iterator entry(folder, problem), end; !problem && entry != end; entry.increment(problem)) {
                if (lowercase(toText(entry->path().extension())) == ".png") found.push_back(entry->path());
            }
            std::sort(found.begin(), found.end());
            stamps_.insert(stamps_.end(), found.begin(), found.end());
        }
        SendMessageW(item(idStamp), CB_RESETCONTENT, 0, 0);
        SendMessageW(item(idStamp), CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"No stamp"));
        SendMessageW(item(idStamp), CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"The copied face"));
        for (const auto& stamp : stamps_) SendMessageW(item(idStamp), CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(stamp.stem().c_str()));
        SendMessageW(item(idStamp), CB_SETCURSEL, 0, 0);
    }

    void chooseStamp(std::size_t line) {
        view_->stamp = {};
        if (line == 0) {
            view_->chooseSkinTool(SkinTool::brush);
            return;
        }
        std::string problem;
        if (line == 1) {
            view_->stamp = view_->copiedPaint();
            if (view_->stamp.width == 0) problem = "Nothing is copied yet. Point at a painted face and press Ctrl+C first.";
        } else try {
            view_->stamp = readImage(stamps_.at(line - 2));
            if (std::max(view_->stamp.width, view_->stamp.height) > GridSize::most) problem = "That picture is too large for a stamp. The most is 256 x 256 pixels.";
        } catch (const std::exception& error) {
            problem = error.what();
        }
        if (!problem.empty()) view_->stamp = {};
        view_->chooseSkinTool(problem.empty() ? SkinTool::stamp : SkinTool::brush);
        showModel();
        say(problem.empty() ? "Click a face with a grid to put the stamp there. It goes on the chosen layer." : problem);
    }

    void keepStamp() {
        view_->pointAt(clicked_.x, clicked_.y);
        if (game_.empty() || !view_->copyFace()) return;
        std::vector<AskField> fields{{.label = "Name", .value = "stamp"}, {.kind = AskField::Kind::note, .label = "It becomes a picture in the folder stamps of the game, and a choice in the list of stamps."}};
        const bool yes = ask(window_, theme_.dark(), "Keep as a stamp", fields, "Save", [&](const std::vector<AskField>& all) -> std::string {
            const std::string& name = all[0].value;
            if (const std::string wrong = nameProblem(name); !wrong.empty()) return wrong;
            const fs::path file = game_ / "stamps" / toPath(name + ".png");
            if (fs::exists(file)) return "There is already a stamp named " + name;
            fs::create_directories(file.parent_path());
            writeImage(view_->copiedPaint(), file);
            return "";
        });
        if (!yes) return;
        showStamps();
        say("Saved the stamp " + fields[0].value + ". Choose it in the list of stamps to use it.");
    }

    // ---- Joints and animations ----

    void showClips() {
        clips_ = usualClips();
        std::string problem;
        if (!game_.empty()) try {
            for (auto& own : loadClips(game_)) {
                const auto usual = std::find_if(clips_.begin(), clips_.end(), [&](const Clip& each) { return each.name == own.name; });
                if (usual != clips_.end()) *usual = std::move(own);
                else clips_.push_back(std::move(own));
            }
        } catch (const std::exception& error) {
            problem = error.what();
        }
        SendMessageW(item(idClip), CB_RESETCONTENT, 0, 0);
        SendMessageW(item(idClip), CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Nothing"));
        for (const auto& clip : clips_) SendMessageW(item(idClip), CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(wide(clip.name).c_str()));
        SendMessageW(item(idClip), CB_SETCURSEL, 0, 0);
        SendMessageW(item(idAnimation), CB_RESETCONTENT, 0, 0);
        SendMessageW(item(idAnimation), CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"New animation"));
        for (const auto& clip : clips_) SendMessageW(item(idAnimation), CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(wide(clip.name).c_str()));
        showChosenAnimation();
        if (!problem.empty()) say(problem);
    }

    // What to do now, in the rig and animate layers.
    void showPoseHelp() {
        const auto* part = editor_.selectedPart();
        std::string text;
        if (editor_.model().parts.empty()) {
            text = "Open a model first: double-click one under Start from or Saved models, at the left.";
        } else if (view_->paintingPhysics()) {
            text = part && part->substance.paint ? part->name + " is painted. Press Play to see it move. Shift smooths, and dragging the background turns the view."
                                                 : "1. Choose what to paint, and how much.\n2. Drag over the spots that should move.\n3. Press Play. What is not painted keeps following the animation.";
        } else if (view_->physicsShown()) {
            const Happening& happening = view_->clips.clip().happening;
            text = !hasPhysics(editor_.model()) && !happening.any()
                       ? "1. Click a part, or choose it in Parts.\n2. Say what it is made of, such as jelly, or make its joint loose.\n3. Press Play."
                       : part ? part->name + " is chosen. Press Play to see the physics. The slider goes to any moment of it. Keys goes back to bending parts."
                              : "Press Play to see the physics. Click a part to change what it is made of. Keys goes back to bending parts.";
        } else if (view_->animating()) {
            text = view_->clips.clip().joints.empty()
                       ? "1. Drag an arm or a leg to bend it.\n2. Move the slider above the picture to a later time.\n3. Bend it another way, and press Play."
                       : "Each key is a time when something is bent. Move the slider and drag a part to make one, or click a key below to change it. The model moves smoothly between them.";
        } else if (view_->previewing()) {
            text = "This only shows how the model moves. Press Stand straight, above the picture, to work on the rig again.";
        } else if (editor_.selection().size() > 1) {
            text = "To make these " + std::to_string(editor_.selection().size()) + " joints bend with each other, choose how in the list above the picture. The first one leads. To make a tail of them, press Chain.";
        } else if (const std::string leader = view_->leader(); part && view_->rigTool() == RigTool::bend && !leader.empty()) {
            text = leader == part->name ? "Other joints copy " + part->name + ". Drag it to bend them all. The list above the picture changes how they bend."
                                        : part->name + " copies " + leader + ". Drag " + leader + " to bend them all. Drag this one to change only this one.";
        } else if (view_->rigTool() == RigTool::joint) {
            text = part ? "Drag the blue dot of " + part->name + " to the place where it should bend, such as the shoulder of an arm." : "A blue dot is where a part bends. Drag one to move it.";
        } else if (view_->rigTool() == RigTool::attach) {
            text = "Drag a part onto the one that carries it. Drag a hand onto an arm, for example, and the hand goes along when the arm moves.";
        } else {
            text = "1. Press Rig it for me.\n2. Drag an arm or a leg to try it.\n3. Wrong place? Drag its dot in Move joints.\n4. For a tail, click it and press Chain.";
        }
        if (text != shownPoseHelp_) SetWindowTextW(item(idPoseHelp), wide(shownPoseHelp_ = text).c_str());
    }

    void showRigTools() {
        const auto* part = editor_.selectedPart();
        const bool ready = part && !view_->previewing();
        const std::array<int, 3> tools{idBend, idMoveJoints, idAttach};
        for (std::size_t i = 0; i < tools.size(); ++i) check(tools[i], static_cast<std::size_t>(view_->rigTool()) == i);
        enable(idStraight, view_->previewing() || view_->bent());
        enable(idChain, part);
        enable(idBending, part && !view_->previewing());
        SendMessageW(item(idBending), CB_SETCURSEL, static_cast<WPARAM>(view_->bending()), 0);
        for (const int id : {idRole, idJointTop, idJointMiddle, idJointBottom, idJointUsual}) enable(id, ready);
        if (!view_->previewing() && SendMessageW(item(idClip), CB_GETCURSEL, 0, 0) != 0) SendMessageW(item(idClip), CB_SETCURSEL, 0, 0);

        // The names that animations know, after its own when that is another one.
        const std::string name = part ? part->name : "";
        if (name != shownRole_ || roles_.empty()) {
            shownRole_ = name;
            roles_ = partRoles();
            if (std::find(roles_.begin(), roles_.end(), name) == roles_.end()) roles_.insert(roles_.begin(), name);
            SendMessageW(item(idRole), CB_RESETCONTENT, 0, 0);
            for (const auto& role : roles_) SendMessageW(item(idRole), CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(wide(role).c_str()));
            SendMessageW(item(idRole), CB_SETCURSEL, static_cast<WPARAM>(std::find(roles_.begin(), roles_.end(), name) - roles_.begin()), 0);
        }

        const auto line = SendMessageW(item(idClip), CB_GETCURSEL, 0, 0);
        std::string note;
        if (line > 0 && !editor_.model().parts.empty()) {
            const std::size_t moved = view_->movedBy(clips_.at(static_cast<std::size_t>(line - 1)));
            note = moved == 0 ? "Moves nothing. Set This part is first." : "Moves " + std::to_string(moved) + " of the " + std::to_string(editor_.model().parts.size()) + " parts.";
        }
        if (textOf(item(idClipNote)) != note) SetWindowTextW(item(idClipNote), wide(note).c_str());
    }

    // ---- Making animations ----

    void showChosenAnimation() {
        const std::string& name = view_->clips.clip().name;
        const auto found = std::find_if(clips_.begin(), clips_.end(), [&](const Clip& each) { return each.name == name; });
        SendMessageW(item(idAnimation), CB_SETCURSEL, found == clips_.end() ? 0 : static_cast<WPARAM>(found - clips_.begin() + 1), 0);
    }

    // The key at the time that is shown.
    [[nodiscard]] bool keyHere() const {
        const auto times = view_->clips.times();
        return std::any_of(times.begin(), times.end(), [&](double time) { return std::abs(time - view_->time()) < 0.002; });
    }

    void showTime() {
        const double length = view_->clips.clip().length;
        const int most = std::max(static_cast<int>(std::ceil(length / timeStep - 1e-6)), 1);
        if (SendMessageW(item(idTimeline), TBM_GETRANGEMAX, 0, 0) != most) SendMessageW(item(idTimeline), TBM_SETRANGE, TRUE, MAKELPARAM(0, std::min(most, 32767)));
        const int at = view_->time() >= length ? most : static_cast<int>(std::lround(view_->time() / timeStep));
        if (SendMessageW(item(idTimeline), TBM_GETPOS, 0, 0) != at) SendMessageW(item(idTimeline), TBM_SETPOS, TRUE, at);
        char text[64];
        std::snprintf(text, sizeof(text), "%.2f of %.2f s", view_->time(), length);
        if (textOf(item(idTime)) != text) SetWindowTextW(item(idTime), wide(text).c_str());
    }

    void showPhysicsTools() {
        const auto* part = editor_.selectedPart();
        const Substance substance = part ? part->substance : Substance{};
        const auto& usual = usualSubstances();
        Substance alike = substance;
        alike.hold = Hold::stiff;
        alike.ripples = false;
        const bool painted = part && substance.paint;
        const auto found = painted ? usual.end() : std::find_if(usual.begin(), usual.end(), [&](const NamedSubstance& each) { return each.substance == alike || (each.substance.softness <= 0 && alike.softness <= 0); });
        SendMessageW(item(idSubstance), CB_SETCURSEL, part ? static_cast<WPARAM>(found - usual.begin()) : static_cast<WPARAM>(-1), 0);
        SendMessageW(item(idHold), CB_SETCURSEL, part ? static_cast<WPARAM>(substance.hold) : static_cast<WPARAM>(-1), 0);
        for (const auto& [id, value] : {std::pair{idSoftness, substance.softness}, {idSpringsBack, substance.springsBack}, {idWobble, substance.wobble}}) {
            SendMessageW(item(id), TBM_SETPOS, TRUE, std::lround(value / substanceStep));
            setText(id + 3, part ? number(value) : "");
        }
        for (const int id : {idSubstance, idHold}) enable(id, part);
        enable(idSoftness, part && !painted); // the paint says it for each spot
        const bool ripples = substance.soft() && substance.ripples;
        check(idRipples, ripples);
        enable(idRipples, part && substance.soft());
        enable(idSpringsBack, part && substance.soft() && !ripples);
        enable(idWobble, part && !ripples && (painted ? substance.hold != Hold::stiff : !substance.still()));
        SendMessageW(item(idSoftWhat), CB_SETCURSEL, static_cast<WPARAM>(view_->softBrush.what), 0);
        for (const auto& [id, value] : {std::pair{idSoftAmount, view_->softBrush.value}, {idSoftStrength, view_->softBrush.strength}}) {
            SendMessageW(item(id), TBM_SETPOS, TRUE, std::lround(value / substanceStep));
            setText(id + 2, number(value));
        }
        check(idSoftSmooth, view_->softBrush.smooth);
        check(idSoftBothSides, view_->softBothSides);
        enable(idSoftFill, part);
        enable(idSoftClear, painted);
        const Happening& happening = view_->clips.clip().happening;
        const bool hit = happening.hit != Happening::Hit::none;
        SendMessageW(item(idHitFrom), CB_SETCURSEL, static_cast<WPARAM>(happening.hit), 0);
        for (const auto& [id, value] : {std::pair{idFall, happening.fall}, {idHitTime, happening.hitTime}, {idHitSpeed, happening.hitSpeed}}) {
            if (!typedIn(id)) setText(id, number(value));
        }
        for (const int id : {idHitTime, idHitSpeed}) enable(id, hit);
    }

    // Changes the parts that are selected.
    void changeSubstance(const std::function<void(Substance&)>& change) {
        const auto* part = editor_.selectedPart();
        if (!part) return;
        Substance substance = part->substance;
        change(substance);
        if (substance == part->substance) return showPhysicsTools();
        physicsUndo_.push_back(true);
        physicsRedo_.clear();
        view_->setSubstance(substance);
        view_->goTo(0);
    }

    void changeHappening(const Happening& happening) {
        if (happening == view_->clips.clip().happening) return;
        physicsUndo_.push_back(false);
        physicsRedo_.clear();
        view_->clips.setHappening(happening);
        view_->goTo(0);
    }

    // The boxes about falling and being hit.
    void applyHappening() {
        if (!typedIn(idFall) && !typedIn(idHitTime) && !typedIn(idHitSpeed)) return;
        Happening happening = view_->clips.clip().happening;
        std::string problem;
        for (const auto& [id, target, least] : {std::tuple{idFall, &happening.fall, 0.0}, {idHitTime, &happening.hitTime, 0.0}, {idHitSpeed, &happening.hitSpeed, 0.1}}) {
            if (!typedIn(id)) continue;
            SendMessageW(item(id), EM_SETMODIFY, FALSE, 0);
            const std::string text = textOf(item(id));
            double value = 0;
            const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
            if (result.ec == std::errc{} && result.ptr == text.data() + text.size() && value >= least && value <= 100) *target = value;
            else problem = "This box needs a number from " + number(least) + " to 100.";
        }
        changeHappening(happening);
        if (view_->physicsShown()) showPhysicsTools();
        if (!problem.empty()) say(problem);
    }

    // Undoes what was last done on this page, which can be in the model or in the animation.
    void undoPhysics(bool redo) {
        auto &from = redo ? physicsRedo_ : physicsUndo_, &to = redo ? physicsUndo_ : physicsRedo_;
        if (from.empty()) return;
        const bool model = from.back();
        from.pop_back();
        to.push_back(model);
        if (model) redo ? editor_.redo() : editor_.undo();
        else redo ? view_->clips.redo() : view_->clips.undo();
        view_->goTo(0);
    }

    void showAnimation() {
        const Clip& clip = view_->clips.clip();
        const bool any = !editor_.model().parts.empty(), keys = !clip.joints.empty();
        if (!typedIn(idLength)) setText(idLength, number(clip.length));
        check(idRepeat, clip.repeat);
        std::vector<std::string> lines;
        const auto times = view_->clips.times();
        for (const double time : times) {
            std::string line = number(time) + " s:  ", names;
            for (const auto& [joint, each] : clip.joints) {
                if (std::none_of(editor_.model().parts.begin(), editor_.model().parts.end(), [&](const ModelPart& part) { return part.name == joint; })) continue; // for other models
                if (std::any_of(each.begin(), each.end(), [&](const ClipKey& key) { return std::abs(key.time - time) < 0.002; })) names += (names.empty() ? "" : ", ") + joint;
            }
            lines.push_back(line + names);
        }
        if (lines != shownKeys_) {
            fill(idKeys, lines);
            shownKeys_ = lines;
        }
        LRESULT here = -1;
        for (std::size_t i = 0; i < times.size(); ++i) {
            if (std::abs(times[i] - view_->time()) < 0.002) here = static_cast<LRESULT>(i);
        }
        if (SendMessageW(item(idKeys), LB_GETCURSEL, 0, 0) != here) SendMessageW(item(idKeys), LB_SETCURSEL, static_cast<WPARAM>(here), 0);
        for (const int id : {idPlayClip, idKeyCopy}) enable(id, any);
        enable(idKeyPaste, !copied_.empty());
        enable(idKeyDelete, here >= 0);
        enable(idKeyStraight, keys);
        enable(idAnimationSave, !clip.empty());
        for (const int id : {idKeyBefore, idKeyAfter}) enable(id, keys);
        const std::string play = view_->playing() ? "Stop" : "Play";
        if (textOf(item(idPlayClip)) != play) SetWindowTextW(item(idPlayClip), wide(play).c_str());
        showTime();
    }

    void applyLength() {
        if (!typedIn(idLength)) return;
        SendMessageW(item(idLength), EM_SETMODIFY, FALSE, 0);
        const std::string text = textOf(item(idLength));
        double value = 0;
        const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
        const bool good = result.ec == std::errc{} && result.ptr == text.data() + text.size() && value >= timeStep && value <= 600;
        if (good) view_->clips.setLength(value);
        view_->goTo(view_->time());
        if (!good) say("An animation can take from " + number(timeStep) + " to 600 seconds.");
    }

    void startAnimation(Clip clip) {
        view_->clips.start(std::move(clip));
        SetWindowTextW(item(idAnimationName), wide(view_->clips.clip().name).c_str());
        SendMessageW(item(idLength), EM_SETMODIFY, FALSE, 0);
        showChosenAnimation();
        view_->goTo(0);
        sayHelp();
    }

    // False when the person wants to stay with the animation that is not saved.
    bool mayLeaveAnimation() {
        if (!view_->clips.changed() || view_->clips.clip().empty()) return true;
        const std::string& name = view_->clips.clip().name;
        const std::wstring question = L"Save the changes to " + (name.empty() ? std::wstring(L"the new animation") : L"the animation \"" + wide(name) + L"\"") + L"?";
        const int answer = MessageBoxW(window_, question.c_str(), L"The Accursed Engine", MB_YESNOCANCEL | MB_ICONQUESTION);
        return answer == IDNO || (answer == IDYES && saveAnimation());
    }

    bool saveAnimation() {
        applyLength();
        applyHappening();
        const std::string name = textOf(item(idAnimationName));
        if (const std::string problem = nameProblem(name); !problem.empty()) {
            MessageBoxW(window_, wide(name.empty() ? "Give the animation a name first." : problem).c_str(), L"The Accursed Engine", MB_OK | MB_ICONINFORMATION);
            if (view_->physicsShown()) view_->showPhysics(false), showLayer(), showModel();
            if (view_->animating()) SetFocus(item(idAnimationName));
            return false;
        }
        if (game_.empty()) {
            const fs::path game = askForGame(window_);
            if (game.empty()) return false;
            useGame(game);
            showFiles();
        }
        const fs::path path = game_ / "animations" / toPath(name + ".txt");
        if (name != view_->clips.clip().name && fs::exists(path) &&
            MessageBoxW(window_, (L"There is already an animation named \"" + wide(name) + L"\". Replace it?").c_str(), L"The Accursed Engine", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES) {
            return false;
        }
        if (code_ && !code_->mayLeave()) return false; // it may be this file that was changed there
        view_->clips.rename(name);
        saveClip(view_->clips.clip(), path);
        view_->clips.markSaved();
        showClips();
        showModel();
        if (code_) code_->refresh();
        const auto& usual = usualClips();
        const bool replaces = std::any_of(usual.begin(), usual.end(), [&](const Clip& each) { return each.name == name; });
        say(replaces ? "Saved. This game now uses your " + name + " instead of the one that comes with the engine." : "Saved. Use it in a scene with: animation = " + name);
        return true;
    }

    // To the key before or after the time that is shown.
    void stepKey(bool later) {
        std::optional<double> found;
        for (const double time : view_->clips.times()) {
            if (later && time > view_->time() + 0.002 && !found) found = time;
            if (!later && time < view_->time() - 0.002) found = time;
        }
        if (found) view_->goTo(*found);
    }

    void showRig() {
        const auto joint = view_->activeJoint();
        const std::array<double, 3> place = joint ? std::array<double, 3>{joint->x, joint->y, joint->z} : std::array<double, 3>{};
        const Facing& facing = view_->triedFacing();
        // Down is shown as 270 to 360, the way it is measured in game files.
        const std::array<double, 3> turn{facing.up < 0 ? facing.up + 360 : facing.up, facing.across, facing.lean};
        for (int i = 0; i < 3; ++i) {
            if (!typedIn(idJoint + i)) setText(idJoint + i, joint ? number(place[static_cast<std::size_t>(i)]) : "");
            enable(idJoint + i, joint && !view_->previewing());
            if (!typedIn(idFacing + i)) setText(idFacing + i, number(turn[static_cast<std::size_t>(i)]));
        }
        enable(idParent, joint && !view_->previewing());
        enable(idGuess, !editor_.model().parts.empty() && !view_->previewing());
        std::vector<std::string> lines{"Nothing"};
        for (const auto& name : view_->possibleParents()) lines.push_back(name);
        const std::string parent = joint ? view_->activeParent() : "";
        if (lines == parents_ && parent == shownParent_) return;
        parents_ = lines;
        shownParent_ = parent;
        SendMessageW(item(idParent), CB_RESETCONTENT, 0, 0);
        for (const auto& line : lines) SendMessageW(item(idParent), CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(wide(line).c_str()));
        const auto chosen = std::find(lines.begin() + 1, lines.end(), parent);
        SendMessageW(item(idParent), CB_SETCURSEL, parent.empty() || chosen == lines.end() ? 0 : static_cast<WPARAM>(chosen - lines.begin()), 0);
    }

    // Takes in a place typed for the joint, or a way to turn.
    void applyRig() {
        const auto read = [&](int first, std::array<double, 3> values, double most) -> std::optional<std::array<double, 3>> {
            bool any = false;
            for (int i = 0; i < 3; ++i) {
                if (!typedIn(first + i)) continue;
                SendMessageW(item(first + i), EM_SETMODIFY, FALSE, 0);
                const std::string text = textOf(item(first + i));
                double value = 0;
                const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
                if (result.ec != std::errc{} || result.ptr != text.data() + text.size() || !(std::abs(value) <= most)) {
                    showModel();
                    say("\"" + text + "\" is not a number that can be used here.");
                    return std::nullopt;
                }
                values[static_cast<std::size_t>(i)] = value;
                any = true;
            }
            return any ? std::optional(values) : std::nullopt;
        };
        if (const auto joint = view_->activeJoint()) {
            if (const auto place = read(idJoint, {joint->x, joint->y, joint->z}, 1000)) {
                view_->setJoint({(*place)[0], (*place)[1], (*place)[2]});
                showModel();
            }
        }
        const Facing before = view_->triedFacing();
        if (const auto turn = read(idFacing, {before.up, before.across, before.lean}, 3600)) {
            view_->tryFacing({.across = (*turn)[1], .up = (*turn)[0], .lean = (*turn)[2]});
            showModel();
            say(canLook((*turn)[0]) ? "Players and NPCs turn in steps of 1.5 degrees. Set all three to 0 to go back to the joints."
                                    : "Looking stops straight up at 90, and straight down at 270.");
        }
    }

    // ---- The flat picture of a skin ----

    // Where each side of the chosen cuboid is on the sheet, and the inventory picture below them.
    struct Sheet {
        int side = 0, gap = 0, words = 0;
        [[nodiscard]] RECT of(int number) const {
            const int x = number % 3 * (side + gap), y = number / 3 * (side + gap + words) + words;
            return {x, y, x + side, y + side};
        }
        [[nodiscard]] int below() const { return 2 * (side + gap + words); }
    };
    [[nodiscard]] Sheet sheet() const {
        RECT area{};
        GetClientRect(item(idSheet), &area);
        const int dpi = static_cast<int>(GetDpiForWindow(window_)), gap = MulDiv(6, dpi, 96), words = MulDiv(17, dpi, 96);
        const int inventory = MulDiv(50, dpi, 96);
        return {std::max(static_cast<int>(std::min((area.right - 2 * gap) / 3, (area.bottom - inventory - 2 * gap - 3 * words) / 2)), 8), gap, words};
    }

    // Where the active grid is, when there are no six sides. As large as fits.
    [[nodiscard]] RECT gridPlace(const PixelArea& grid) const {
        const Sheet places = sheet();
        RECT area{};
        GetClientRect(item(idSheet), &area);
        const double pixel = std::min(static_cast<double>(area.right) / grid.width, static_cast<double>(places.below() - places.words) / grid.height);
        return {0, places.words, std::max(static_cast<int>(pixel * grid.width), 1), places.words + std::max(static_cast<int>(pixel * grid.height), 1)};
    }

    static void drawImage(HDC to, const RECT& area, const Image& image, const RECT& from, const Color& under) {
        const int width = from.right - from.left, height = from.bottom - from.top;
        std::vector<std::uint8_t> pixels(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4);
        const std::array<float, 3> base{under.blue, under.green, under.red};
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                const auto* source = &image.pixels[(static_cast<std::size_t>(from.top + y) * static_cast<std::size_t>(image.width) + static_cast<std::size_t>(from.left + x)) * 4];
                auto* target = &pixels[(static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)) * 4];
                const float share = source[3] / 255.0f;
                for (std::size_t d = 0; d < 3; ++d) target[d] = static_cast<std::uint8_t>(std::lround(base[d] * 255 * (1 - share) + source[2 - d] * share));
            }
        }
        BITMAPINFO info{};
        info.bmiHeader = {sizeof(BITMAPINFOHEADER), width, -height, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
        SetStretchBltMode(to, width > area.right - area.left ? HALFTONE : COLORONCOLOR);
        StretchDIBits(to, area.left, area.top, area.right - area.left, area.bottom - area.top, 0, 0, width, height, pixels.data(), &info, DIB_RGB_COLORS, SRCCOPY);
    }

    // A line around the pixels that glow: yellow for all around, and blue for a direction.
    static void drawGlow(HDC to, const RECT& area, const Image& image, const RECT& from) {
        if (image.glow.empty()) return;
        const int width = from.right - from.left, height = from.bottom - from.top;
        const auto kind = [&](int x, int y) {
            if (x < 0 || y < 0 || x >= width || y >= height) return Glow::none;
            return image.glowAt(static_cast<std::size_t>(from.top + y) * static_cast<std::size_t>(image.width) + static_cast<std::size_t>(from.left + x));
        };
        const auto across = [&](int x) { return area.left + MulDiv(area.right - area.left, x, width); };
        const auto down = [&](int y) { return area.top + MulDiv(area.bottom - area.top, y, height); };
        const HBRUSH around = CreateSolidBrush(RGB(255, 225, 60)), directed = CreateSolidBrush(RGB(70, 190, 255));
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                const Glow glow = kind(x, y);
                if (glow == Glow::none) continue;
                const HBRUSH brush = glow == Glow::around ? around : directed;
                const RECT whole{across(x), down(y), std::max(across(x + 1), across(x) + 1), std::max(down(y + 1), down(y) + 1)};
                const auto line = [&](int nx, int ny, const RECT& place) {
                    if (kind(nx, ny) != glow) FillRect(to, &place, brush);
                };
                line(x - 1, y, {whole.left, whole.top, whole.left + 1, whole.bottom});
                line(x + 1, y, {whole.right - 1, whole.top, whole.right, whole.bottom});
                line(x, y - 1, {whole.left, whole.top, whole.right, whole.top + 1});
                line(x, y + 1, {whole.left, whole.bottom - 1, whole.right, whole.bottom});
            }
        }
        DeleteObject(around);
        DeleteObject(directed);
    }

    void drawSheet(HDC screen, const RECT& area) {
        // Drawn out of sight first, so it does not flicker.
        const HDC to = CreateCompatibleDC(screen);
        const HBITMAP canvas = CreateCompatibleBitmap(screen, area.right, area.bottom);
        const HGDIOBJ oldCanvas = SelectObject(to, canvas), oldFont = SelectObject(to, font_);
        FillRect(to, &area, theme_.back());
        SetBkMode(to, TRANSPARENT);
        SetTextColor(to, theme_.colors().text);
        const auto write = [&](const std::string& text, int x, int y) { TextOutW(to, x, y, wide(text).c_str(), static_cast<int>(wide(text).size())); };
        const auto edge = [&](const RECT& around) { FrameRect(to, &around, theme_.border()); };
        const Sheet places = sheet();
        if (const auto* part = view_ ? editor_.selectedPart() : nullptr) {
            const int detail = view_->detail(*part);
            const Image skin = part->skin ? *part->skin : clearSkin(*part, isCuboid(*part) ? detail : 8);
            if (isCuboid(*part)) {
                for (int i = 0; i < 6; ++i) {
                    const RECT place = places.of(i);
                    std::string name = sideName(static_cast<Side>(i));
                    name[0] = static_cast<char>(name[0] - 'a' + 'A');
                    write(name, place.left, place.top - places.words);
                    const int x = i % 3 * detail, y = i / 3 * detail;
                    drawImage(to, place, skin, {x, y, x + detail, y + detail}, part->color);
                    edge(place);
                    drawGlow(to, place, skin, {x, y, x + detail, y + detail});
                }
            } else if (const auto grid = view_->activeGrid()) {
                const PixelArea pixels = part->grids->grids.at(static_cast<std::size_t>(*grid));
                write("Grid " + std::to_string(*grid + 1) + " of " + std::to_string(part->grids->grids.size()) + ". Paint here or on the model.", 0, 0);
                const RECT place = gridPlace(pixels);
                drawImage(to, place, *part->gridSkin, {pixels.x, pixels.y, pixels.x + pixels.width, pixels.y + pixels.height}, part->color);
                edge(place);
                drawGlow(to, place, *part->gridSkin, {pixels.x, pixels.y, pixels.x + pixels.width, pixels.y + pixels.height});
            } else {
                write("Use the brush on it, or Insert grid.", 0, 0);
                const int size = places.below() - places.words;
                const RECT place{0, places.words, size, places.words + size};
                drawImage(to, place, skin, {0, 0, skin.width, skin.height}, part->color);
                edge(place);
            }
            const int size = static_cast<int>(area.bottom) - places.below() - 2;
            const RECT inventory{0, places.below(), size, places.below() + size};
            if (size > 8) {
                const Image picture = inventoryPicture(editor_.model());
                drawImage(to, inventory, picture, {0, 0, picture.width, picture.height}, {0.75f, 0.75f, 0.77f});
                edge(inventory);
                write("Inventory", size + 6, places.below());
                const RECT color{area.right - size, places.below(), area.right, places.below() + size};
                const HBRUSH brush = CreateSolidBrush(toWindows(view_->paint));
                FillRect(to, &color, brush);
                DeleteObject(brush);
                edge(color);
                write("Paint", color.left - MulDiv(36, static_cast<int>(GetDpiForWindow(window_)), 96), places.below() + size - places.words);
            }
        }
        BitBlt(screen, 0, 0, area.right, area.bottom, to, 0, 0, SRCCOPY);
        SelectObject(to, oldFont);
        SelectObject(to, oldCanvas);
        DeleteObject(canvas);
        DeleteDC(to);
    }

    // The pixel of the skin, or of the grids, at a place on the sheet.
    [[nodiscard]] std::optional<Pixel> pixelOnSheet(int x, int y) const {
        const auto* part = editor_.selectedPart();
        if (part && !isCuboid(*part)) {
            const auto grid = view_->activeGrid();
            if (!grid) return std::nullopt;
            const PixelArea pixels = part->grids->grids.at(static_cast<std::size_t>(*grid));
            const RECT place = gridPlace(pixels);
            if (x < place.left || y < place.top || x >= place.right || y >= place.bottom) return std::nullopt;
            return Pixel{pixels.x + (x - place.left) * pixels.width / (place.right - place.left), pixels.y + (y - place.top) * pixels.height / (place.bottom - place.top)};
        }
        if (!part) return std::nullopt;
        const Sheet places = sheet();
        const int detail = view_->detail(*part);
        for (int i = 0; i < 6; ++i) {
            const RECT place = places.of(i);
            if (x < place.left || y < place.top || x >= place.right || y >= place.bottom) continue;
            return Pixel{i % 3 * detail + (x - place.left) * detail / places.side, i / 3 * detail + (y - place.top) * detail / places.side};
        }
        return std::nullopt;
    }

    // The mouse on the sheet paints on the side it is over.
    void paintOnSheet(int x, int y) {
        if (const auto pixel = pixelOnSheet(x, y)) view_->paintFlat(*pixel);
    }

    LRESULT receiveSheet(HWND window, UINT message, WPARAM first, LPARAM second) {
        const auto x = static_cast<short>(LOWORD(second)), y = static_cast<short>(HIWORD(second));
        switch (message) {
        case WM_PAINT: {
            PAINTSTRUCT paint{};
            const HDC to = BeginPaint(window, &paint);
            RECT area{};
            GetClientRect(window, &area);
            if (area.right > 0 && area.bottom > 0) drawSheet(to, area);
            EndPaint(window, &paint);
            return 0;
        }
        case WM_ERASEBKGND: return 1;
        case WM_LBUTTONDOWN:
            SetFocus(window_);
            SetCapture(window);
            paintOnSheet(x, y);
            return 0;
        case WM_MOUSEMOVE:
            if (GetCapture() == window && (first & MK_LBUTTON) && (view_->skinTool == SkinTool::brush || view_->skinTool == SkinTool::erase) && view_->painting()) paintOnSheet(x, y);
            else if (const auto pixel = pixelOnSheet(x, y)) view_->pointAtFlat(*pixel); // for Ctrl+C and Ctrl+V
            return 0;
        case WM_LBUTTONUP: ReleaseCapture(); return 0;
        case WM_CAPTURECHANGED: view_->endStroke(); return 0;
        default: return DefWindowProcW(window, message, first, second);
        }
    }

    static LRESULT CALLBACK handleSheet(HWND window, UINT message, WPARAM first, LPARAM second) {
        auto* self = reinterpret_cast<EditorWindow*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (!self || !self->view_) return DefWindowProcW(window, message, first, second);
        try {
            return self->receiveSheet(window, message, first, second);
        } catch (const std::exception& error) {
            self->say(error.what());
            return 0;
        }
    }

    // ---- Showing what is being worked on ----

    void say(const std::string& text) { SetWindowTextW(status_, wide(text).c_str()); }

    void sayHelp() {
        if (place_ == Place::scene) {
            say("Choose what to work on in the bar at the top, or right-click here. Drag to turn the view, hold Shift to slide it, and use the wheel to zoom.");
            return;
        }
        if (editor_.model().parts.empty()) {
            say(saved_.empty() ? "The scene is empty. Double-click a base model under Start from, or press Add for a first part."
                               : "The scene is empty. Double-click a saved model to open it, or start a new one from the list above.");
            return;
        }
        if (view_->paintingSkins()) {
            say("Paint on the model, or on the sides at the right. B brush, L line, U box, E erase, G fill, I pick, T grid. On a face: Ctrl+C copy, Ctrl+V paste, R turn, F flip.");
            return;
        }
        if (view_->editingRig()) {
            const char* tools[] = {"Drag a part to bend it around its blue dot. This is only to try it, and Stand straight puts it back.",
                                   "Drag a blue dot to move the joint of a part. Click a part to choose it.", "Drag a part onto the one that it should go along with."};
            say(view_->previewing() ? "This only shows how it moves. Stand straight goes back to the rig." : tools[static_cast<int>(view_->rigTool())]);
            return;
        }
        if (view_->paintingPhysics()) {
            say("Drag over a part to paint it. Hold Shift to smooth. Space plays and stops. Drag the background to turn the view.");
            return;
        }
        if (view_->physicsShown()) {
            say("Space plays and stops the physics. Click a part to choose it, and hold Shift for more. Drag the background to turn the view.");
            return;
        }
        if (view_->animating()) {
            say("Move the slider to a time, then drag a part to bend it. Space plays and stops. Drag the background to turn the view.");
            return;
        }
        if (view_->sculpting()) {
            const ModelPart* part = editor_.selectedPart();
            say(part && (part->mesh ? part->mesh->faces.size() : 6) < 90 ? "This part has too few points to sculpt. Press More detail a few times first."
                                                                        : "Drag over the part to shape it. Hold Shift to smooth. Drag the background to turn the view. Esc goes back.");
            return;
        }
        if (view_->editingShape()) {
            say("Click points, edges or faces, with Shift for more. G moves, R rotates, S scales, E extrudes, I insets, Ctrl+R and K cut, Ctrl+B bevels. Tab goes back.");
            return;
        }
        const char* tools[] = {"Drag a part, or a colored handle, to move it.", "Drag a part, or a colored ring, to turn it.",
                               "Drag a side of a part to stretch it.", "Click a part to color it."};
        say(std::string(tools[static_cast<int>(view_->tool())]) + " Drag the background to turn the view, or hold Shift to slide it. The wheel zooms.");
    }

    // The line of mirrorNames for the active part.
    [[nodiscard]] int mirrorNow() const {
        const auto at = editor_.selected();
        return !at ? 0 : editor_.model().parts.at(*at).symmetric ? 1 : editor_.mirrorLinked(*at) ? 2 : 0;
    }
    void keepMirrored(int how) {
        const int now = mirrorNow();
        if (how == now) return;
        if (now == 1) view_->keepSymmetric(false);
        if (now == 2) editor_.linkMirror(false);
        if (how == 1) view_->keepSymmetric(true);
        if (how == 2) editor_.linkMirror(true);
        view_->refresh();
        showModel();
        const ModelPart* part = editor_.selectedPart();
        if (how == 2 && part && std::abs(part->position.x) < 0.01) say("The copy is in the same place, because this part is in the middle. Move it to one side, and the copy goes to the other.");
    }

    [[nodiscard]] std::string textOf(HWND box) const {
        std::wstring text(static_cast<std::size_t>(GetWindowTextLengthW(box)) + 1, L'\0');
        text.resize(static_cast<std::size_t>(GetWindowTextW(box, text.data(), static_cast<int>(text.size()))));
        return trimmed(narrow(text));
    }

    void setText(int id, const std::string& text) {
        if (textOf(item(id)) != text) SetWindowTextW(item(id), wide(text).c_str());
        SendMessageW(item(id), EM_SETMODIFY, FALSE, 0);
    }

    static std::string number(double value) {
        char text[32];
        std::snprintf(text, sizeof(text), "%.4f", value);
        std::string result = text;
        result.erase(result.find_last_not_of('0') + 1);
        if (result.back() == '.') result.pop_back();
        return result == "-0" ? "0" : result;
    }

    // Brings every list, box and button up to date.
    void showModel() {
        const auto& parts = editor_.model().parts;
        std::vector<std::string> names;
        for (const auto& part : parts) names.push_back(part.name);
        if (names != shownParts_) {
            fill(idParts, names);
            shownParts_ = names;
        }
        for (std::size_t i = 0; i < parts.size(); ++i) {
            const bool shown = SendMessageW(item(idParts), LB_GETSEL, i, 0) > 0;
            if (shown != editor_.isSelected(i)) SendMessageW(item(idParts), LB_SETSEL, !shown, static_cast<LPARAM>(i));
        }

        const auto* part = editor_.selectedPart();
        setText(idPartName, part ? part->name : "");
        const std::array<double, 9> values = part ? std::array<double, 9>{part->position.x, part->position.y, part->position.z,
                                                                         part->size.x, part->size.y, part->size.z,
                                                                         part->turn.x, part->turn.y, part->turn.z}
                                                  : std::array<double, 9>{};
        for (int i = 0; i < 9; ++i) {
            setText(idNumbers + i, part ? number(values[static_cast<std::size_t>(i)]) : "");
            enable(idNumbers + i, part);
        }
        for (const int id : {idPartName, idCopy, idMirror}) enable(id, part);
        const auto* clearPart = part ? part : parts.size() == 1 ? &parts.front() : nullptr;
        enable(idTransparency, clearPart);
        if (!clearing_) SendMessageW(item(idTransparency), TBM_SETPOS, TRUE, clearPart ? std::lround(clearPart->transparency / substanceStep) : 0);
        setText(idTransparencyNumber, clearPart ? number(clearPart->transparency) : "");
        const bool shaping = view_->editingShape(), chosen = view_->elementsSelected() > 0;
        enable(idDelete, shaping ? chosen : part && editor_.selection().size() < parts.size());
        enable(idEditShape, part || parts.size() == 1);
        for (const int id : {idPoints, idEdges, idFaces, idLoopCut, idKnife, idMergeClose}) enable(id, shaping);
        for (const int id : {idExtrude, idInset, idSubdivide, idGridFaces, idBevel, idMerge, idSeparate}) enable(id, shaping && chosen);
        enable(idJoin, !shaping && editor_.selection().size() > 1);
        for (const int id : {idSmooth, idLiveMirror, idSculpt}) enable(id, part);
        enable(idDetailMore, view_->canAddDetail());
        check(idSmooth, part && part->smooth);
        check(idSculpt, view_->sculpting());
        SendMessageW(item(idLiveMirror), CB_SETCURSEL, static_cast<WPARAM>(mirrorNow()), 0);
        if (layer() == idShapeLayer && place_ == Place::models && (IsWindowVisible(item(idSculptTool)) != FALSE) != view_->sculpting()) {
            showSculpting(true);
            sayHelp();
        }
        check(idEditShape, shaping);
        const int element = idPoints + static_cast<int>(view_->element());
        for (const int id : {idPoints, idEdges, idFaces}) check(id, shaping && id == element);

        if (view_->paintingSkins()) {
            const std::array<int, 5> tools{idBrush, idErase, idFill, idPick, idInsertGrid};
            for (std::size_t i = 0; i < tools.size(); ++i) check(tools[i], static_cast<std::size_t>(view_->skinTool) == i);
            if (SendMessageW(item(idPaintShape), CB_GETCURSEL, 0, 0) != static_cast<LRESULT>(view_->paintShape)) SendMessageW(item(idPaintShape), CB_SETCURSEL, static_cast<WPARAM>(view_->paintShape), 0);
            showDetail();
            showLayers();
            enable(idClearSkin, part && (part->skin || part->gridSkin));
            enable(idRemoveGrid, view_->activeGrid().has_value());
            enable(idSoft, part && !isCuboid(*part));
            if (SendMessageW(item(idGlow), CB_GETCURSEL, 0, 0) != static_cast<LRESULT>(view_->glow)) SendMessageW(item(idGlow), CB_SETCURSEL, static_cast<WPARAM>(view_->glow), 0);
            check(idDarkness, view_->darkShown());
            for (const int id : {idGlowStrength, idGlowReach}) {
                enable(id, part != nullptr);
                if (!typedIn(id)) setText(id, part ? number(id == idGlowStrength ? part->glowStrength : part->glowReach) : "");
            }
            // The sheet only needs drawing again when something on it changed.
            std::vector<const void*> now{part ? part->skin.get() : nullptr, part ? part->mesh.get() : nullptr};
            for (const auto& each : parts) now.push_back(each.skin.get()), now.push_back(each.gridSkin.get()), now.push_back(each.grids.get());
            now.push_back(reinterpret_cast<const void*>(static_cast<std::uintptr_t>(view_->activeGrid().value_or(-1) + 1)));
            now.push_back(reinterpret_cast<const void*>(static_cast<std::uintptr_t>(toWindows(view_->paint))));
            now.push_back(reinterpret_cast<const void*>(static_cast<std::uintptr_t>(editor_.selected().value_or(999))));
            if (now != shownSheet_) InvalidateRect(item(idSheet), nullptr, FALSE);
            shownSheet_ = std::move(now);
        }

        if (view_->editingRig()) showRig(), showRigTools();
        if (view_->animating()) showAnimation();
        if (view_->physicsShown()) showPhysicsTools();
        if (view_->editingRig() || view_->animating()) showPoseHelp();

        // While something follows the mouse, the line below tells what it is doing.
        const std::string doing = view_->status();
        if (!doing.empty()) say(doing);
        else if (!shownDoing_.empty() || shaping != shownShaping_ || parts.empty() != shownEmpty_) sayHelp();
        shownEmpty_ = parts.empty();
        shownDoing_ = doing;
        shownShaping_ = shaping;
        enable(idUndo, view_->physicsShown() ? !physicsUndo_.empty() : view_->animating() ? view_->clips.canUndo() : editor_.canUndo());
        enable(idRedo, view_->physicsShown() ? !physicsRedo_.empty() : view_->animating() ? view_->clips.canRedo() : editor_.canRedo());
        enable(idSave, !parts.empty());
        enable(idType, !parts.empty());
        enable(idEmpty, !parts.empty());
        for (const int id : {idPlay, idMainMenu, idExport}) enable(id, !game_.empty());

        const std::string open = (!name_.empty() ? name_ : parts.empty() ? "Models" : "New model") + (unsaved() ? " (not saved)" : "") + " - ";
        const std::string scene = editsScene() ? scene_->scene() + " - " : "";
        const std::string title = (place_ == Place::models ? open : place_ == Place::scene ? scene : place_ == Place::code ? "Code - " : place_ == Place::world ? "View in editor - " : "") + "The Accursed Engine";
        if (title != shownTitle_) SetWindowTextW(window_, wide(shownTitle_ = title).c_str());
    }

    [[nodiscard]] bool typedIn(int id) const { return SendMessageW(item(id), EM_GETMODIFY, 0, 0) != 0; }

    // How many pixels the chosen part or grid has.
    void showDetail() {
        const auto* part = editor_.selectedPart();
        std::vector<int> choices = part ? view_->shownChoices() : std::vector<int>{};
        const GridSize now = part ? view_->shownSize() : GridSize{};
        if (!typedIn(idGridWidth) && !typedIn(idGridHeight)) { // not while the person is typing
            setText(idGridWidth, part ? std::to_string(now.width) : "");
            setText(idGridHeight, part ? std::to_string(now.height) : "");
        }
        for (const int id : {idGridWidth, idGridHeight}) enable(id, view_->anySize());
        if (part && (now.width != now.height || std::find(choices.begin(), choices.end(), now.width) == choices.end())) choices.insert(choices.begin(), 0); // the first line is then a size of its own
        if (choices == details_ && now == shownDetail_) return;
        details_ = choices;
        shownDetail_ = now;
        SendMessageW(item(idDetail), CB_RESETCONTENT, 0, 0);
        for (std::size_t i = 0; i < choices.size(); ++i) {
            const GridSize size = choices[i] == 0 ? now : GridSize{choices[i], choices[i]};
            const std::wstring text = std::to_wstring(size.width) + L" x " + std::to_wstring(size.height);
            SendMessageW(item(idDetail), CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(text.c_str()));
            if (size == now) SendMessageW(item(idDetail), CB_SETCURSEL, i, 0);
        }
    }

    void check(int id, bool on) {
        if ((SendMessageW(item(id), BM_GETCHECK, 0, 0) == BST_CHECKED) != on) SendMessageW(item(id), BM_SETCHECK, on ? BST_CHECKED : BST_UNCHECKED, 0);
    }

    void enable(int id, bool on) {
        if ((IsWindowEnabled(item(id)) != FALSE) == on) return;
        // A switched-off button would keep the keyboard to itself.
        if (!on && GetFocus() == item(id)) SetFocus(window_);
        EnableWindow(item(id), on);
    }

    void fill(int id, const std::vector<std::string>& lines) {
        SendMessageW(item(id), LB_RESETCONTENT, 0, 0);
        for (const auto& line : lines) SendMessageW(item(id), LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(wide(line).c_str()));
    }

    [[nodiscard]] const ModelKind& kind() const { return modelKinds().at(static_cast<std::size_t>(kind_)); }
    [[nodiscard]] fs::path savedFolder(const ModelKind& of) const { return game_ / "models" / of.folder; }

    void showFiles() {
        if (scene_) scene_->refresh();
        // A game can bring its own base models as well.
        bases_.clear();
        std::vector<std::string> names;
        std::vector<fs::path> folders{programFolder() / "base-models" / kind().folder};
        if (!game_.empty()) folders.push_back(game_ / "base-models" / kind().folder);
        for (const auto& folder : folders) {
            for (const auto& name : modelNames(folder)) {
                bases_.push_back(folder / toPath(name + ".txt"));
                names.push_back(name);
            }
        }
        fill(idBases, names);
        showSaved();
        showComparisons();
    }

    // The saved models of every kind, with a picture of each.
    void showSaved() {
        saved_ = savedModels(game_);
        const HWND list = item(idModels);
        const int size = MulDiv(48, static_cast<int>(GetDpiForWindow(window_)), 96);
        const HIMAGELIST made = ImageList_Create(size, size, ILC_COLOR32, static_cast<int>(saved_.size()), 1);
        std::map<fs::path, Thumbnail> kept;
        SendMessageW(list, WM_SETREDRAW, FALSE, 0);
        SendMessageW(list, LVM_DELETEALLITEMS, 0, 0);
        SendMessageW(list, LVM_REMOVEALLGROUPS, 0, 0);
        SendMessageW(list, LVM_ENABLEGROUPVIEW, TRUE, 0);
        SendMessageW(list, LVM_SETIMAGELIST, LVSIL_NORMAL, reinterpret_cast<LPARAM>(made));
        SendMessageW(list, LVM_SETICONSPACING, 0, MAKELPARAM(size + MulDiv(16, size, 48), size + MulDiv(36, size, 48)));
        for (std::size_t kind = 0; kind < modelKinds().size(); ++kind) {
            std::wstring title = wide(modelKinds()[kind].title);
            LVGROUP group{};
            group.cbSize = sizeof(group);
            group.mask = LVGF_HEADER | LVGF_GROUPID;
            group.pszHeader = title.data();
            group.iGroupId = static_cast<int>(kind);
            SendMessageW(list, LVM_INSERTGROUP, static_cast<WPARAM>(-1), reinterpret_cast<LPARAM>(&group));
        }
        for (std::size_t i = 0; i < saved_.size(); ++i) {
            const Thumbnail& picture = kept[saved_[i].file] = thumbnailOf(saved_[i]);
            const HBITMAP bitmap = scaled(picture.image, size);
            ImageList_Add(made, bitmap, nullptr);
            DeleteObject(bitmap);
            std::wstring name = wide(saved_[i].name);
            LVITEMW line{};
            line.mask = LVIF_TEXT | LVIF_IMAGE | LVIF_GROUPID;
            line.iItem = line.iImage = static_cast<int>(i);
            line.iGroupId = static_cast<int>(saved_[i].kind);
            line.pszText = name.data();
            SendMessageW(list, LVM_INSERTITEMW, 0, reinterpret_cast<LPARAM>(&line));
        }
        SendMessageW(list, WM_SETREDRAW, TRUE, 0);
        thumbnails_ = std::move(kept);
        if (const HIMAGELIST old = std::exchange(pictures_, made)) ImageList_Destroy(old);
        markOpen();
    }

    // Shows in the list which model is open.
    void markOpen() {
        for (std::size_t i = 0; i < saved_.size(); ++i) {
            const bool open = !name_.empty() && saved_[i].name == name_ && saved_[i].kind == static_cast<std::size_t>(kind_);
            LVITEMW state{};
            state.stateMask = LVIS_SELECTED | LVIS_FOCUSED;
            state.state = open ? LVIS_SELECTED | LVIS_FOCUSED : 0;
            SendMessageW(item(idModels), LVM_SETITEMSTATE, i, reinterpret_cast<LPARAM>(&state));
            if (open) SendMessageW(item(idModels), LVM_ENSUREVISIBLE, i, FALSE);
        }
    }

    // A model's picture, made again only when one of its files changed.
    struct Thumbnail {
        std::array<fs::file_time_type, 2> changed{};
        Image image;
    };
    [[nodiscard]] Thumbnail thumbnailOf(const SavedModel& saved) const {
        Thumbnail result;
        std::error_code ignored;
        result.changed = {fs::last_write_time(saved.file, ignored), fs::last_write_time(fs::path(saved.file).replace_extension(".png"), ignored)};
        if (const auto known = thumbnails_.find(saved.file); known != thumbnails_.end() && known->second.changed == result.changed) return known->second;
        try {
            result.image = inventoryPicture(loadModel(saved.file, saved.name + ".txt"));
        } catch (const std::exception&) {
            result.image = {}; // it stays in the list, and opening it tells what is wrong
        }
        return result;
    }

    // The picture with sharp pixels, on the color of the list.
    [[nodiscard]] HBITMAP scaled(const Image& image, int size) const {
        BITMAPINFO info{};
        info.bmiHeader = {sizeof(BITMAPINFOHEADER), size, -size, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
        void* bits = nullptr;
        const HBITMAP bitmap = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!bitmap) throw std::runtime_error("Windows could not make a picture for the list");
        const COLORREF under = theme_.colors().field;
        const std::array<int, 3> base{GetBValue(under), GetGValue(under), GetRValue(under)};
        auto* to = static_cast<std::uint8_t*>(bits);
        for (int y = 0; y < size; ++y) {
            for (int x = 0; x < size; ++x, to += 4) {
                std::array<int, 4> from{};
                if (image.width > 0 && image.height > 0) {
                    const std::size_t at = (static_cast<std::size_t>(y * image.height / size) * static_cast<std::size_t>(image.width) + static_cast<std::size_t>(x * image.width / size)) * 4;
                    for (std::size_t d = 0; d < 4; ++d) from[d] = image.pixels[at + d];
                }
                for (std::size_t d = 0; d < 3; ++d) to[d] = static_cast<std::uint8_t>((from[2 - d] * from[3] + base[d] * (255 - from[3])) / 255);
                to[3] = 255;
            }
        }
        return bitmap;
    }

    // ---- Games ----

    void remember() {
        if (!game_.empty()) settings_.game = game_;
        settings_.write();
    }

    // The games that can be chosen, and a last line to look for another.
    void showGames() {
        games_ = gamesNear(programFolder());
        const auto isOpen = [&](const fs::path& game) {
            std::error_code problem;
            return game == game_ || fs::equivalent(game, game_, problem);
        };
        auto open = game_.empty() ? games_.end() : std::find_if(games_.begin(), games_.end(), isOpen);
        if (!game_.empty() && open == games_.end()) open = games_.insert(games_.begin(), game_);
        SendMessageW(item(idGame), CB_RESETCONTENT, 0, 0);
        for (const auto& game : games_) SendMessageW(item(idGame), CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(game.filename().c_str()));
        SendMessageW(item(idGame), CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"New game..."));
        SendMessageW(item(idGame), CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"Another game..."));
        // None is chosen yet when there is no game.
        SendMessageW(item(idGame), CB_SETCURSEL, open == games_.end() ? static_cast<WPARAM>(-1) : static_cast<WPARAM>(open - games_.begin()), 0);
    }

    void useGame(const fs::path& game) {
        game_ = game;
        if (code_) code_->useGame(game_);
        if (scene_) scene_->useGame(game_);
        remember();
        showGames();
    }

    // A game was chosen from the list.
    void chooseGame(std::size_t line) {
        if (line == games_.size()) {
            showGames();
            newGame();
            return;
        }
        openGame(line < games_.size() ? games_[line] : askForGame(window_));
    }

    // Asks about everything that is not saved. False when the person wants to stay.
    [[nodiscard]] bool mayLeaveAll() { return mayLeave() && mayLeaveAnimation() && (!code_ || code_->mayLeave()) && (!scene_ || scene_->mayLeave()); }

    void openGame(const fs::path& game) {
        if (!game.empty() && game != game_ && mayLeaveAll()) {
            stopTest();
            view_->showAlone(); // the terrain belongs to the other game
            useGame(game);
            startAnimation({}); // as do the animations
            showClips();
            chooseKind(kind_);
            go(place_);
        } else {
            showGames(); // back to the one that is open
        }
    }

    // ---- Making games ----

    void newGame() {
        const fs::path beside = game_.empty() || game_.parent_path() == programFolder() ? documents() : game_.parent_path();
        std::vector<AskField> fields{{.label = "Name", .value = "My game"},
                                     {.kind = AskField::Kind::folder, .label = "In the folder", .value = toText(beside)},
                                     {.kind = AskField::Kind::choice, .label = "First scene", .value = sceneStarts().front(), .choices = sceneStarts()},
                                     {.kind = AskField::Kind::check, .label = "With a main menu and world creation", .value = "yes"}};
        fs::path made;
        const bool yes = ask(window_, theme_.dark(), "New game", fields, "Make the game", [&](const std::vector<AskField>& all) -> std::string {
            if (!fs::is_directory(toPath(all[1].value))) return "There is no folder " + all[1].value;
            made = makeGame(toPath(all[1].value), all[0].value, startOf(all[2].value), all[3].value == "yes");
            return "";
        });
        if (!yes) return;
        openGame(made);
        if (game_ == made) scene_->open("world");
    }

    void newScene() {
        if (game_.empty()) {
            newGame();
            return;
        }
        std::vector<AskField> fields{{.label = "Name", .value = "new scene"}, {.kind = AskField::Kind::choice, .label = "Start with", .value = sceneStarts().front(), .choices = sceneStarts()}};
        const bool yes = ask(window_, theme_.dark(), "New scene", fields, "Make the scene", [&](const std::vector<AskField>& all) -> std::string {
            makeScene(game_, all[0].value, startOf(all[1].value));
            return "";
        });
        if (!yes) return;
        if (code_) code_->refresh();
        scene_->open(fields[0].value);
    }
    static std::size_t startOf(const std::string& name) { return static_cast<std::size_t>(std::find(sceneStarts().begin(), sceneStarts().end(), name) - sceneStarts().begin()); }

    // The main menu that players see first, and what they can choose when they make a world.
    void editMainMenu() {
        if (code_ && !code_->mayLeave()) return; // it may be game.txt that was changed there
        const fs::path file = game_ / "game.txt";
        const std::string before = readTextFile(file, "game.txt");
        SceneText text(before);
        const MainMenuSettings now = mainMenuOf(text);
        const std::vector<std::string> scenes = modelNames(game_ / "scenes");
        const std::string nothing = "The first scene of the game";
        std::vector<std::string> behind{nothing};
        behind.insert(behind.end(), scenes.begin(), scenes.end());
        using Kind = AskField::Kind;
        std::vector<AskField> fields{{.kind = Kind::check, .label = "This game starts with a main menu", .value = now.there || !hasMenu(text) ? "yes" : "no"},
                                     {.label = "Title", .value = now.title.empty() ? readGameInfo(game_).title : now.title},
                                     {.label = "Line under it", .value = now.text},
                                     {.kind = Kind::picture, .label = "Picture behind it", .value = now.picture},
                                     {.kind = Kind::choice, .label = "Scene behind it", .value = now.scene.empty() ? nothing : now.scene, .choices = behind},
                                     {.kind = Kind::check, .label = "Players can make many worlds", .value = now.worlds ? "yes" : "no"},
                                     {.kind = Kind::list, .label = "Kinds of worlds", .choices = scenes, .chosen = now.types},
                                     {.kind = Kind::check, .label = "Save by itself every minute", .value = now.autosave ? "yes" : "no"},
                                     {.kind = Kind::note, .label = "Each kind of world is a scene. Choices such as Easy or Hard are made in the code, with a [world choice] in game.txt."}};
        const bool yes = ask(window_, theme_.dark(), "Main menu", fields, "Save", [&](const std::vector<AskField>& all) -> std::string {
            MainMenuSettings wanted{.there = all[0].value == "yes", .title = all[1].value, .text = all[2].value, .picture = all[3].value, .scene = all[4].value == nothing ? "" : all[4].value,
                                    .worlds = all[5].value == "yes", .types = all[6].chosen, .autosave = all[7].value == "yes"};
            if (wanted.there && wanted.types.empty()) return "Choose at least one kind of world";
            if (wanted.title == readGameInfo(game_).title) wanted.title.clear(); // it follows the title of the game
            // A picture from elsewhere is copied into the game.
            fs::path copied;
            if (const fs::path from = toPath(wanted.picture); from.is_absolute()) {
                const fs::path to = game_ / "pictures" / from.filename();
                std::error_code none;
                if (!fs::equivalent(from, to, none)) {
                    if (fs::exists(to, none)) return "The game already has another picture named " + toText(from.filename());
                    fs::create_directories(to.parent_path());
                    fs::copy_file(from, to);
                    copied = to;
                }
                wanted.picture = toText(from.filename());
            }
            setMainMenu(text = SceneText(before), wanted);
            saveText(file, text.text());
            try {
                checkEverything(game_);
            } catch (const std::exception&) {
                saveText(file, before); // as it was
                std::error_code none;
                if (!copied.empty()) fs::remove(copied, none);
                throw;
            }
            return "";
        });
        if (!yes) return;
        if (code_) code_->lookAtDisk();
        showFiles();
        say(fields[0].value == "yes" ? "Saved. To see it, choose View in editor, and then Whole game." : "Saved. The game starts right away, without a main menu.");
    }
    // A game that was never given a menu gets the box checked, because that is what the person came for.
    static bool hasMenu(const SceneText& text) { return text.find("main", "menu") > 0; }

    // Makes a folder, and a zip file, that players can start without the engine.
    void exportGame() {
        if (!mayLeaveAll()) return;
        const fs::path program = programFolder() / "accursed.exe";
        if (!fs::exists(program)) throw std::runtime_error("accursed.exe is needed for this. It should be in the same folder as this program.");
        using Kind = AskField::Kind;
        const std::string title = readGameInfo(game_).title;
        const fs::path linuxProgram = programFolder() / "linux" / "accursed";
        const std::vector<std::string> systems{"Windows", "Linux", "Windows and Linux"};
        std::vector<AskField> fields{{.label = "Name", .value = problemWithName(title).empty() ? title : "My game"},
                                     {.kind = Kind::folder, .label = "In the folder", .value = toText(documents())},
                                     {.kind = Kind::choice, .label = "For", .value = systems[0], .choices = systems},
                                     {.kind = Kind::picture, .label = "Icon"},
                                     {.kind = Kind::check, .label = "Also make one zip file, to upload or send", .value = "yes"},
                                     {.kind = Kind::check, .label = "Players can open the console", .value = "no"},
                                     {.kind = Kind::note, .label = "Players do not need the engine. They start the program in the new folder. The icon can be any picture, and can be left empty. For Linux there is always a zip file, because Windows cannot mark a file in a folder as a program for Linux."}};
        fs::path made;
        const bool yes = ask(window_, theme_.dark(), "Export the game", fields, "Export", [&](const std::vector<AskField>& all) -> std::string {
            if (const std::string problem = problemWithName(all[0].value); !problem.empty()) return problem;
            if (!fs::is_directory(toPath(all[1].value))) return "There is no folder " + all[1].value;
            const bool forWindows = all[2].value != systems[1], forLinux = all[2].value != systems[0];
            if (forLinux && !fs::exists(linuxProgram)) return "The file linux\\accursed is missing next to the engine. Get it from the branch linux-build on GitHub";
            const fs::path plain = toPath(all[1].value) / toPath(all[0].value), other = toPath(all[1].value) / toPath(all[0].value + " for Linux");
            PackOptions options{.icon = toPath(all[3].value), .zip = true, .console = all[5].value == "yes"};
            made = forWindows ? plain : other;
            if (forLinux) (void)packGame(game_, linuxProgram, other, options);
            options.zip = all[4].value == "yes";
            if (forWindows) (void)packGame(game_, program, plain, options);
            return "";
        });
        if (!yes) return;
        say("Exported to " + toText(made));
        ShellExecuteW(window_, L"open", made.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }

    // The choices for "Next to". Keeps the current one if it still exists.
    void showComparisons() {
        const std::string before = comparisonName();
        comparisons_ = {{"Nothing", [this] { view_->showAlone(); }}};
        const auto plain = [this](double depth) {
            return [this, depth] { view_->showBeside({"", {{"plain", {0, 0.5, 0}, {1, 1, depth}, {}, {0.55f, 0.57f, 0.62f}}}}); };
        };
        comparisons_.push_back({"Plain block", plain(1)});
        comparisons_.push_back({"Plain tile", plain(0.05)});
        for (const char* folder : {"block", "tile", "player", "enemy", "item"}) {
            const auto of = std::find_if(modelKinds().begin(), modelKinds().end(), [&](const ModelKind& k) { return k.folder == folder; });
            for (const auto& [number, name, path] : saved_) {
                if (number != static_cast<std::size_t>(of - modelKinds().begin())) continue;
                comparisons_.push_back({of->title + ": " + name, [this, file = path, called = name] { view_->showBeside(loadModel(file, called)); }});
            }
        }
        if (!game_.empty()) try {
            auto game = std::make_shared<GameData>(loadGame(game_));
            for (const auto& [name, scene] : game->scenes) {
                comparisons_.push_back({"Terrain: " + name, [this, game, &data = scene] { view_->showIn(data); }});
            }
        } catch (const std::exception& error) {
            say(std::string("The terrain cannot be shown. ") + error.what());
        }
        SendMessageW(item(idCompare), CB_RESETCONTENT, 0, 0);
        int chosen = 0;
        for (std::size_t i = 0; i < comparisons_.size(); ++i) {
            SendMessageW(item(idCompare), CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(wide(comparisons_[i].first).c_str()));
            if (comparisons_[i].first == before) chosen = static_cast<int>(i);
        }
        SendMessageW(item(idCompare), CB_SETCURSEL, static_cast<WPARAM>(chosen), 0);
        // After a file was removed, there may be nothing left to compare with.
        if (comparisonName() != before) view_->showAlone();
    }

    [[nodiscard]] std::string comparisonName() const {
        const auto at = SendMessageW(item(idCompare), CB_GETCURSEL, 0, 0);
        return at >= 0 && static_cast<std::size_t>(at) < comparisons_.size() ? comparisons_[static_cast<std::size_t>(at)].first : "";
    }

    // ---- What the buttons do ----

    // False when the person wants to stay with the current model.
    bool mayLeave() {
        if (view_->busy()) view_->cancel();
        applyBoxes();
        if (!unsaved()) return true;
        const std::wstring question = L"Save the changes to " + (name_.empty() ? std::wstring(L"this new model") : L"\"" + wide(name_) + L"\"") + L"?";
        const int answer = MessageBoxW(window_, question.c_str(), L"The Accursed Engine", MB_YESNOCANCEL | MB_ICONQUESTION);
        return answer == IDNO || (answer == IDYES && save());
    }

    // Turns to another kind of model, with an empty scene.
    void chooseKind(int kind) {
        useKind(kind);
        startEmpty();
    }

    // Choosing another type for the open model counts as a change.
    [[nodiscard]] bool unsaved() const { return editor_.changed() || (saveKind_ != kind_ && !editor_.model().parts.empty()); }

    // What the open model will be from the next time it is saved.
    void chooseType(int kind) {
        saveKind_ = kind;
        SendMessageW(item(idType), CB_SETCURSEL, static_cast<WPARAM>(kind), 0);
    }

    void useKind(int kind) {
        kind_ = kind;
        chooseType(kind);
        view_->tiles = this->kind().folder == "tile";
        for (int i = 0; i < static_cast<int>(modelKinds().size()); ++i) {
            SendMessageW(item(idKind + i), BM_SETCHECK, i == kind_ ? BST_CHECKED : BST_UNCHECKED, 0);
        }
        name_.clear();
        showFiles();
        // The simplest useful start: the usual six-part model for players, or the first in the list.
        std::size_t first = 0;
        for (std::size_t i = 0; i < bases_.size(); ++i) {
            if (toText(bases_[i].stem()) == "AI_Block_Base_Model_6") first = i;
        }
        SendMessageW(item(idBases), LB_SETCURSEL, first, 0);
    }

    void startEmpty() {
        editor_.start({});
        name_.clear();
        showNewModel();
    }

    void startNew(std::size_t base) {
        editor_.start(loadModel(bases_.at(base), toText(bases_.at(base).filename())));
        name_.clear();
        showNewModel();
    }

    // Opens the model that is chosen in the list of saved ones, whatever its kind.
    void openChosen() {
        const auto line = SendMessageW(item(idModels), LVM_GETNEXTITEM, static_cast<WPARAM>(-1), LVNI_SELECTED);
        if (line < 0) {
            say("Choose one of the saved models first.");
            return;
        }
        const SavedModel wanted = saved_.at(static_cast<std::size_t>(line)); // saving may change the list
        if (!mayLeave()) return;
        stopTest();
        Model model = loadModel(wanted.file, wanted.name + ".txt"); // before anything changes, in case it has a mistake
        if (static_cast<std::size_t>(kind_) != wanted.kind) useKind(static_cast<int>(wanted.kind));
        editor_.start(std::move(model));
        name_ = wanted.name;
        showNewModel();
    }

    // Opens a model that was made in another program. It is only in the game once it is saved.
    void import() {
        if (!mayLeave()) return;
        const fs::path file = askForModel(window_);
        if (file.empty()) return;
        std::string ending = toText(file.extension());
        for (char& letter : ending) letter = letter >= 'A' && letter <= 'Z' ? static_cast<char>(letter + 32) : letter;
        const auto importer = modelImporters().find(ending);
        if (importer == modelImporters().end()) throw std::runtime_error("Files that end in " + ending + " cannot be imported");
        Model model = importer->second(file, toText(file.filename())); // before anything changes, in case it has a mistake
        const Vec3 size = boundsOf(model).size();
        const auto parts = model.parts.size();
        stopTest();
        startEmpty();
        editor_.change(std::move(model));
        showNewModel();
        view_->frame();
        setText(idName, toText(file.stem()));
        say("Imported " + std::to_string(parts) + (parts == 1 ? " part, " : " parts, ") + number(size.x) + " x " + number(size.y) + " x " + number(size.z) + " meters. Choose a Type and press Save to use it in the game.");
    }

    void showNewModel() {
        chooseType(kind_);
        setText(idName, name_);
        markOpen();
        shownSheet_.clear();
        view_->straighten();
        if (view_->paintingSkins()) view_->paintSkins(true); // chooses a part
        if (view_->paintingSkins() && view_->tiles) view_->turnTo(0, 0); // only the front of a tile is seen in a 2D world
        view_->refresh();
        view_->frame();
        showModel();
        sayHelp();
    }

    bool save() {
        applyBoxes();
        if (editor_.model().parts.empty()) {
            say("There is nothing to save yet.");
            return false;
        }
        const std::string name = textOf(item(idName));
        if (const std::string problem = nameProblem(name); !problem.empty()) {
            MessageBoxW(window_, wide(problem).c_str(), L"The Accursed Engine", MB_OK | MB_ICONINFORMATION);
            SetFocus(item(idName));
            return false;
        }
        if (game_.empty()) {
            // Models are kept in a game's folder, so now one is needed.
            const fs::path game = askForGame(window_);
            if (game.empty()) return false;
            useGame(game);
        }
        const bool changesType = saveKind_ != kind_;
        const ModelKind& type = modelKinds().at(static_cast<std::size_t>(saveKind_));
        const fs::path path = savedFolder(type) / toPath(name + ".txt"), old = savedFolder(kind()) / toPath(name_ + ".txt");
        if ((name != name_ || changesType) && fs::exists(path) &&
            MessageBoxW(window_, (L"There is already " + wide(type.folder == "enemy" || type.folder == "item" ? "an " : "a ") + wide(type.folder) + L" named \"" + wide(name) + L"\". Replace it?").c_str(), L"The Accursed Engine",
                        MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES) {
            return false;
        }
        if (code_ && !code_->mayLeave()) return false; // it may be this file that was changed there
        Model fitted = editor_.model();
        const bool shifted = livesInBlock(type) && fitInBlock(fitted);
        if (shifted) {
            editor_.change(std::move(fitted));
            view_->refresh();
            view_->frame();
        }
        // With the same name it moves. With a new name, the old one stays as it is.
        std::string moved;
        if (changesType && !name_.empty() && name == name_ && fs::exists(old)) {
            moved = movedText(moveModel(game_, {static_cast<std::size_t>(kind_), name, old}, static_cast<std::size_t>(saveKind_), true));
        }
        saveModel(editor_.model(), path);
        editor_.markSaved();
        if (changesType) useKind(saveKind_);
        name_ = name;
        showFiles();
        showModel();
        if (!moved.empty()) forgetCode(old);
        if (code_) code_->refresh();
        say("Saved as " + type.folder + "/" + name_ + (shifted ? " and moved inside its block." : ".") + moved + usedWith(type, name_));
        return true;
    }

    // How to use a model in the game.
    static std::string usedWith(const ModelKind& type, const std::string& name) {
        if (livesInBlock(type)) return " To build with it, add [" + type.folder + " " + name + "] to the game's code.";
        return " Use it in a scene with: model = " + type.folder + "/" + name;
    }
    static std::string movedText(const MovedModel& moved) {
        if (moved.followed == 0) return "";
        return moved.followed == 1 ? " The place that uses it follows." : " The " + std::to_string(moved.followed) + " places that use it follow.";
    }

    // The code must not bring back a file that has moved.
    void forgetCode(const fs::path& file) {
        if (code_ && code_->file() == file) code_->useGame(game_);
    }

    // Gives the model that is chosen in the list of saved ones another type.
    void moveChosen(std::size_t to) {
        const auto line = SendMessageW(item(idModels), LVM_GETNEXTITEM, static_cast<WPARAM>(-1), LVNI_SELECTED);
        if (line < 0 || (code_ && !code_->mayLeave())) return;
        const SavedModel wanted = saved_.at(static_cast<std::size_t>(line));
        if (wanted.kind == to) return;
        MovedModel moved;
        try {
            moved = moveModel(game_, wanted, to);
        } catch (const std::exception& error) {
            MessageBoxW(window_, wide(error.what()).c_str(), L"The Accursed Engine", MB_OK | MB_ICONINFORMATION);
            return;
        }
        if (name_ == wanted.name && static_cast<std::size_t>(kind_) == wanted.kind) {
            // It is the open one, which stays open with everything that was not saved yet.
            useKind(static_cast<int>(to));
            name_ = wanted.name;
            if (moved.shifted && !editor_.changed()) {
                editor_.start(loadModel(moved.file, wanted.name + ".txt"));
                view_->refresh();
                view_->frame();
            }
        }
        showFiles();
        markOpen();
        showModel();
        forgetCode(wanted.file);
        if (code_) code_->refresh();
        const ModelKind& type = modelKinds().at(to);
        say("Moved to " + type.folder + "/" + wanted.name + (moved.shifted ? " and moved inside its block." : ".") + movedText(moved) + usedWith(type, wanted.name));
    }

    // Takes in a width and height typed for the pixels.
    void applySize() {
        if (!typedIn(idGridWidth) && !typedIn(idGridHeight)) return;
        const std::array<std::string, 2> texts{textOf(item(idGridWidth)), textOf(item(idGridHeight))};
        for (const int id : {idGridWidth, idGridHeight}) SendMessageW(item(id), EM_SETMODIFY, FALSE, 0);
        std::array<int, 2> values{};
        bool good = true;
        for (std::size_t i = 0; i < 2; ++i) {
            const char* end = texts[i].data() + texts[i].size();
            const auto result = std::from_chars(texts[i].data(), end, values[i]);
            good = good && result.ec == std::errc{} && result.ptr == end && values[i] >= 1 && values[i] <= GridSize::most;
        }
        const auto* part = editor_.selectedPart();
        const bool box = part && isCuboid(*part);
        if (good) view_->setSize({values[0], values[1]});
        showModel(); // also puts back the old size after a mistake
        if (!good) say("Width and Height need whole numbers from 1 to " + std::to_string(GridSize::most) + ".");
        else if (box && editor_.selectedPart() && !isCuboid(*editor_.selectedPart())) say("Each side of this box now has a grid of its own size. Click a side to change it.");
    }

    // Takes in anything typed into the boxes about the chosen part.
    void applyBoxes() {
        applySize();
        applyLayerName();
        applyRig();
        applyLength();
        applyHappening();
        const auto* chosen = editor_.selectedPart();
        if (!chosen) return;
        ModelPart part = *chosen;
        const auto typed = [&](int id) { return SendMessageW(item(id), EM_GETMODIFY, 0, 0) != 0; };
        bool any = false;
        std::string problem;
        if (typed(idPartName)) {
            any = true;
            const std::string name = textOf(item(idPartName));
            if (name.empty() || name.find_first_of("[]") != std::string::npos) problem = "A part needs a name without [ or ].";
            else part.name = name;
        }
        const std::array<double*, 9> values{&part.position.x, &part.position.y, &part.position.z, &part.size.x, &part.size.y,
                                            &part.size.z, &part.turn.x, &part.turn.y, &part.turn.z};
        for (int i = 0; i < 9; ++i) {
            if (!typed(idNumbers + i)) continue;
            any = true;
            const std::string text = textOf(item(idNumbers + i));
            double value = 0;
            const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
            const bool good = result.ec == std::errc{} && result.ptr == text.data() + text.size() && std::isfinite(value) && std::abs(value) <= 1000;
            if (!good) problem = "\"" + text + "\" is not a number that can be used here.";
            else if (i >= 3 && i < 6 && value < 0.001) problem = "A size must be more than zero.";
            else *values[static_cast<std::size_t>(i)] = value;
        }
        const std::array<std::pair<int, double*>, 2> light{{{idGlowStrength, &part.glowStrength}, {idGlowReach, &part.glowReach}}};
        for (const auto& [id, target] : light) {
            if (!typed(id)) continue;
            any = true;
            const std::string text = textOf(item(id));
            double value = 0;
            const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
            const bool strength = id == idGlowStrength;
            const double least = strength ? 0 : 0.1, most = strength ? 100 : Light::furthest;
            if (result.ec == std::errc{} && result.ptr == text.data() + text.size() && value >= least && value <= most) *target = value;
            else problem = strength ? "Light strength needs a number from 0 to 100." : "Reach needs a number of meters from 0.1 to 200.";
            SendMessageW(item(id), EM_SETMODIFY, FALSE, 0);
        }
        if (!any) return;
        if (view_->busy()) { // something else is happening to the part, so put the boxes back
            view_->cancel();
            return;
        }
        if (problem.empty()) editor_.change(part);
        view_->refresh();
        showModel(); // also puts back the old value after a mistake
        if (!problem.empty()) say(problem);
    }

    // Zooms out when a new part would be outside the picture.
    void showSelected() {
        const Vec3 at = view_->onScreen(editor_.selectedPart()->position);
        const WindowSize size = kernel_.get<Platform>().windowSize();
        if (at.z <= 0 || at.x < 0 || at.y < 0 || at.x > size.width || at.y > size.height) view_->frame();
    }

    void useColor(COLORREF color) {
        view_->paint = fromWindows(color);
        if (view_->paintingSkins()) { // chooses the paint, and leaves the parts alone
            if (view_->skinTool != SkinTool::brush && view_->skinTool != SkinTool::fill) view_->skinTool = SkinTool::brush;
            showModel();
            return;
        }
        Model model = editor_.model();
        for (const auto i : editor_.selection()) model.parts.at(i).color = view_->paint;
        editor_.change(std::move(model));
        view_->refresh();
        showModel();
    }

    // Every selected part, while the slider moves. All of one drag is one step to undo.
    void useTransparency(bool letGo) {
        if (!view_ || (view_->busy() && !clearing_)) return;
        if (!editor_.selectedPart() && editor_.model().parts.size() == 1) editor_.select(0); // no need to click the only one
        if (!editor_.selectedPart()) return;
        if (!clearing_) editor_.beginDrag();
        clearing_ = true;
        Model model = editor_.model();
        for (const auto i : editor_.selection()) model.parts.at(i).transparency = static_cast<double>(SendMessageW(item(idTransparency), TBM_GETPOS, 0, 0)) * substanceStep;
        editor_.drag(std::move(model));
        if (letGo) {
            editor_.endDrag();
            clearing_ = false;
        }
        view_->refresh();
        showModel();
    }

    void chooseGlow(Glow glow) {
        view_->glow = glow;
        if (view_->skinTool != SkinTool::brush && view_->skinTool != SkinTool::fill) view_->chooseSkinTool(SkinTool::brush);
        showModel();
        say(glow == Glow::none ? std::string("The brush now paints without any glow.") : std::string(glowName(glow)) + ". Paint the pixels that should glow. See it in the dark shows their light.");
    }

    void moreColors() {
        CHOOSECOLORW question{};
        question.lStructSize = sizeof(question);
        question.hwndOwner = window_;
        question.rgbResult = toWindows(editor_.selectedPart() && !view_->paintingSkins() ? editor_.selectedPart()->color : view_->paint);
        question.lpCustColors = customColors_.data();
        question.Flags = CC_FULLOPEN | CC_RGBINIT;
        if (ChooseColorW(&question)) useColor(question.rgbResult);
    }

    // ---- Viewing a game in the editor ----

    [[nodiscard]] static const std::array<std::pair<const char*, TestWorld>, 4>& testWorlds() {
        static const std::array<std::pair<const char*, TestWorld>, 4> worlds{
            {{"&3D test world", {}}, {"3D test world at &night", {.night = true}}, {"&2D test world", {.flat = true}}, {"2D test world at n&ight", {.flat = true, .night = true}}}};
        return worlds;
    }

    // The button starts and stops, and asks what to look at.
    void askForTest() {
        if (test_) {
            stopTest();
            return;
        }
        if (game_.empty()) {
            const fs::path game = askForGame(window_);
            if (game.empty()) return;
            useGame(game);
            showFiles();
        }
        Menu menu;
        tests_.clear();
        const auto add = [&](const std::string& name, std::optional<TestWorld> world, const std::string& scene) {
            menu.line(idMenuTest + static_cast<int>(tests_.size()), name);
            tests_.push_back({world, scene});
        };
        if (editsScene()) add("&This scene, as it is now", {}, scene_->scene());
        add(hasMenu(SceneText(readTextFile(game_ / "game.txt", "game.txt"))) ? "&Whole game, with its main menu" : "&Whole game, from its start", {}, "");
        menu.gap();
        for (const auto& [name, world] : testWorlds()) add(name, world, "test world");
        menu.gap();
        for (const auto& scene : modelNames(game_ / "scenes")) add("Scene: " + scene, {}, scene);
        RECT place{};
        GetWindowRect(item(idTest), &place);
        choose(menu, {place.left, place.bottom});
    }

    // The open model can be seen in games before it is saved. Returns what it is called there, or nothing.
    std::string addOpenModel(GameExtras& extras) const {
        if (editor_.model().parts.empty()) return "";
        const std::string open = kind().folder + "/" + (name_.empty() ? "new model" : name_);
        extras.models[open] = std::make_shared<const Model>(editor_.model());
        return open;
    }

    void startTest(std::size_t line) {
        if (line >= tests_.size()) return;
        const auto [world, scene] = tests_[line];
        stopTest();
        if (view_->busy()) view_->cancel();
        applyBoxes();
        // Asked for again whenever a file of the game is saved.
        const auto extras = [this, world = world, scene = scene] {
            GameExtras result{.models = {}, .scenes = {}, .start = scene};
            const std::string open = addOpenModel(result);
            scene_->addTo(result);
            if (world) result.scenes[scene] = testWorldText(game_, *world, open, result);
            return result;
        };
        const Place from = place_;
        test_ = std::make_unique<TestView>(game_, window_, extras, true, settings_.captions, programFolder() / "player-settings.txt");
        before_ = from;
        shownTest_.clear();
        shownSounds_.clear();
        SendMessageW(item(idSound), CB_RESETCONTENT, 0, 0);
        go(Place::world);
        showSounds();
        SetFocus(static_cast<HWND>(test_->nativeWindow()));
    }

    // Goes back to where the viewing was started from.
    void stopTest() {
        if (test_) go(before_);
    }

    // The game has the keyboard again after a sound tool was used.
    void backToTest() {
        if (test_) SetFocus(static_cast<HWND>(test_->nativeWindow()));
    }

    // The sound that is chosen, or empty.
    [[nodiscard]] std::string chosenSound() const {
        const auto line = SendMessageW(item(idSound), CB_GETCURSEL, 0, 0);
        return line >= 0 && static_cast<std::size_t>(line) < shownSounds_.size() ? shownSounds_[static_cast<std::size_t>(line)] : "";
    }

    // Brings the sound tools up to date with the game that runs.
    void showSounds() {
        const auto& sounds = test_->audio().sounds();
        std::vector<std::string> names;
        for (const auto& [name, sound] : sounds) names.push_back(name);
        if (names != shownSounds_) {
            const std::string before = chosenSound().empty() ? testSound : chosenSound();
            shownSounds_ = names;
            SendMessageW(item(idSound), CB_RESETCONTENT, 0, 0);
            for (const auto& name : names) SendMessageW(item(idSound), CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(wide(name).c_str()));
            const auto same = std::find(names.begin(), names.end(), before);
            SendMessageW(item(idSound), CB_SETCURSEL, same == names.end() ? 0 : static_cast<WPARAM>(same - names.begin()), 0);
        }
        const std::string sound = chosenSound();
        for (const int id : {idSound, idVolume, idRange}) enable(id, !sound.empty());
        const double volume = sound.empty() ? 0 : sounds.at(sound).volume;
        const int at = static_cast<int>(std::lround(std::min<double>(volume, mostVolume) * volumeSteps));
        if (SendMessageW(item(idVolume), TBM_GETPOS, 0, 0) != at) SendMessageW(item(idVolume), TBM_SETPOS, TRUE, at);
        const std::string meters = sound.empty() ? "No sounds" : number(volume) + " meters";
        if (textOf(labels_["Meters"]) != meters) SetWindowTextW(labels_["Meters"], wide(meters).c_str());
        test_->showRange(SendMessageW(item(idRange), BM_GETCHECK, 0, 0) == BST_CHECKED ? sound : "");
        // The C key turns them on and off as well.
        if (test_->captions().shown() != settings_.captions) {
            settings_.captions = test_->captions().shown();
            remember();
        }
        check(idCaptions, settings_.captions);
    }

    // The slider was moved.
    void useVolume(bool done) {
        const std::string sound = test_ ? chosenSound() : "";
        if (sound.empty()) return;
        const double meters = static_cast<double>(SendMessageW(item(idVolume), TBM_GETPOS, 0, 0)) / volumeSteps;
        test_->audio().setVolume(sound, meters);
        showSounds();
        if (!done) return;
        say(sound == testSound ? "The test sound can now be heard " + number(meters) + " meters away. It is only in the test world."
                               : "To keep this, write volume = " + number(meters) + " under [sound " + sound + "] in the Code window.");
        backToTest();
    }

    // One step of the game that is being viewed.
    void runTest() {
        try {
            test_->update();
            showSounds();
        } catch (const std::exception& error) {
            const std::string problem = error.what();
            stopTest();
            say("The game stopped. " + problem);
            return;
        }
        if (test_->finished()) {
            stopTest();
            return;
        }
        // The game says what it has to say in its title, such as the block to build with.
        std::array<wchar_t, 512> title{};
        GetWindowTextW(static_cast<HWND>(test_->nativeWindow()), title.data(), static_cast<int>(title.size()));
        const std::string said = narrow(title.data());
        if (said == shownTest_) return;
        shownTest_ = said;
        say(said.starts_with("PROBLEM") || said.find(" - ") != std::string::npos
                ? said
                : "F5 stops. WASD walks, Space jumps, the mouse digs and builds, Q, E and the wheel move the camera. Escape: settings and keys.");
    }

    // Keys and clicks in the game belong to the game. True when it was one of those.
    bool testKey(MSG& message) {
        if (!test_ || message.hwnd != static_cast<HWND>(test_->nativeWindow())) return false;
        TranslateMessage(&message);
        DispatchMessageW(&message);
        return true;
    }

    // Everything else is about the model that is open, and is left alone while that is not seen.
    [[nodiscard]] bool worksHere(int id) const {
        if (place_ == Place::models || id >= idMenuTest) return true;
        for (const int each : {idGoScene, idGoModels, idCode, idTest, idPlay, idMainMenu, idExport, idGame, idSettings, idDark, idCaptions}) {
            if (id == each) return true;
        }
        if (place_ == Place::world) return id == idSound || id == idRange || id == idControls;
        if (place_ != Place::scene) return false;
        for (const int each : {idShapeLayer, idSkinLayer, idRigLayer, idAnimateLayer, idCorner, idFront, idSide, idTop, idPerspective, idMenuFrameAll}) {
            if (id == each) return true;
        }
        return false;
    }

    // ---- Code ----

    CodeWindow& code() {
        if (!code_) {
            code_ = std::make_unique<CodeWindow>(theme_.dark(), window_);
            code_->onShow = [this] { if (place_ != Place::code) go(Place::code); };
            code_->check = [this] { checkEverything(game_); };
            code_->onSaved = [this](const fs::path& file) { codeSaved(file); };
            code_->useGame(game_);
        }
        return *code_;
    }

    // The code of the open model, and of one of its parts when it has a heading.
    void showModelCode(const std::string& heading = "") {
        applyBoxes();
        if (name_.empty() || editor_.changed()) code().showText((name_.empty() ? "A new model" : name_) + ", not saved yet", writeModel(editor_.model()), heading);
        else code().show(savedFolder(kind()) / toPath(name_ + ".txt"), heading);
    }

    // The model that is worked on, or else the terrain next to it, or else what was open there before, or else the game.
    void showCode() {
        if (place_ == Place::code) return;
        if (code_ && (code_->changed() || (place_ != Place::models && !code_->empty()))) {
            go(Place::code);
            return;
        }
        if (!editor_.model().parts.empty()) {
            showModelCode();
            return;
        }
        if (game_.empty()) {
            const fs::path game = askForGame(window_);
            if (game.empty()) return;
            useGame(game);
            showFiles();
        }
        const std::string beside = comparisonName(), terrain = "Terrain: ";
        code().show(beside.starts_with(terrain) ? game_ / "scenes" / toPath(beside.substr(terrain.size()) + ".txt") : game_ / "game.txt");
    }

    // A file was changed in the Code window, so what is shown here follows.
    void codeSaved(const fs::path& file) {
        showFiles();
        if (const Clip& clip = view_->clips.clip(); !clip.name.empty() && !view_->clips.changed() && file == game_ / "animations" / toPath(clip.name + ".txt")) {
            try {
                startAnimation(parseClip(readTextFile(file, clip.name), clip.name, clip.name + ".txt"));
            } catch (const std::exception&) {
                return; // the Code window tells what is wrong with it
            }
        }
        if (comparisonName().starts_with("Terrain: ")) comparisons_.at(static_cast<std::size_t>(SendMessageW(item(idCompare), CB_GETCURSEL, 0, 0))).second();
        if (name_.empty() || file != savedFolder(kind()) / toPath(name_ + ".txt")) return;
        if (editor_.changed()) {
            say("The code of this model was changed too. Saving the model here replaces that.");
            return;
        }
        try {
            editor_.start(loadModel(file, name_ + ".txt"));
        } catch (const std::exception&) {
            return; // the Code window tells what is wrong with it
        }
        shownSheet_.clear();
        if (view_->paintingSkins()) view_->paintSkins(true); // chooses a part
        view_->refresh();
        showModel();
    }

    void play() {
        stopTest();
        if (!mayLeaveAll()) return;
        const fs::path program = programFolder() / "accursed.exe";
        const std::wstring argument = L"\"" + game_.wstring() + L"\"";
        if (reinterpret_cast<INT_PTR>(ShellExecuteW(window_, nullptr, program.c_str(), argument.c_str(), nullptr, SW_SHOWNORMAL)) <= 32) {
            throw std::runtime_error("Could not start accursed.exe. It should be in the same folder as this program.");
        }
    }

    void makeChain(const std::function<void()>& make) {
        try {
            make();
            showModel();
        } catch (const std::exception& error) {
            say(error.what());
        }
    }

    void command(int id, int notice) {
        if (!view_) return;
        const auto chosenIn = [&](int listId) { return SendMessageW(item(listId), LB_GETCURSEL, 0, 0); };
        const bool isBox = id == idPartName || id == idGlowStrength || id == idGlowReach || (id >= idNumbers && id < idNumbers + 9);
        if (id == idGridWidth || id == idGridHeight) {
            // Not yet when going from one box to the other, so both are used together.
            if (notice == EN_KILLFOCUS && GetFocus() != item(idGridWidth) && GetFocus() != item(idGridHeight)) applySize();
            return;
        }
        if ((id >= idJoint && id < idJoint + 3) || (id >= idFacing && id < idFacing + 3)) {
            if (notice == EN_KILLFOCUS) applyRig();
            return;
        }
        if (isBox) {
            if (notice == EN_KILLFOCUS) applyBoxes();
            return;
        }
        if (id == idLayerName) {
            if (notice == EN_KILLFOCUS) applyLayerName();
            return;
        }
        if (id == idLength) {
            if (notice == EN_KILLFOCUS) applyLength();
            return;
        }
        if (id == idFall || id == idHitTime || id == idHitSpeed) {
            if (notice == EN_KILLFOCUS) applyHappening();
            return;
        }
        if (!worksHere(id)) return;
        // Pressing something else ends whatever follows the mouse. Higher notices only tell about the keyboard.
        if (notice <= 2 && view_->busy()) view_->cancel();
        if (id >= idColors && id < idColors + static_cast<int>(palette.size())) {
            useColor(palette[static_cast<std::size_t>(id - idColors)]);
            return;
        }
        if (id >= idKind && id < idKind + static_cast<int>(modelKinds().size())) {
            if (id - idKind == kind_) return;
            if (mayLeave()) chooseKind(id - idKind);
            else for (int i = 0; i < static_cast<int>(modelKinds().size()); ++i) SendMessageW(item(idKind + i), BM_SETCHECK, i == kind_ ? BST_CHECKED : BST_UNCHECKED, 0);
            return;
        }
        const auto edited = [&] { view_->refresh(); showModel(); };
        if (view_->animating() && notice == 1 && (id == idDelete || (id == idSave && view_->clips.changed()))) id = id == idSave ? idAnimationSave : idKeyDelete; // pressed as keys
        if (layer() != idShapeLayer && (id == idCopy || id == idMirror || id == idDelete)) return; // their keys belong to the shape layer
        if (id >= idMenuTest) {
            startTest(static_cast<std::size_t>(id - idMenuTest));
            return;
        }
        if (id >= idMenuMoveTo && id < idMenuMoveTo + static_cast<int>(modelKinds().size())) {
            moveChosen(static_cast<std::size_t>(id - idMenuMoveTo));
            return;
        }
        if (id >= idMenuGlow && id < idMenuGlow + glowKinds) {
            chooseGlow(static_cast<Glow>(id - idMenuGlow));
            return;
        }
        if (id >= idMenuAdd && id < idMenuAdd + static_cast<int>(shapeKinds().size())) {
            editor_.add(shapeKinds()[static_cast<std::size_t>(id - idMenuAdd)]);
            edited();
            showSelected();
            return;
        }
        if (id >= idMenuBend && id <= idMenuBendLast) {
            const std::string problem = view_->setBending(static_cast<Bending>(id - idMenuBend));
            showModel();
            if (!problem.empty()) say(problem);
            return;
        }
        if (id >= idMenuSplit + 2 && id <= idMenuSplit + mostSplit) {
            makeChain([&] { view_->splitPart(id - idMenuSplit); });
            return;
        }
        switch (id) {
        case IDOK: // Enter was pressed
            if (GetFocus() == item(idName)) save();
            else if (GetFocus() == item(idAnimationName)) saveAnimation();
            else if (GetFocus() == item(idModels)) openChosen();
            else applyBoxes();
            break;
        case idBases:
            if (notice != LBN_DBLCLK) break;
            [[fallthrough]];
        case idNew:
            if (chosenIn(idBases) >= 0) {
                const auto at = static_cast<std::size_t>(chosenIn(idBases));
                if (mayLeave()) startNew(at);
            }
            break;
        case idOpen: openChosen(); break;
        case idImport: import(); break;
        case idEmpty:
            if (mayLeave()) startEmpty();
            break;
        case idGame:
            if (notice == CBN_SELCHANGE) chooseGame(static_cast<std::size_t>(SendMessageW(item(idGame), CB_GETCURSEL, 0, 0)));
            break;
        case idSave: save(); break;
        case idType:
            if (notice != CBN_SELCHANGE) break;
            chooseType(static_cast<int>(SendMessageW(item(idType), CB_GETCURSEL, 0, 0)));
            showModel();
            say(saveKind_ == kind_ ? "The type stays as it was." : "Press Save to make this " + std::string(modelKinds()[static_cast<std::size_t>(saveKind_)].folder == "enemy" || modelKinds()[static_cast<std::size_t>(saveKind_)].folder == "item" ? "an " : "a ") + modelKinds()[static_cast<std::size_t>(saveKind_)].folder + ".");
            break;
        case idParts:
            if (notice == LBN_SELCHANGE) {
                // Keep the order in which they were chosen, because the last one is the active part.
                std::vector<int> lines(editor_.model().parts.size());
                lines.resize(static_cast<std::size_t>(std::max<LRESULT>(SendMessageW(item(idParts), LB_GETSELITEMS, lines.size(), reinterpret_cast<LPARAM>(lines.data())), 0)));
                auto selection = editor_.selection();
                std::erase_if(selection, [&](std::size_t i) { return std::find(lines.begin(), lines.end(), static_cast<int>(i)) == lines.end(); });
                for (const int line : lines) {
                    if (std::find(selection.begin(), selection.end(), static_cast<std::size_t>(line)) == selection.end()) selection.push_back(static_cast<std::size_t>(line));
                }
                if (view_->paintingSkins() && !lines.empty()) selection = {selection.back()};
                editor_.select(std::move(selection));
                edited();
            }
            break;
        case idAdd: editor_.add(shapeKinds().at(static_cast<std::size_t>(SendMessageW(item(idShape), CB_GETCURSEL, 0, 0)))); edited(); showSelected(); break;
        case idCopy: editor_.copy(); edited(); break;
        case idMirror: editor_.mirror(); edited(); break;
        case idDelete: view_->removeSelected(); break;
        case idUndo:
        case idRedo:
            if (view_->physicsShown()) {
                undoPhysics(id == idRedo);
                break;
            }
            if (view_->animating()) {
                if (id == idUndo) view_->clips.undo();
                else view_->clips.redo();
                view_->goTo(view_->time());
                break;
            }
            if (id == idUndo) editor_.undo();
            else editor_.redo();
            edited();
            break;
        case idMove: view_->setTool(Tool::move); sayHelp(); break;
        case idRotate: view_->setTool(Tool::rotate); sayHelp(); break;
        case idResize: view_->setTool(Tool::resize); sayHelp(); break;
        case idPaint: view_->setTool(Tool::paint); sayHelp(); break;
        case idStep:
            if (notice == CBN_SELCHANGE) editor_.step = steps.at(static_cast<std::size_t>(SendMessageW(item(idStep), CB_GETCURSEL, 0, 0))).second;
            break;
        case idShapeLayer:
        case idSkinLayer:
        case idRigLayer:
        case idAnimateLayer:
            if (id != layer()) chooseLayer(id);
            break;
        case idGuess:
            view_->guessJoints();
            showModel();
            say("Every part now has a joint, guessed from its name. Drag an arm or a leg to try it.");
            break;
        case idBend:
        case idMoveJoints:
        case idAttach:
            view_->setRigTool(static_cast<RigTool>(id - idBend));
            sayHelp();
            break;
        case idChain: {
            RECT place{};
            GetWindowRect(item(idChain), &place);
            Menu menu;
            addChainLines(menu);
            choose(menu, {place.left, place.bottom});
            break;
        }
        case idMenuJoin: makeChain([&] { view_->chainSelected(); }); break;
        case idBending:
            if (notice == CBN_SELCHANGE) command(idMenuBend + static_cast<int>(SendMessageW(item(id), CB_GETCURSEL, 0, 0)), 0);
            break;
        case idStraight:
            view_->straighten();
            sayHelp();
            break;
        case idRole:
            if (notice == CBN_SELCHANGE) {
                const std::string role = roles_.at(static_cast<std::size_t>(SendMessageW(item(id), CB_GETCURSEL, 0, 0)));
                roles_.clear(); // shown again, whether it worked or not
                const std::string problem = view_->setRole(role);
                showModel();
                say(problem.empty() ? "This part is now the " + role + ", and has the joint that goes with it." : problem);
            }
            break;
        case idJointTop:
        case idJointMiddle:
        case idJointBottom:
        case idJointUsual: view_->placeJoint(static_cast<JointSpot>(id - idJointTop)); break;
        case idAnimation:
            if (notice == CBN_SELCHANGE) {
                const auto line = static_cast<std::size_t>(SendMessageW(item(id), CB_GETCURSEL, 0, 0));
                const Clip wanted = line == 0 ? Clip{} : clips_.at(line - 1); // saving may change the list
                if (mayLeaveAnimation()) startAnimation(wanted);
                else showChosenAnimation();
            }
            break;
        case idAnimationSave: saveAnimation(); break;
        case idKeysPage:
        case idPhysicsPage:
        case idPaintPage:
            applyBoxes();
            view_->showPhysics(id != idKeysPage);
            view_->paintPhysics(id == idPaintPage);
            showLayer();
            showModel();
            sayHelp();
            break;
        case idSoftWhat:
            if (notice != CBN_SELCHANGE) break;
            view_->softBrush.what = static_cast<SoftBrush::What>(SendMessageW(item(id), CB_GETCURSEL, 0, 0));
            view_->showPaint();
            break;
        case idSoftSize:
            if (notice == CBN_SELCHANGE) view_->softSize = sculptSizes.at(static_cast<std::size_t>(SendMessageW(item(id), CB_GETCURSEL, 0, 0))).second;
            break;
        case idSoftSmooth: view_->softBrush.smooth = !view_->softBrush.smooth; showPhysicsTools(); break;
        case idSoftBothSides: view_->softBothSides = !view_->softBothSides; showPhysicsTools(); break;
        case idSoftFill: view_->fillPhysics(); break;
        case idSoftClear: view_->clearPhysics(); break;
        case idSubstance:
            if (notice == CBN_SELCHANGE) {
                const auto line = static_cast<std::size_t>(SendMessageW(item(id), CB_GETCURSEL, 0, 0));
                changeSubstance([&](Substance& substance) {
                    if (line >= usualSubstances().size()) return;
                    const Hold hold = substance.hold;
                    const bool ripples = substance.ripples;
                    substance = usualSubstances()[line].substance; // also instead of its paint
                    substance.hold = hold;
                    substance.ripples = ripples;
                });
            }
            break;
        case idHold:
            if (notice == CBN_SELCHANGE) changeSubstance([&](Substance& substance) { substance.hold = static_cast<Hold>(SendMessageW(item(id), CB_GETCURSEL, 0, 0)); });
            break;
        case idRipples: changeSubstance([](Substance& substance) { substance.ripples = !substance.ripples; }); break;
        case idHitFrom:
            if (notice == CBN_SELCHANGE) {
                applyHappening();
                Happening happening = view_->clips.clip().happening;
                happening.hit = static_cast<Happening::Hit>(SendMessageW(item(id), CB_GETCURSEL, 0, 0));
                changeHappening(happening);
            }
            break;
        case idRepeat:
            view_->clips.setRepeat(!view_->clips.clip().repeat);
            showModel();
            break;
        case idKeys:
            if (notice == LBN_SELCHANGE) {
                const auto times = view_->clips.times();
                if (const auto line = chosenIn(idKeys); line >= 0 && static_cast<std::size_t>(line) < times.size()) view_->goTo(times[static_cast<std::size_t>(line)]);
            }
            break;
        case idKeyCopy:
            copied_ = view_->poseNow();
            showModel();
            say(copied_.empty() ? "Nothing is bent here yet." : "Copied. Move the slider to another time and press Paste pose.");
            break;
        case idKeyPaste:
            view_->clips.setPoses(copied_, view_->time());
            view_->goTo(view_->time());
            break;
        case idKeyDelete:
            view_->clips.removeKeys(view_->time());
            view_->goTo(view_->time());
            break;
        case idKeyStraight: {
            Pose straight;
            for (const auto& [joint, keys] : view_->clips.clip().joints) straight[joint] = {};
            view_->clips.setPoses(straight, view_->time());
            view_->goTo(view_->time());
            break;
        }
        case idPlayClip: view_->play(!view_->playing()); break;
        case idKeyBefore: stepKey(false); break;
        case idKeyAfter: stepKey(true); break;
        case idParent:
            if (notice == CBN_SELCHANGE) {
                const auto line = static_cast<std::size_t>(SendMessageW(item(id), CB_GETCURSEL, 0, 0));
                view_->setParent(line == 0 ? "" : parents_.at(line));
                showModel();
            }
            break;
        case idClip:
            if (notice == CBN_SELCHANGE) {
                const auto line = static_cast<std::size_t>(SendMessageW(item(id), CB_GETCURSEL, 0, 0));
                view_->playClip(line == 0 ? std::nullopt : std::optional(clips_.at(line - 1)));
                showModel();
                sayHelp();
            }
            break;
        case idBrush:
        case idErase:
        case idFill:
        case idPick:
            view_->chooseSkinTool(static_cast<SkinTool>(id - idBrush));
            break;
        case idPaintShape:
            if (notice != CBN_SELCHANGE) break;
            view_->paintShape = static_cast<PaintShape>(SendMessageW(item(id), CB_GETCURSEL, 0, 0));
            if (view_->skinTool != SkinTool::erase) view_->chooseSkinTool(SkinTool::brush);
            break;
        case idInsertGrid:
            view_->chooseSkinTool(SkinTool::grid);
            break;
        case idRemoveGrid: view_->removeGrid(); break;
        case idGridFaces:
            if (view_->insertGrids()) {
                showLayer();
                sayHelp();
            }
            break;
        case idBrushSize:
            if (notice == CBN_SELCHANGE) view_->brush.size = brushSizes.at(static_cast<std::size_t>(SendMessageW(item(id), CB_GETCURSEL, 0, 0)));
            break;
        case idStrength:
            if (notice == CBN_SELCHANGE) view_->brush.strength = strengths.at(static_cast<std::size_t>(SendMessageW(item(id), CB_GETCURSEL, 0, 0))) / 100.0;
            break;
        case idGlow:
            if (notice == CBN_SELCHANGE) chooseGlow(static_cast<Glow>(SendMessageW(item(id), CB_GETCURSEL, 0, 0)));
            break;
        case idLayers:
            if (notice == LBN_SELCHANGE && chosenIn(id) >= 0 && editor_.selectedPart()) view_->chooseLayer(layerCount(*editor_.selectedPart()) - 1 - static_cast<std::size_t>(chosenIn(id)));
            break;
        case idLayerNew: view_->newLayer(); break;
        case idLayerCopy: view_->copyThisLayer(); break;
        case idLayerMerge: view_->mergeThisLayer(); break;
        case idLayerDelete: view_->removeThisLayer(); break;
        case idLayerUp: view_->moveThisLayer(1); break;
        case idLayerDown: view_->moveThisLayer(-1); break;
        case idLayerShown:
        case idLayerStrength: {
            const auto* part = editor_.selectedPart();
            if (!part || (id == idLayerStrength && notice != CBN_SELCHANGE)) break;
            const PaintLayer now = layerOf(*part, view_->layer());
            if (id == idLayerShown) view_->setThisLayer(now.name, !now.shown, now.strength);
            else view_->setThisLayer(now.name, now.shown, layerStrengths.at(static_cast<std::size_t>(SendMessageW(item(id), CB_GETCURSEL, 0, 0))) / 100.0);
            break;
        }
        case idMaterial:
        case idHeight:
        case idPattern: {
            if (notice != CBN_SELCHANGE) break;
            const auto line = static_cast<std::size_t>(SendMessageW(item(id), CB_GETCURSEL, 0, 0));
            if (id == idPattern) view_->pattern = static_cast<Pattern>(line);
            else if (id == idHeight) view_->surface.raised = heightKinds().at(line).surface.raised;
            else view_->surface.shine = materialKinds().at(line).surface.shine, view_->surface.metal = materialKinds().at(line).surface.metal;
            if (view_->skinTool != SkinTool::brush && view_->skinTool != SkinTool::fill) view_->chooseSkinTool(SkinTool::brush);
            break;
        }
        case idStamp:
            if (notice == CBN_SELCHANGE) chooseStamp(static_cast<std::size_t>(SendMessageW(item(id), CB_GETCURSEL, 0, 0)));
            break;
        case idStampSave: keepStamp(); break;
        case idDarkness: view_->showDark(!view_->darkShown()); break;
        case idSoft: view_->brush.soft = !view_->brush.soft; break;
        case idBothSides: view_->bothSides = !view_->bothSides; break;
        case idTogether:
            if (notice != CBN_SELCHANGE) break;
            view_->together = static_cast<Together>(SendMessageW(item(id), CB_GETCURSEL, 0, 0));
            say(view_->together == Together::no     ? "Painting changes one face at a time."
                : view_->together == Together::part ? "Painting a face also paints the others of its part that have the same size and as many pixels."
                                                    : "Painting a face also paints every other in the model that has the same size and as many pixels.");
            break;
        case idFaceTurn: view_->pointAt(clicked_.x, clicked_.y); view_->turnFace(); break;
        case idFaceFlip:
        case idFaceFlipDown: view_->pointAt(clicked_.x, clicked_.y); view_->flipFace(id == idFaceFlipDown); break;
        case idFaceCopy: view_->pointAt(clicked_.x, clicked_.y); view_->copyFace(); break;
        case idFacePaste: view_->pointAt(clicked_.x, clicked_.y); view_->pasteFace(); break;
        case idFaceToMatching: view_->pointAt(clicked_.x, clicked_.y); view_->copyFaceToMatching(); break;
        case idGuides: view_->showGuides(!view_->guidesShown()); break;
        case idDetail:
            if (notice == CBN_SELCHANGE) {
                const int size = details_.at(static_cast<std::size_t>(SendMessageW(item(id), CB_GETCURSEL, 0, 0)));
                if (size > 0) view_->setSize({size, size});
            }
            break;
        case idClearSkin: view_->clearSelectedSkin(); break;
        case idGrid: view_->showGrid(!view_->gridShown()); break;
        case idEditShape: view_->editShape(!view_->editingShape()); break;
        case idPoints: view_->setElement(Element::point); break;
        case idEdges: view_->setElement(Element::edge); break;
        case idFaces: view_->setElement(Element::face); break;
        case idExtrude: view_->begin(Action::extrude, true); break;
        case idInset: view_->begin(Action::inset, true); break;
        case idLoopCut: view_->begin(Action::loopCut, true); break;
        case idSubdivide: view_->subdivideSelected(); break;
        case idBevel: view_->begin(Action::bevel, true); break;
        case idKnife: view_->begin(Action::knife, true); break;
        case idMerge: view_->mergeSelected(); break;
        case idMergeClose: view_->mergeSelected(true); break;
        case idSeparate: view_->separateSelected(); break;
        case idJoin: editor_.join(); edited(); break;
        case idSmooth: {
            Model model = editor_.model();
            const bool on = editor_.selectedPart() && !editor_.selectedPart()->smooth;
            for (const auto i : editor_.selection()) model.parts.at(i).smooth = on;
            editor_.change(std::move(model));
            edited();
            break;
        }
        case idSculpt: view_->sculpt(!view_->sculpting()); break;
        case idDetailMore: view_->addDetail(); sayHelp(); break;
        case idSculptTool:
            if (notice == CBN_SELCHANGE) view_->sculptTool = static_cast<SculptTool>(SendMessageW(item(id), CB_GETCURSEL, 0, 0));
            break;
        case idSculptSize:
            if (notice == CBN_SELCHANGE) view_->sculptSize = sculptSizes.at(static_cast<std::size_t>(SendMessageW(item(id), CB_GETCURSEL, 0, 0))).second;
            break;
        case idLiveMirror:
            if (notice == CBN_SELCHANGE) keepMirrored(static_cast<int>(SendMessageW(item(id), CB_GETCURSEL, 0, 0)));
            break;
        case idNoMirror:
        case idHalvesAlike:
        case idCopyAlike: keepMirrored(id - idNoMirror); break;
        case idCorner: view_->turnTo(30, 20); view_->frame(); break;
        case idFront: view_->turnTo(0, 0); view_->frame(); break;
        case idSide: view_->turnTo(-90, 0); view_->frame(); break;
        case idTop: view_->turnTo(0, 89); view_->frame(); break;
        case idCompare:
            if (notice == CBN_SELCHANGE) comparisons_.at(static_cast<std::size_t>(SendMessageW(item(idCompare), CB_GETCURSEL, 0, 0))).second();
            break;
        case idMoreColors: moreColors(); break;
        case idMenuMove: view_->begin(Action::move, true); break;
        case idMenuRotate: view_->begin(Action::rotate, true); break;
        case idMenuScale: view_->begin(Action::scale, true); break;
        case idMenuDuplicate: view_->begin(Action::duplicate, true); break;
        case idMenuBox: view_->begin(Action::boxSelect, true); break;
        case idMenuAll: view_->selectAll(); showModel(); break;
        case idMenuFrame: view_->frameSelected(); break;
        case idMenuFrameAll: view_->frame(); break;
        case idPerspective: view_->key("num5", false, false, false); break;
        case idMenuColor: useColor(toWindows(view_->paint)); break;
        case idRename:
            if (layer() != idShapeLayer || !editor_.selectedPart()) break;
            SetFocus(item(idPartName));
            SendMessageW(item(idPartName), EM_SETSEL, 0, -1);
            break;
        case idPickHere: view_->useSkinTool(SkinTool::pick, clicked_.x, clicked_.y); break;
        case idFillHere: view_->useSkinTool(SkinTool::fill, clicked_.x, clicked_.y); break;
        case idGridHere: view_->useSkinTool(SkinTool::grid, clicked_.x, clicked_.y); break;
        case idGridEvery: view_->useSkinTool(SkinTool::grid, clicked_.x, clicked_.y, true); break;
        case idBesideThis:
        case idShowFile: {
            const auto line = SendMessageW(item(idModels), LVM_GETNEXTITEM, static_cast<WPARAM>(-1), LVNI_SELECTED);
            if (line < 0) break;
            const SavedModel& saved = saved_.at(static_cast<std::size_t>(line));
            if (id == idShowFile) {
                ShellExecuteW(window_, nullptr, L"explorer.exe", (L"/select,\"" + saved.file.wstring() + L"\"").c_str(), nullptr, SW_SHOWNORMAL);
                break;
            }
            // The same as choosing it under Next to.
            const std::string wanted = modelKinds()[saved.kind].title + ": " + saved.name;
            for (std::size_t i = 0; i < comparisons_.size(); ++i) {
                if (comparisons_[i].first != wanted) continue;
                SendMessageW(item(idCompare), CB_SETCURSEL, i, 0);
                comparisons_[i].second();
                break;
            }
            break;
        }
        case idSettings: {
            RECT place{};
            GetWindowRect(item(idSettings), &place);
            Menu menu;
            menu.line(idDark, "&Dark mode", "", true, theme_.dark()).line(idCaptions, "&Captions for sounds", "C", true, settings_.captions);
            menu.line(idControls, "&Keys and keyboards...", "Escape", test_ != nullptr);
            choose(menu, {place.left, place.bottom});
            break;
        }
        case idDark:
            settings_.dark = !theme_.dark();
            theme_.use(settings_.dark, window_);
            if (code_) code_->useDark(settings_.dark);
            if (scene_) scene_->useDark(settings_.dark);
            showSaved(); // its pictures have the color of the list behind them
            remember();
            break;
        case idGoScene: go(Place::scene); break;
        case idGoModels: go(Place::models); break;
        case idPlay: play(); break;
        case idMainMenu: editMainMenu(); break;
        case idExport: exportGame(); break;
        case idCode: showCode(); break;
        case idTest: askForTest(); break;
        case idSound:
            if (notice == CBN_SELCHANGE && test_) showSounds();
            if (notice == CBN_CLOSEUP) backToTest();
            break;
        case idCaptions:
            settings_.captions = !settings_.captions;
            if (test_) test_->captions().show(settings_.captions);
            remember();
            backToTest();
            break;
        case idRange: backToTest(); break;
        case idControls:
            if (test_) test_->controls().open(true);
            backToTest();
            break;
        case idPartCode:
            if (const auto* part = editor_.selectedPart()) showModelCode("part " + part->name);
            break;
        case idSavedCode: {
            const auto line = SendMessageW(item(idModels), LVM_GETNEXTITEM, static_cast<WPARAM>(-1), LVNI_SELECTED);
            if (line >= 0) code().show(fs::path(saved_.at(static_cast<std::size_t>(line)).file));
            break;
        }
        default: break;
        }
    }

    static bool typingIn(HWND box) {
        wchar_t type[16]{};
        return box && GetClassNameW(box, type, 16) && std::wcscmp(type, L"Edit") == 0;
    }

    LRESULT receive(UINT message, WPARAM first, LPARAM second) {
        switch (message) {
        case WM_COMMAND: command(LOWORD(first), HIWORD(first)); return 0;
        case WM_HSCROLL:
            if (test_ && reinterpret_cast<HWND>(second) == item(idVolume)) useVolume(LOWORD(first) == TB_ENDTRACK);
            if (reinterpret_cast<HWND>(second) == item(idTransparency)) useTransparency(LOWORD(first) == TB_ENDTRACK);
            for (const auto& [id, value] : {std::pair{idSoftness, &Substance::softness}, {idSpringsBack, &Substance::springsBack}, {idWobble, &Substance::wobble}}) {
                if (!view_ || !view_->physicsShown() || reinterpret_cast<HWND>(second) != item(id)) continue;
                const double chosen = static_cast<double>(SendMessageW(item(id), TBM_GETPOS, 0, 0)) * substanceStep;
                setText(id + 3, number(chosen));
                if (LOWORD(first) == TB_ENDTRACK) changeSubstance([&](Substance& substance) { substance.*value = chosen; }); // once the mouse lets go
            }
            for (const auto& [id, value] : {std::pair{idSoftAmount, &SoftBrush::value}, {idSoftStrength, &SoftBrush::strength}}) {
                if (!view_ || !view_->paintingPhysics() || reinterpret_cast<HWND>(second) != item(id)) continue;
                view_->softBrush.*value = static_cast<double>(SendMessageW(item(id), TBM_GETPOS, 0, 0)) * substanceStep;
                setText(id + 2, number(view_->softBrush.*value));
            }
            if (view_ && !test_ && reinterpret_cast<HWND>(second) == item(idTimeline) && LOWORD(first) != TB_ENDTRACK) {
                const auto at = SendMessageW(item(idTimeline), TBM_GETPOS, 0, 0);
                view_->goTo(at >= SendMessageW(item(idTimeline), TBM_GETRANGEMAX, 0, 0) ? view_->clips.clip().length : static_cast<double>(at) * timeStep);
            }
            return 0;
        case WM_ERASEBKGND: {
            RECT area{};
            GetClientRect(window_, &area);
            FillRect(reinterpret_cast<HDC>(first), &area, theme_.back());
            area.bottom = MulDiv(barHeight, static_cast<int>(GetDpiForWindow(window_)), 96);
            area.top = area.bottom - 1;
            FillRect(reinterpret_cast<HDC>(first), &area, theme_.border());
            return 1;
        }
        case WM_ACTIVATE:
            if (code_ && place_ == Place::code && LOWORD(first) != WA_INACTIVE) code_->lookAtDisk();
            if (editsScene() && LOWORD(first) != WA_INACTIVE) scene_->lookAtDisk();
            return DefWindowProcW(window_, message, first, second);
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORBTN:
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORLISTBOX:
            if (const HBRUSH brush = theme_.paint(message, reinterpret_cast<HDC>(first))) return reinterpret_cast<LRESULT>(brush);
            return DefWindowProcW(window_, message, first, second);
        case WM_CONTEXTMENU:
            if (view_ && !view_->busy() && listMenu(reinterpret_cast<HWND>(first), {static_cast<short>(LOWORD(second)), static_cast<short>(HIWORD(second))})) return 0;
            return DefWindowProcW(window_, message, first, second);
        case WM_NOTIFY:
            if (const auto* news = reinterpret_cast<const NMHDR*>(second); news->idFrom == idModels && news->code == NM_CUSTOMDRAW) {
                return theme_.paintHeading(*reinterpret_cast<const NMLVCUSTOMDRAW*>(second)).value_or(CDRF_DODEFAULT);
            }
            if (const auto* news = reinterpret_cast<const NMHDR*>(second); view_ && news->idFrom == idModels && news->code == NM_DBLCLK && reinterpret_cast<const NMITEMACTIVATE*>(second)->iItem >= 0) openChosen();
            return 0;
        case WM_CLOSE:
            if (mayLeaveAll()) done_ = true;
            return 0;
        case WM_SIZE:
            if (view_ && first != SIZE_MINIMIZED) layOut();
            return 0;
        case WM_GETMINMAXINFO: {
            const int dpi = static_cast<int>(GetDpiForWindow(window_));
            reinterpret_cast<MINMAXINFO*>(second)->ptMinTrackSize = {MulDiv(1180, dpi, 96), MulDiv(760, dpi, 96)};
            return 0;
        }
        case WM_DPICHANGED: {
            const auto* area = reinterpret_cast<const RECT*>(second);
            makeFont();
            if (code_) code_->useNewSize();
            if (scene_) scene_->useNewSize();
            SetWindowPos(window_, nullptr, area->left, area->top, area->right - area->left, area->bottom - area->top, SWP_NOZORDER | SWP_NOACTIVATE);
            return 0;
        }
        case WM_MOUSEWHEEL: // the wheel zooms even while a list or button has the keyboard
            if (view_ && !editsScene() && (place_ == Place::scene || place_ == Place::models)) kernel_.messages().publish(MouseWheelTurned{GET_WHEEL_DELTA_WPARAM(first) / double{WHEEL_DELTA}});
            return 0;
        case WM_DRAWITEM: {
            const auto* draw = reinterpret_cast<const DRAWITEMSTRUCT*>(second);
            const HBRUSH brush = CreateSolidBrush(palette.at(draw->CtlID - idColors));
            FillRect(draw->hDC, &draw->rcItem, brush);
            DeleteObject(brush);
            FrameRect(draw->hDC, &draw->rcItem, theme_.border());
            return TRUE;
        }
        default: return DefWindowProcW(window_, message, first, second);
        }
    }

    static LRESULT CALLBACK handle(HWND window, UINT message, WPARAM first, LPARAM second) {
        if (message == WM_NCCREATE) {
            auto* self = static_cast<EditorWindow*>(reinterpret_cast<const CREATESTRUCTW*>(second)->lpCreateParams);
            self->window_ = window;
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        auto* self = reinterpret_cast<EditorWindow*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (!self) return DefWindowProcW(window, message, first, second);
        // Errors must not travel through Windows' own code, so they are shown here.
        try {
            return self->receive(message, first, second);
        } catch (const std::exception& error) {
            MessageBoxW(window, wide(error.what()).c_str(), L"Something went wrong", MB_OK | MB_ICONWARNING);
            return 0;
        }
    }

    fs::path game_;
    HWND window_ = nullptr, status_ = nullptr;
    HFONT font_ = nullptr;
    Theme theme_;
    Settings settings_;
    std::optional<std::pair<int, int>> menuAt_; // a right click in the picture that still needs its menu
    POINT clicked_{};                           // where the open menu began, in the picture
    std::map<std::string, HWND> labels_;
    bool done_ = false;
    Place place_ = Place::models, before_ = Place::scene; // before_ is where viewing a world was started from
    double shownAt_ = 0;

    ModelEditor editor_;
    Kernel kernel_;
    std::unique_ptr<Viewport> view_;
    std::unique_ptr<CodeWindow> code_; // once it was opened
    std::unique_ptr<SceneWindow> scene_;
    struct TestChoice {
        std::optional<TestWorld> world;
        std::string scene; // or empty for the whole game
    };
    std::vector<TestChoice> tests_;    // the lines of the menu of View in editor
    std::unique_ptr<TestView> test_;   // while a game is viewed in place of the picture
    std::string shownTest_;
    std::vector<std::string> shownSounds_; // to choose from, by name

    int kind_ = 0;     // of the open model, and what is started next
    int saveKind_ = 0; // what it will be once it is saved
    std::string name_; // of the open model, or empty while it has never been saved
    std::vector<fs::path> bases_;
    std::vector<SavedModel> saved_;
    std::map<fs::path, Thumbnail> thumbnails_;
    HIMAGELIST pictures_ = nullptr;
    std::vector<fs::path> games_; // to choose from
    std::vector<fs::path> stamps_;
    std::vector<std::string> shownLayers_;
    std::vector<std::string> shownParts_;
    bool clearing_ = false; // the slider for transparency is being moved
    std::string shownTitle_, shownDoing_;
    bool shownShaping_ = false, shownEmpty_ = false;
    std::vector<const void*> shownSheet_;
    std::vector<int> details_;
    std::vector<Clip> clips_; // to choose from
    std::vector<bool> physicsUndo_, physicsRedo_; // what was changed on the physics page: the model, or else the animation
    std::vector<std::string> parents_, roles_, shownKeys_;
    std::string shownRole_, shownPoseHelp_;
    Pose copied_;
    std::string shownParent_;
    GridSize shownDetail_;
    std::vector<std::pair<std::string, std::function<void()>>> comparisons_;
    std::array<COLORREF, 16> customColors_{};
};

} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    int count = 0;
    wchar_t** arguments = CommandLineToArgvW(GetCommandLineW(), &count);
    fs::path folder = count > 1 ? fs::path(arguments[1]) : fs::path();
    LocalFree(arguments);
    startLog({.folder = programFolder() / "logs", .name = "The Accursed Engine"});
    try {
        const Settings settings = Settings::read();
        if (folder.empty()) folder = settings.game;
        if (folder.empty()) {
            if (const auto games = gamesNear(programFolder()); !games.empty()) folder = games.front();
        }
        if (!folder.empty()) folder = fs::absolute(folder);
        if (folder.filename() == L"game.txt") folder = folder.parent_path();
        if (!folder.empty() && !isGame(folder)) throw std::runtime_error("There is no game.txt in " + toText(folder));
        logLine("folder", toText(folder));
        EditorWindow(folder, settings).run();
        endLog();
        return 0;
    } catch (const std::exception& error) {
        logLine("problem", error.what());
        endLog();
        MessageBoxW(nullptr, wide(error.what()).c_str(), L"The Accursed Engine has to close", MB_OK | MB_ICONERROR);
        return 1;
    }
}
