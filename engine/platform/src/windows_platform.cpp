// Made by AI
#include <windows.h>

#include <initguid.h>
#include <objbase.h>
#include <windowsx.h>

#include <cfgmgr32.h>
#include <devpkey.h>

#include <algorithm>
#include <chrono>
#include <map>
#include <set>
#include <utility>
#include <variant>
#include <vector>

#include "accursed/kernel/kernel.hpp"
#include "accursed/platform/platform.hpp"

namespace accursed {

namespace {

constexpr wchar_t windowClass[] = L"AccursedEngineWindow";

std::wstring wide(const std::string& text) {
    if (text.empty()) return {};
    const int length = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring result(static_cast<std::size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), length);
    return result;
}

// Alt and F10 are left out, because Windows opens menus with them.
const std::map<WPARAM, std::string>& namesOfKeys() {
    static const std::map<WPARAM, std::string> names = [] {
        std::map<WPARAM, std::string> all{
            {VK_LEFT, "left"}, {VK_RIGHT, "right"}, {VK_UP, "up"}, {VK_DOWN, "down"}, {VK_SPACE, "space"}, {VK_RETURN, "enter"},
            {VK_ESCAPE, "escape"}, {VK_SHIFT, "shift"}, {VK_CONTROL, "control"}, {VK_TAB, "tab"}, {VK_BACK, "backspace"}, {VK_CAPITAL, "caps lock"},
            {VK_INSERT, "insert"}, {VK_DELETE, "delete"}, {VK_HOME, "home"}, {VK_END, "end"}, {VK_PRIOR, "page up"}, {VK_NEXT, "page down"},
            {VK_OEM_COMMA, "comma"}, {VK_OEM_PERIOD, "period"}, {VK_OEM_MINUS, "minus"}, {VK_OEM_PLUS, "plus"}, {VK_OEM_3, "grave"},
            {VK_ADD, "number plus"}, {VK_SUBTRACT, "number minus"}, {VK_MULTIPLY, "number times"}, {VK_DIVIDE, "number divide"}, {VK_DECIMAL, "number point"}};
        for (char key = '0'; key <= '9'; ++key) all[static_cast<WPARAM>(key)] = std::string(1, key);
        for (char key = 'A'; key <= 'Z'; ++key) all[static_cast<WPARAM>(key)] = std::string(1, static_cast<char>(key - 'A' + 'a'));
        for (int i = 0; i <= 9; ++i) all[static_cast<WPARAM>(VK_NUMPAD0 + i)] = "number " + std::to_string(i);
        for (int i = 1; i <= 24; ++i) {
            if (i != 10) all[static_cast<WPARAM>(VK_F1 + i - 1)] = "f" + std::to_string(i);
        }
        return all;
    }();
    return names;
}

// Empty for keys that are not reported.
std::string keyName(WPARAM key) {
    const auto found = namesOfKeys().find(key);
    return found == namesOfKeys().end() ? std::string() : found->second;
}

// Asks Windows to also say which keyboard or mouse something came from. The usual messages
// keep coming too, for typing in text boxes. This is once for the whole program.
void askForDevices() {
    static const bool asked = [] {
        const RAWINPUTDEVICE wanted[2]{{1, 6, 0, nullptr}, {1, 2, 0, nullptr}}; // keyboards and mice
        return RegisterRawInputDevices(wanted, 2, sizeof(RAWINPUTDEVICE)) != FALSE;
    }();
    (void)asked; // without it, everything comes from an unknown device
}
std::string utf8(const std::wstring& text) {
    std::string result(text.size() * 3, '\0');
    result.resize(static_cast<std::size_t>(WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), static_cast<int>(result.size()), nullptr, nullptr)));
    return result;
}

