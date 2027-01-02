// Made by AI
// A window on Linux, through X11. Desktops that use Wayland show such windows too.

#include <X11/XKBlib.h>
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/XInput2.h>
#include <X11/keysym.h>
#undef None
#undef Bool

#include <algorithm>
#include <chrono>
#include <clocale>
#include <cstdint>
#include <fstream>
#include <map>
#include <optional>
#include <set>
#include <thread>
#include <utility>
#include <variant>
#include <vector>

#include "accursed/kernel/kernel.hpp"
#include "accursed/platform/linux_window.hpp"
#include "accursed/platform/platform.hpp"

namespace accursed {

namespace {

// Alt and F10 are left out, as on Windows, so that a game works the same on both.
const std::map<KeySym, std::string>& namesOfKeys() {
    static const std::map<KeySym, std::string> names = [] {
        std::map<KeySym, std::string> all{
            {XK_Left, "left"}, {XK_Right, "right"}, {XK_Up, "up"}, {XK_Down, "down"}, {XK_space, "space"}, {XK_Return, "enter"}, {XK_KP_Enter, "enter"},
            {XK_Escape, "escape"}, {XK_Shift_L, "shift"}, {XK_Shift_R, "shift"}, {XK_Control_L, "control"}, {XK_Control_R, "control"}, {XK_Tab, "tab"},
            {XK_BackSpace, "backspace"}, {XK_Caps_Lock, "caps lock"}, {XK_Insert, "insert"}, {XK_Delete, "delete"}, {XK_Home, "home"}, {XK_End, "end"},
            {XK_Page_Up, "page up"}, {XK_Page_Down, "page down"}, {XK_comma, "comma"}, {XK_period, "period"}, {XK_minus, "minus"}, {XK_grave, "grave"}, {XK_equal, "plus"}, {XK_plus, "plus"},
            {XK_KP_Add, "number plus"}, {XK_KP_Subtract, "number minus"}, {XK_KP_Multiply, "number times"}, {XK_KP_Divide, "number divide"},
            {XK_KP_Decimal, "number point"}, {XK_KP_Separator, "number point"}};
        for (char key = '0'; key <= '9'; ++key) {
            all[XK_0 + static_cast<KeySym>(key - '0')] = std::string(1, key);
            all[XK_KP_0 + static_cast<KeySym>(key - '0')] = std::string("number ") + key;
        }
        for (char key = 'a'; key <= 'z'; ++key) all[XK_a + static_cast<KeySym>(key - 'a')] = std::string(1, key);
        for (int i = 1; i <= 24; ++i) {
            if (i != 10) all[XK_F1 + static_cast<KeySym>(i - 1)] = "f" + std::to_string(i);
        }
        return all;
    }();
    return names;
}

// A window can be gone by the time that something is asked about it. That should not end the program, as X11 would.
int ignore(Display*, XErrorEvent*) { return 0; }

std::shared_ptr<Display> openDisplay() {
    static const bool prepared = [] {
        XInitThreads();
        std::setlocale(LC_CTYPE, ""); // for typing letters of every language
        XSetErrorHandler(ignore);
        return true;
    }();
    (void)prepared;
    Display* made = XOpenDisplay(nullptr);
    if (!made) throw PlatformError("There is no desktop to open a window on. The engine needs X11, or Wayland with XWayland");
    return {made, XCloseDisplay};
}

// One piece of what X11 knows about a device, as text.
std::string aboutDevice(Display* display, int device, const char* what) {
    const Atom name = XInternAtom(display, what, True);
    Atom type = 0;
    int size = 0;
    unsigned long count = 0, left = 0;
    unsigned char* data = nullptr;
    std::string text;
    if (name != 0 && XIGetProperty(display, device, name, 0, 256, False, AnyPropertyType, &type, &size, &count, &left, &data) == Success && data) {
        if (size == 8) text.assign(reinterpret_cast<const char*>(data), count);
        if (size == 32) {
            for (unsigned long i = 0; i < count; ++i) text += std::to_string(reinterpret_cast<const std::uint32_t*>(data)[i]) + " ";
        }
    }
    if (data) XFree(data);
    while (!text.empty() && (text.back() == '\0' || text.back() == ' ')) text.pop_back();
    return text;
}

// Many keyboards count as more than one device, one for the letters and one for the extra keys. Those are
// in the same plug, so that is part of the mark. Empty for what is not a real keyboard or mouse.
std::string markOf(Display* display, const XIDeviceInfo& device) {
    const std::string name = device.name ? device.name : "";
    if (name.find("XTEST") != std::string::npos) return {}; // keys that a program presses
    const std::string node = aboutDevice(display, device.deviceid, "Device Node");
    std::string plug;
    if (const auto at = node.rfind('/'); at != std::string::npos) std::getline(std::ifstream("/sys/class/input/" + node.substr(at + 1) + "/device/phys"), plug);
    if (plug.find("button/") != std::string::npos || plug.find("video/") != std::string::npos) return {}; // the power button and such
    if (const auto at = plug.rfind("/input"); at != std::string::npos) plug.resize(at);
    if (plug.empty()) return name;
    return plug + " " + aboutDevice(display, device.deviceid, "Device Product ID");
}

class LinuxPlatform final : public Module, public Platform {
public:
    explicit LinuxPlatform(WindowSettings settings) : settings_(std::move(settings)) {}
    ~LinuxPlatform() override { closeWindow(); }

