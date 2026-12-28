#include <windows.h>

#include <windowsx.h>

#include <chrono>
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

// Empty for keys that are not reported.
std::string keyName(WPARAM key) {
    if ((key >= '0' && key <= '9')) return std::string(1, static_cast<char>(key));
    if (key >= 'A' && key <= 'Z') return std::string(1, static_cast<char>(key - 'A' + 'a'));
    switch (key) {
    case VK_LEFT: return "left";
    case VK_RIGHT: return "right";
    case VK_UP: return "up";
    case VK_DOWN: return "down";
    case VK_SPACE: return "space";
    case VK_RETURN: return "enter";
    case VK_ESCAPE: return "escape";
    default: return {};
    }
}

class WindowsPlatform final : public Module, public Platform {
public:
    explicit WindowsPlatform(WindowSettings settings) : settings_(std::move(settings)) {}
    ~WindowsPlatform() override { closeWindow(); }

    ModuleInfo info() const override { return {"windows-platform", {0, 1}, {{"platform", {1, 2}}}, {}}; }

    void start(Kernel& kernel) override {
        kernel_ = &kernel;
        startTime_ = std::chrono::steady_clock::now();
        closeRequested_ = false;
        openWindow();
        kernel.provide<Platform>(*this);
    }

    void update(double) override {
        MSG message;
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        // Sent from here, not from inside Windows' own callback, so a listener may safely fail.
        const auto changes = std::exchange(changes_, {});
        for (const auto& change : changes) {
            std::visit([this](const auto& message) { kernel_->messages().publish(message); }, change);
        }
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
    void setTitle(const std::string& title) override { SetWindowTextW(window_, wide(title).c_str()); }
    double secondsSinceStart() const override {
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - startTime_).count();
    }
    void* nativeWindow() const override { return window_; }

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
        description.lpszClassName = windowClass;
        if (!RegisterClassExW(&description) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
            throw PlatformError("Windows refused to register the window");
        }

        const auto outer = static_cast<HWND>(settings_.inside);
        const DWORD style = outer ? WS_CHILD : WS_OVERLAPPEDWINDOW;
        const int corner = outer ? 0 : CW_USEDEFAULT;
        RECT area{0, 0, settings_.width, settings_.height};
        AdjustWindowRect(&area, style, FALSE);
        window_ = CreateWindowExW(0, windowClass, wide(settings_.title).c_str(), style, corner, corner,
                                  area.right - area.left, area.bottom - area.top, outer, nullptr, program, this);
        if (!window_) throw PlatformError("Windows could not open the window");
        if (settings_.visible) ShowWindow(window_, SW_SHOW);
    }

    void closeWindow() noexcept {
        if (window_) DestroyWindow(std::exchange(window_, nullptr));
        held_.clear();
        changes_.clear();
    }

    void keyDown(WPARAM key) {
        const std::string name = keyName(key);
        // Windows repeats a held key, so only the first press counts.
        if (!name.empty() && held_.insert(name).second) changes_.push_back(KeyChanged{name, true});
    }

    void keyUp(WPARAM key) {
        const std::string name = keyName(key);
        if (held_.erase(name) > 0) changes_.push_back(KeyChanged{name, false});
    }

    void releaseAllKeys() {
        for (const auto& name : held_) changes_.push_back(KeyChanged{name, false});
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
                                              GetKeyState(VK_SHIFT) < 0});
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
            case WM_KEYDOWN: self->keyDown(first); return 0;
            case WM_KEYUP: self->keyUp(first); return 0;
            case WM_KILLFOCUS: self->releaseAllKeys(); return 0; // the key-up would go to another window
            case WM_LBUTTONDOWN: self->mouse(MouseButton::left, true, second); return 0;
            case WM_LBUTTONUP: self->mouse(MouseButton::left, false, second); return 0;
            case WM_MBUTTONDOWN: self->mouse(MouseButton::middle, true, second); return 0;
            case WM_MBUTTONUP: self->mouse(MouseButton::middle, false, second); return 0;
            case WM_RBUTTONDOWN: self->mouse(MouseButton::right, true, second); return 0;
            case WM_RBUTTONUP: self->mouse(MouseButton::right, false, second); return 0;
            case WM_MOUSEMOVE:
                self->changes_.push_back(MouseMoved{GET_X_LPARAM(second), GET_Y_LPARAM(second)});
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
    bool closeRequested_ = false;
    std::chrono::steady_clock::time_point startTime_;
    std::set<std::string> held_;
    int buttonsDown_ = 0;
    std::vector<std::variant<KeyChanged, MouseMoved, MouseButtonChanged, MouseWheelTurned>> changes_;
};

} // namespace

std::unique_ptr<Module> makeWindowsPlatform(WindowSettings settings) {
    return std::make_unique<WindowsPlatform>(std::move(settings));
}

} // namespace accursed