// Many keyboards count as more than one device, one for the letters and one for the extra keys.
// Those have the same container, so that is the best mark. What is built into the computer has none.
std::string markOf(HANDLE handle) {
    UINT length = 0;
    GetRawInputDeviceInfoW(handle, RIDI_DEVICENAME, nullptr, &length);
    std::wstring path(length, L'\0');
    if (length == 0 || GetRawInputDeviceInfoW(handle, RIDI_DEVICENAME, path.data(), &length) == static_cast<UINT>(-1)) return {};
    while (!path.empty() && path.back() == L'\0') path.pop_back();
    DEVPROPTYPE type = 0;
    std::vector<wchar_t> instance(MAX_DEVICE_ID_LEN + 1);
    ULONG size = static_cast<ULONG>(instance.size() * sizeof(wchar_t));
    DEVINST device = 0;
    GUID container{};
    ULONG containerSize = sizeof(container);
    const GUID computer{0, 0, 0, {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}};
    if (CM_Get_Device_Interface_PropertyW(path.c_str(), &DEVPKEY_Device_InstanceId, &type, reinterpret_cast<BYTE*>(instance.data()), &size, 0) == CR_SUCCESS &&
        CM_Locate_DevNodeW(&device, instance.data(), CM_LOCATE_DEVNODE_NORMAL) == CR_SUCCESS &&
        CM_Get_DevNode_PropertyW(device, &DEVPKEY_Device_ContainerId, &type, reinterpret_cast<BYTE*>(&container), &containerSize, 0) == CR_SUCCESS &&
        container != computer && container != GUID{}) {
        wchar_t text[64]{};
        if (StringFromGUID2(container, text, 64) > 0) return utf8(text);
    }
    return utf8(path);
}

class WindowsPlatform final : public Module, public Platform {
public:
    explicit WindowsPlatform(WindowSettings settings) : settings_(std::move(settings)) {}
    ~WindowsPlatform() override { closeWindow(); }

    ModuleInfo info() const override { return {"AI_windows-platform", {0, 1}, {{"platform", {1, 6}}}, {}}; }

    void start(Kernel& kernel) override {
        kernel_ = &kernel;
        startTime_ = std::chrono::steady_clock::now();
        closeRequested_ = false;
        openWindow();
        askForDevices();
        kernel.provide<Platform>(*this);
    }