    ModuleInfo info() const override { return {"AI_linux-platform", {0, 1}, {{"platform", {1, 6}}}, {}}; }

    void start(Kernel& kernel) override {
        kernel_ = &kernel;
        startTime_ = std::chrono::steady_clock::now();
        closeRequested_ = false;
        openWindow();
        askForDevices();
        kernel.provide<Platform>(*this);
    }

    void update(double) override {
        while (XPending(display())) {
            XEvent event;
            XNextEvent(display(), &event);
            handle(event);
        }
        // Sent from here, so a listener may safely fail.
        const auto changes = std::exchange(changes_, {});
        for (const auto& change : changes) {
            std::visit([this](const auto& message) { kernel_->messages().publish(message); }, change);
        }
        if (holding_ && focused_) toMiddle();
        // Nothing can be seen while minimised, so do not keep the processor busy.
        if (minimised()) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }

    void stop() noexcept override {
        closeWindow();
        kernel_ = nullptr;
    }

    void holdPointer(bool hold) override {
        if (window_.window == 0 || hold == holding_) return;
        holding_ = hold;
        last_.reset();
        if (!settings_.visible || !focused_) return;
        if (hold) {
            Window root = 0, child = 0;
            int x = 0, y = 0;
            unsigned keys = 0;
            XQueryPointer(display(), window_.window, &root, &child, &x, &y, &heldFrom_.first, &heldFrom_.second, &keys);
            grab();
            toMiddle();
        } else {
            letPointerGo();
            XWarpPointer(display(), 0, window_.window, 0, 0, 0, 0, heldFrom_.first, heldFrom_.second);
            XFlush(display());
        }
    }

    WindowSize windowSize() const override {
        if (window_.window == 0 || minimised()) return {};
        Window root = 0;
        int x = 0, y = 0;
        unsigned width = 0, height = 0, border = 0, depth = 0;
        if (!XGetGeometry(display(), window_.window, &root, &x, &y, &width, &height, &border, &depth)) return {};
        return {static_cast<int>(width), static_cast<int>(height)};
    }
    bool closeRequested() const override { return closeRequested_; }
    bool focused() const override { return !settings_.visible || focused_; }
    std::vector<std::string> attachedKeyboards() const override {
        std::vector<std::string> marks;
        int count = 0;
        XIDeviceInfo* all = knowsDevices_ ? XIQueryDevice(display(), XIAllDevices, &count) : nullptr;
        for (int i = 0; i < count; ++i) {
            if (all[i].use != XISlaveKeyboard) continue;
            const std::string mark = markOf(display(), all[i]);
            if (!mark.empty() && std::find(marks.begin(), marks.end(), mark) == marks.end()) marks.push_back(mark);
        }
        if (all) XIFreeDeviceInfo(all);
        return marks;
    }
    std::vector<Device> devices() const override { return devices_; }
    void setTitle(const std::string& title) override {
        XChangeProperty(display(), window_.window, atom("_NET_WM_NAME"), atom("UTF8_STRING"), 8, PropModeReplace, reinterpret_cast<const unsigned char*>(title.data()), static_cast<int>(title.size()));
        XStoreName(display(), window_.window, title.c_str()); // for old desktops
    }
    double secondsSinceStart() const override {
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - startTime_).count();
    }
    void* nativeWindow() const override { return const_cast<LinuxWindow*>(&window_); }
    bool fullScreen() const override { return full_; }
    void setFullScreen(bool full) override {
        if (window_.window == 0 || settings_.inside || full == full_) return;
        full_ = full;
        // The desktop does it.
        XEvent wish{};
        wish.xclient.type = ClientMessage;
        wish.xclient.window = window_.window;
        wish.xclient.message_type = atom("_NET_WM_STATE");
        wish.xclient.format = 32;
        wish.xclient.data.l[0] = full ? 1 : 0;
        wish.xclient.data.l[1] = static_cast<long>(atom("_NET_WM_STATE_FULLSCREEN"));
        wish.xclient.data.l[3] = 1; // from a program
        XSendEvent(display(), DefaultRootWindow(display()), False, SubstructureRedirectMask | SubstructureNotifyMask, &wish);
        XFlush(display());
    }

private:
    [[nodiscard]] Display* display() const { return window_.display.get(); }
    [[nodiscard]] Atom atom(const char* name) const { return XInternAtom(display(), name, False); }
    [[nodiscard]] bool minimised() const { return settings_.visible && wasShown_ && !shown_; }