    void update(double) override {
        MSG message;
        // First the messages that know the device, and then the usual ones about the same keys.
        // But first of all it asks for any message: when a program only asks for some kinds and none come for
        // 5 seconds, Windows thinks that it hangs, and offers to close it.
        while (PeekMessageW(&message, nullptr, 0, 0, PM_NOREMOVE)) {
            while (PeekMessageW(&message, nullptr, WM_INPUT, WM_INPUT, PM_REMOVE)) DispatchMessageW(&message);
            if (!PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) break;
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        // Sent from here, not from inside Windows' own callback, so a listener may safely fail.
        const auto changes = std::exchange(changes_, {});
        for (const auto& change : changes) {
            std::visit([this](const auto& message) { kernel_->messages().publish(message); }, change);
        }
        if (holding_) toMiddle();
        // Nothing can be seen while minimised, so do not keep the processor busy.
        if (IsIconic(window_)) Sleep(10);
    }

    void stop() noexcept override {
        closeWindow();
        kernel_ = nullptr;
    }

    WindowSize windowSize() const override {
        RECT area{};
        if (!window_ || IsIconic(window_) || !GetClientRect(window_, &area)) return {};
        return {area.right, area.bottom};
    }
    bool closeRequested() const override { return closeRequested_; }
    bool focused() const override { return !settings_.visible || (window_ && GetFocus() == window_); }
    std::vector<std::string> attachedKeyboards() const override {
        UINT count = 0;
        GetRawInputDeviceList(nullptr, &count, sizeof(RAWINPUTDEVICELIST));
        std::vector<RAWINPUTDEVICELIST> all(count);
        const UINT found = GetRawInputDeviceList(all.data(), &count, sizeof(RAWINPUTDEVICELIST));
        all.resize(found == static_cast<UINT>(-1) ? 0 : found);
        std::vector<std::string> marks;
        for (const auto& device : all) {
            if (device.dwType != RIM_TYPEKEYBOARD) continue;
            const std::string mark = markOf(device.hDevice);
            // Windows makes one of its own for remote desktops.
            if (mark.empty() || mark.find("RDP_KBD") != std::string::npos) continue;
            if (std::find(marks.begin(), marks.end(), mark) == marks.end()) marks.push_back(mark);
        }
        return marks;
    }
    std::vector<Device> devices() const override {
        return devices_;
    }
    void setTitle(const std::string& title) override { SetWindowTextW(window_, wide(title).c_str()); }
    double secondsSinceStart() const override {
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - startTime_).count();
    }
    void* nativeWindow() const override { return window_; }
    void holdPointer(bool hold) override {
        if (!window_ || hold == holding_) return;
        holding_ = hold;
        last_.reset(); // where it was the last time it was held says nothing about now
        if (!ownsPointer()) return;
        if (hold) {
            GetCursorPos(&heldFrom_);
            toMiddle();
            SetCursor(nullptr);
        } else {
            ClipCursor(nullptr);
            SetCursorPos(heldFrom_.x, heldFrom_.y);
            SetCursor(LoadCursorW(nullptr, IDC_ARROW));
        }
    }
    bool fullScreen() const override { return full_; }
    // Without a border and as big as the screen it is on, so that other windows can still come in front.
    void setFullScreen(bool full) override {
        if (!window_ || settings_.inside || full == full_) return;
        const LONG_PTR style = GetWindowLongPtrW(window_, GWL_STYLE);
        constexpr LONG_PTR border = WS_OVERLAPPEDWINDOW & ~(WS_MINIMIZEBOX | WS_SYSMENU); // it can still be minimised
        constexpr UINT how = SWP_NOOWNERZORDER | SWP_NOACTIVATE | SWP_NOZORDER | SWP_FRAMECHANGED;
        if (full) {
            MONITORINFO screen{};
            screen.cbSize = sizeof(screen);
            before_.length = sizeof(before_);
            if (!GetWindowPlacement(window_, &before_) || !GetMonitorInfoW(MonitorFromWindow(window_, MONITOR_DEFAULTTONEAREST), &screen)) return;
            full_ = true;
            SetWindowLongPtrW(window_, GWL_STYLE, style & ~border);
            const RECT& all = screen.rcMonitor;
            SetWindowPos(window_, nullptr, all.left, all.top, all.right - all.left, all.bottom - all.top, how);
        } else {
            full_ = false;
            SetWindowLongPtrW(window_, GWL_STYLE, style | border);
            SetWindowPlacement(window_, &before_);
            SetWindowPos(window_, nullptr, 0, 0, 0, 0, how | SWP_NOMOVE | SWP_NOSIZE);
        }
    }

private:
    void openWindow() {
        // Draw at the screen's real resolution. Fails harmlessly if it was already set.
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

        const HINSTANCE program = GetModuleHandleW(nullptr);
        WNDCLASSEXW description{};
        description.cbSize = sizeof(description);
        description.lpfnWndProc = &WindowsPlatform::handle;
        description.hInstance = program;
        description.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        description.hIcon = LoadIconW(program, MAKEINTRESOURCEW(1)); // of an exported game. Nothing when there is none
        description.lpszClassName = windowClass;
        if (!RegisterClassExW(&description) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
            throw PlatformError("Windows refused to register the window");
        }

        const auto outer = static_cast<HWND>(settings_.inside);
        const DWORD style = outer ? WS_CHILD : WS_OVERLAPPEDWINDOW;
        const int corner = outer ? 0 : CW_USEDEFAULT;
        RECT area{0, 0, settings_.width, settings_.height};
        AdjustWindowRect(&area, style, FALSE);
        WindowPlace place{corner, corner, area.right - area.left, area.bottom - area.top};
        if (settings_.place && !outer) place = *settings_.place;
        window_ = CreateWindowExW(0, windowClass, wide(settings_.title).c_str(), style, place.x, place.y, place.width, place.height, outer, nullptr, program, this);
        if (!window_) throw PlatformError("Windows could not open the window");
        if (settings_.visible) ShowWindow(window_, SW_SHOW);
    }

    void closeWindow() noexcept {
        holdPointer(false);
        if (window_) DestroyWindow(std::exchange(window_, nullptr));
        held_.clear();
        changes_.clear();
        full_ = false;
    }

    // The number of a keyboard or mouse. Windows gives no device for keys that a program presses.
    DeviceId idOf(HANDLE handle, bool keyboard) {
        if (!handle) return unknownDevice;
        const auto known = handles_.find(handle);
        if (known != handles_.end()) return known->second;
        const std::string kind = keyboard ? "keyboard " : "mouse ", mark = markOf(handle);
        int count = 1;
        for (const auto& device : devices_) {
            if (!device.name.starts_with(kind)) continue;
            if (!mark.empty() && device.mark == mark) return handles_[handle] = device.id;
            ++count;
        }
        const DeviceId id = static_cast<DeviceId>(devices_.size()) + 1;
        devices_.push_back({id, kind + std::to_string(count), mark});
        return handles_[handle] = id;
    }
    void deviceInput(LPARAM message) {
        RAWINPUT input{};
        UINT size = sizeof(input);
        if (GetRawInputData(reinterpret_cast<HRAWINPUT>(message), RID_INPUT, &input, &size, sizeof(RAWINPUTHEADER)) == static_cast<UINT>(-1)) return;
        if (input.header.dwType == RIM_TYPEMOUSE) {
            mouse_ = idOf(input.header.hDevice, false);
        } else if (input.header.dwType == RIM_TYPEKEYBOARD) {
            const std::string name = keyName(input.data.keyboard.VKey);
            if (name.empty() || (input.data.keyboard.VKey == VK_RETURN && GetKeyState(VK_MENU) < 0)) return; // Alt and Enter is for full screen
            const DeviceId device = idOf(input.header.hDevice, true);
            if (input.data.keyboard.Flags & RI_KEY_BREAK) {
                if (!release(name, device)) release(name, unknownDevice);
            } else {
                pressedAt_[name] = GetMessageTime();
                if (!held_.contains({name, unknownDevice})) press(name, device);
            }
        }
    }

    // Holding a key repeats it, so only the first press counts.
    void press(const std::string& name, DeviceId device) {
        if (held_.insert({name, device}).second) changes_.push_back(KeyChanged{name, true, device});
    }
    bool release(const std::string& name, DeviceId device) {
        if (held_.erase({name, device}) == 0) return false;
        changes_.push_back(KeyChanged{name, false, device});
        return true;
    }

    // The usual messages only count when no device told about the same key.
    // Some letters come as two halves.
    void typed(wchar_t letter) {
        if (letter >= 0xD800 && letter < 0xDC00) {
            half_ = letter;
            return;
        }
        std::wstring text(1, letter);
        if (letter >= 0xDC00 && letter < 0xE000) text.insert(text.begin(), half_);
        if (letter >= 32 && letter != 127) changes_.push_back(TextTyped{utf8(text)});
    }

    void keyDown(WPARAM key) {
        const std::string name = keyName(key);
        if (name.empty()) return;
        const auto same = held_.lower_bound({name, 0});
        if (same != held_.end() && same->first == name) return;
        const auto told = pressedAt_.find(name);
        if (told != pressedAt_.end() && static_cast<LONG>(static_cast<DWORD>(GetMessageTime()) - static_cast<DWORD>(told->second)) <= 0) return;
        press(name, unknownDevice);
    }

    // Whether this window is really the one in front. A window behind others can have the keyboard's focus too, as
    // far as its own program knows, and must leave the pointer alone.
    [[nodiscard]] bool ownsPointer() const {
        return settings_.visible && window_ && GetFocus() == window_ && GetForegroundWindow() == GetAncestor(window_, GA_ROOT);
    }
    // Only while this window is used. The pointer of someone who does something else is theirs.
    void toMiddle() {
        RECT area{};
        if (!ownsPointer() || IsIconic(window_) || !GetClientRect(window_, &area) || area.right <= 0 || area.bottom <= 0) return;
        POINT middle{area.right / 2, area.bottom / 2}, corner{0, 0}, end{area.right, area.bottom};
        const POINT inside = middle;
        ClientToScreen(window_, &corner);
        ClientToScreen(window_, &end);
        const RECT all{corner.x, corner.y, end.x, end.y};
        ClipCursor(&all); // Windows takes this away when another window comes in front
        if (last_ && last_->x == inside.x && last_->y == inside.y) return;
        ClientToScreen(window_, &middle);
        SetCursorPos(middle.x, middle.y);
        last_ = inside;
    }
    void moved(int x, int y) {
        if (!holding_) return changes_.push_back(MouseMoved{x, y});
        if (!focused()) return last_.reset();
        if (last_ && (last_->x != x || last_->y != y)) changes_.push_back(MouseTurned{static_cast<double>(x - last_->x), static_cast<double>(y - last_->y)});
        last_ = POINT{x, y};
    }

    void keyUp(WPARAM key) { release(keyName(key), unknownDevice); }

    void releaseAllKeys() {
        for (const auto& [name, device] : held_) changes_.push_back(KeyChanged{name, false, device});
        held_.clear();
    }
    void mouse(MouseButton button, bool down, LPARAM at) {
        if (down) {
            ++buttonsDown_;
            SetFocus(window_);
            SetCapture(window_); // so a drag may leave the window
        } else if (buttonsDown_ > 0 && --buttonsDown_ == 0) {
            ReleaseCapture();
        }
        changes_.push_back(MouseButtonChanged{button, down, GET_X_LPARAM(at), GET_Y_LPARAM(at),
                                              GetKeyState(VK_SHIFT) < 0, mouse_});
    }