    void openWindow() {
        window_ = {openDisplay(), 0, settings_.visible};
        const auto outer = static_cast<Window>(reinterpret_cast<std::uintptr_t>(settings_.inside));
        const int screen = DefaultScreen(display());
        XSetWindowAttributes how{};
        how.event_mask = KeyPressMask | KeyReleaseMask | ButtonPressMask | ButtonReleaseMask | PointerMotionMask | FocusChangeMask | StructureNotifyMask;
        if (settings_.place) {
            settings_.width = settings_.place->width;
            settings_.height = settings_.place->height;
        }
        window_.window = XCreateWindow(display(), outer ? outer : RootWindow(display(), screen), 0, 0, static_cast<unsigned>(std::max(settings_.width, 1)), static_cast<unsigned>(std::max(settings_.height, 1)),
                                       0, CopyFromParent, InputOutput, nullptr, CWEventMask, &how);
        if (window_.window == 0) throw PlatformError("Linux could not open the window");
        setTitle(settings_.title);
        close_ = atom("WM_DELETE_WINDOW");
        XSetWMProtocols(display(), window_.window, &close_, 1); // so that the game decides when to end
        XkbSetDetectableAutoRepeat(display(), True, nullptr);   // holding a key does not let it go in between
        typing_ = XOpenIM(display(), nullptr, nullptr, nullptr);
        if (typing_) typingHere_ = XCreateIC(typing_, XNInputStyle, XIMPreeditNothing | XIMStatusNothing, XNClientWindow, window_.window, XNFocusWindow, window_.window, nullptr);
        if (settings_.visible) XMapWindow(display(), window_.window);
        XFlush(display());
    }

    // Without a picture for the pointer, and only inside the window.
    void grab() {
        if (nothing_ == 0) {
            char none[1]{};
            XColor black{};
            const Pixmap empty = XCreateBitmapFromData(display(), window_.window, none, 1, 1);
            nothing_ = XCreatePixmapCursor(display(), empty, empty, &black, &black, 0, 0);
            XFreePixmap(display(), empty);
        }
        grabbed_ = XGrabPointer(display(), window_.window, True, ButtonPressMask | ButtonReleaseMask | PointerMotionMask, GrabModeAsync, GrabModeAsync,
                                window_.window, nothing_, CurrentTime) == GrabSuccess;
    }
    void letPointerGo() {
        if (std::exchange(grabbed_, false)) XUngrabPointer(display(), CurrentTime);
        XFlush(display());
    }
    // Only while this window is used. The pointer of someone who does something else is theirs.
    void toMiddle() {
        const WindowSize size = windowSize();
        if (!settings_.visible || size.width <= 0 || size.height <= 0) return;
        if (!grabbed_) grab();
        const std::pair middle{size.width / 2, size.height / 2};
        if (last_ == middle) return;
        XWarpPointer(display(), 0, window_.window, 0, 0, 0, 0, middle.first, middle.second);
        XFlush(display());
        last_ = middle;
    }
    void moved(int x, int y) {
        if (!holding_) return changes_.push_back(MouseMoved{x, y});
        if (!focused()) return last_.reset();
        if (last_ && *last_ != std::pair{x, y}) changes_.push_back(MouseTurned{static_cast<double>(x - last_->first), static_cast<double>(y - last_->second)});
        last_ = {x, y};
    }

    void closeWindow() noexcept {
        if (window_.window != 0) {
            holdPointer(false);
            if (nothing_ != 0) XFreeCursor(display(), std::exchange(nothing_, 0));
        }
        if (typingHere_) XDestroyIC(std::exchange(typingHere_, nullptr));
        if (typing_) XCloseIM(std::exchange(typing_, nullptr));
        if (window_.window != 0) {
            XDestroyWindow(display(), std::exchange(window_.window, 0));
            XFlush(display());
        }
        window_.display.reset();
        focused_ = shown_ = wasShown_ = full_ = false;
        held_.clear();
        changes_.clear();
        numbers_.clear();
    }