    static LRESULT CALLBACK handle(HWND window, UINT message, WPARAM first, LPARAM second) {
        if (message == WM_NCCREATE) {
            const auto* created = reinterpret_cast<const CREATESTRUCTW*>(second);
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(created->lpCreateParams));
        }
        auto* self = reinterpret_cast<WindowsPlatform*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (self) {
            switch (message) {
            case WM_CLOSE: self->closeRequested_ = true; return 0; // the game decides when to end
            case WM_INPUT: self->deviceInput(second); break; // Windows still has to clean up
            case WM_KEYDOWN:
                if (first == VK_F11 && !(second & (1 << 30))) self->setFullScreen(!self->full_); // not again while it is held
                self->keyDown(first);
                return 0;
            case WM_SYSKEYDOWN:
                if (first != VK_RETURN) break;
                if (!(second & (1 << 30))) self->setFullScreen(!self->full_);
                return 0;
            case WM_SYSCHAR:
                if (first == VK_RETURN) return 0; // no beep
                break;
            case WM_SYSCOMMAND:
                if ((first & 0xFFF0) == SC_KEYMENU) return 0; // Alt alone would stop the game to wait for a menu it does not have
                break;
            case WM_KEYUP: self->keyUp(first); return 0;
            case WM_CHAR: self->typed(static_cast<wchar_t>(first)); return 0;
            case WM_KILLFOCUS:
                self->releaseAllKeys(); // the key-up would go to another window
                if (self->holding_) ClipCursor(nullptr);
                self->last_.reset();
                return 0;
            case WM_SETCURSOR:
                if (!self->holding_ || LOWORD(second) != HTCLIENT || !self->focused()) break;
                SetCursor(nullptr);
                return TRUE;
            case WM_LBUTTONDOWN: self->mouse(MouseButton::left, true, second); return 0;
            case WM_LBUTTONUP: self->mouse(MouseButton::left, false, second); return 0;
            case WM_MBUTTONDOWN: self->mouse(MouseButton::middle, true, second); return 0;
            case WM_MBUTTONUP: self->mouse(MouseButton::middle, false, second); return 0;
            case WM_RBUTTONDOWN: self->mouse(MouseButton::right, true, second); return 0;
            case WM_RBUTTONUP: self->mouse(MouseButton::right, false, second); return 0;
            case WM_MOUSEMOVE:
                self->moved(GET_X_LPARAM(second), GET_Y_LPARAM(second));
                return 0;
            case WM_MOUSEWHEEL:
                self->changes_.push_back(MouseWheelTurned{GET_WHEEL_DELTA_WPARAM(first) / double{WHEEL_DELTA}});
                return 0;
            case WM_ERASEBKGND: return 1; // Rendering covers the whole window
            default: break;
            }
        }
        return DefWindowProcW(window, message, first, second);
    }

    WindowSettings settings_;
    Kernel* kernel_ = nullptr;
    HWND window_ = nullptr;
    bool closeRequested_ = false, full_ = false;
    WINDOWPLACEMENT before_{}; // before full screen
    std::chrono::steady_clock::time_point startTime_;
    std::set<std::pair<std::string, DeviceId>> held_;
    std::map<std::string, LONG> pressedAt_; // when a device last told about a key, in the time of messages
    std::map<HANDLE, DeviceId> handles_;
    std::vector<Device> devices_;
    DeviceId mouse_ = unknownDevice; // the one that was used last
    int buttonsDown_ = 0;
    bool holding_ = false;
    POINT heldFrom_{};          // on the screen
    std::optional<POINT> last_; // where the held pointer was, in the window. Nothing when that is not known
    wchar_t half_ = 0;
    std::vector<std::variant<KeyChanged, TextTyped, MouseMoved, MouseTurned, MouseButtonChanged, MouseWheelTurned>> changes_;
};

} // namespace

const std::vector<std::string>& keyboardKeys() {
    static const std::vector<std::string> keys = [] {
        std::vector<std::string> all;
        for (const auto& [code, name] : namesOfKeys()) all.push_back(name);
        return all;
    }();
    return keys;
}

std::unique_ptr<Module> makePlatform(WindowSettings settings) {
    return std::make_unique<WindowsPlatform>(std::move(settings));
}

} // namespace accursed