    // Asks X11 to also say which keyboard or mouse something came from. The usual messages keep coming too.
    void askForDevices() {
        int first = 0, error = 0, major = 2, minor = 0;
        knowsDevices_ = XQueryExtension(display(), "XInputExtension", &opcode_, &first, &error) && XIQueryVersion(display(), &major, &minor) == Success;
        if (!knowsDevices_) return; // then everything comes from an unknown device
        unsigned char bits[XIMaskLen(XI_LASTEVENT)]{};
        for (const int event : {XI_RawKeyPress, XI_RawKeyRelease, XI_RawButtonPress, XI_RawMotion}) XISetMask(bits, event);
        XIEventMask mask{XIAllMasterDevices, sizeof(bits), bits};
        XISelectEvents(display(), DefaultRootWindow(display()), &mask, 1);
        XFlush(display());
    }

    // The number of a keyboard or mouse. There is none for keys that a program presses.
    DeviceId idOf(int number, bool keyboard) {
        const auto known = numbers_.find(number);
        if (known != numbers_.end()) return known->second;
        int count = 0;
        XIDeviceInfo* info = XIQueryDevice(display(), number, &count);
        const std::string mark = info && count > 0 ? markOf(display(), info[0]) : std::string();
        if (info) XIFreeDeviceInfo(info);
        if (mark.empty()) return numbers_[number] = unknownDevice;
        const std::string kind = keyboard ? "keyboard " : "mouse ";
        int same = 1;
        for (const auto& device : devices_) {
            if (!device.name.starts_with(kind)) continue;
            if (device.mark == mark) return numbers_[number] = device.id;
            ++same;
        }
        const DeviceId id = static_cast<DeviceId>(devices_.size()) + 1;
        devices_.push_back({id, kind + std::to_string(same), mark});
        return numbers_[number] = id;
    }

    // Empty for keys that are not reported. Keyboards for other alphabets often have the usual letters as well,
    // and some have their numbers behind Shift.
    std::string keyName(unsigned code) const {
        for (unsigned group = 0; group < 4; ++group) {
            for (unsigned level = 0; level < 2; ++level) {
                const auto found = namesOfKeys().find(XkbKeycodeToKeysym(display(), static_cast<KeyCode>(code), group, level));
                if (found != namesOfKeys().end()) return found->second;
            }
        }
        return {};
    }

    void deviceInput(const XIRawEvent& input) {
        if (!focused_) return; // these also come while another program is used
        if (input.evtype == XI_RawMotion || input.evtype == XI_RawButtonPress) {
            mouse_ = idOf(input.sourceid, false);
            return;
        }
        const std::string name = keyName(static_cast<unsigned>(input.detail));
        const DeviceId device = idOf(input.sourceid, true);
        if (name.empty() || device == unknownDevice) return;
        if (input.evtype == XI_RawKeyRelease) {
            if (!release(name, device)) release(name, unknownDevice);
        } else if (!held_.contains({name, unknownDevice})) {
            press(name, device);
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
    void releaseAllKeys() {
        for (const auto& [name, device] : held_) changes_.push_back(KeyChanged{name, false, device});
        held_.clear();
    }

    // The usual message only counts when no device told about the same key.
    void keyDown(XKeyEvent& event) {
        const std::string name = keyName(event.keycode);
        const KeySym key = XkbKeycodeToKeysym(display(), static_cast<KeyCode>(event.keycode), 0, 0);
        const bool now = fullKey_ != event.keycode;
        fullKey_ = 0;
        if (key == XK_F11 || (key == XK_Return && (event.state & Mod1Mask))) {
            fullKey_ = event.keycode; // holding it repeats it
            if (now) setFullScreen(!full_);
            if (key == XK_Return) return;
        }
        const auto same = held_.lower_bound({name, 0});
        if (!name.empty() && (same == held_.end() || same->first != name)) press(name, unknownDevice);
        typed(event);
    }
    void typed(XKeyEvent& event) {
        char text[64]{};
        KeySym key = 0;
        Status status = 0;
        const int count = typingHere_ ? Xutf8LookupString(typingHere_, &event, text, sizeof(text), &key, &status) : XLookupString(&event, text, sizeof(text), &key, nullptr);
        if (status == XBufferOverflow || count <= 0 || count > static_cast<int>(sizeof(text))) return;
        const auto first = static_cast<unsigned char>(text[0]);
        if (first >= 32 && first != 127) changes_.push_back(TextTyped{std::string(text, static_cast<std::size_t>(count))});
    }

    void mouse(const XButtonEvent& event, bool down) {
        if (event.button == Button4 || event.button == Button5) {
            if (down) changes_.push_back(MouseWheelTurned{event.button == Button4 ? 1.0 : -1.0});
            return;
        }
        if (event.button < Button1 || event.button > Button3) return;
        if (down && settings_.inside) XSetInputFocus(display(), window_.window, RevertToParent, CurrentTime);
        const MouseButton button = event.button == Button1 ? MouseButton::left : event.button == Button2 ? MouseButton::middle : MouseButton::right;
        changes_.push_back(MouseButtonChanged{button, down, event.x, event.y, (event.state & ShiftMask) != 0, mouse_});
    }

    void handle(XEvent& event) {
        if (event.type == GenericEvent && event.xcookie.extension == opcode_) {
            if (!XGetEventData(display(), &event.xcookie)) return;
            deviceInput(*static_cast<const XIRawEvent*>(event.xcookie.data));
            XFreeEventData(display(), &event.xcookie);
            return;
        }
        // Letters that are made with more than one key do not come before the last one.
        const bool taken = XFilterEvent(&event, 0);
        switch (event.type) {
        case ClientMessage:
            if (static_cast<Atom>(event.xclient.data.l[0]) == close_) closeRequested_ = true;
            break;
        case KeyPress:
            if (!taken) keyDown(event.xkey);
            break;
        case KeyRelease: release(keyName(event.xkey.keycode), unknownDevice); break;
        case ButtonPress: mouse(event.xbutton, true); break;
        case ButtonRelease: mouse(event.xbutton, false); break;
        case MotionNotify: moved(event.xmotion.x, event.xmotion.y); break;
        case MapNotify: shown_ = wasShown_ = true; break;
        case UnmapNotify: shown_ = false; break;
        case MappingNotify: XRefreshKeyboardMapping(&event.xmapping); break;
        case FocusIn:
            if (event.xfocus.mode == NotifyGrab || event.xfocus.mode == NotifyUngrab || event.xfocus.detail == NotifyPointer) break;
            focused_ = true;
            if (typingHere_) XSetICFocus(typingHere_);
            break;
        case FocusOut:
            if (event.xfocus.mode == NotifyGrab || event.xfocus.mode == NotifyUngrab || event.xfocus.detail == NotifyPointer) break;
            focused_ = false;
            if (holding_) letPointerGo();
            last_.reset();
            if (typingHere_) XUnsetICFocus(typingHere_);
            releaseAllKeys(); // the key-up would go to another window
            break;
        default: break;
        }
    }

    WindowSettings settings_;
    Kernel* kernel_ = nullptr;
    LinuxWindow window_;
    Atom close_ = 0;
    XIM typing_ = nullptr;
    XIC typingHere_ = nullptr;
    int opcode_ = -1; // the number of the part of X11 that knows the devices
    unsigned fullKey_ = 0; // of the keyboard, while it is held
    bool knowsDevices_ = false, closeRequested_ = false, full_ = false, focused_ = false, shown_ = false, wasShown_ = false;
    std::chrono::steady_clock::time_point startTime_;
    std::set<std::pair<std::string, DeviceId>> held_;
    std::map<int, DeviceId> numbers_; // from the numbers of X11
    std::vector<Device> devices_;
    DeviceId mouse_ = unknownDevice; // the one that was used last
    bool holding_ = false, grabbed_ = false;
    Cursor nothing_ = 0;                      // a pointer that cannot be seen
    std::pair<int, int> heldFrom_;            // in the window
    std::optional<std::pair<int, int>> last_; // where the held pointer was, in the window. Nothing when that is not known
    std::vector<std::variant<KeyChanged, TextTyped, MouseMoved, MouseTurned, MouseButtonChanged, MouseWheelTurned>> changes_;
};

} // namespace

const std::vector<std::string>& keyboardKeys() {
    static const std::vector<std::string> keys = [] {
        std::set<std::string> all;
        for (const auto& [code, name] : namesOfKeys()) all.insert(name);
        return std::vector<std::string>(all.begin(), all.end());
    }();
    return keys;
}

std::unique_ptr<Module> makePlatform(WindowSettings settings) { return std::make_unique<LinuxPlatform>(std::move(settings)); }

} // namespace accursed
