// Made by AI
// Controllers on Linux, read right from the devices in /dev/input.

#include <fcntl.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <utility>

#include "accursed/input/controllers.hpp"

namespace accursed {

namespace {

using Clock = std::chrono::steady_clock;
constexpr auto betweenLooks = std::chrono::seconds(1); // for ones that were plugged in
constexpr std::size_t most = 4;                        // as many as on Windows
constexpr double leftIgnored = 0.24, rightIgnored = 0.265, triggerIgnored = 0.118; // the same parts as on Windows

// Which bits are on, such as buttons that are down.
template <std::size_t Count>
class Bits {
public:
    [[nodiscard]] bool has(int bit) const { return (all_[static_cast<std::size_t>(bit) / 8] >> (bit % 8) & 1) != 0; }
    [[nodiscard]] unsigned char* data() { return all_.data(); }
    static constexpr std::size_t size = Count / 8 + 1;

private:
    std::array<unsigned char, size> all_{};
};
using Buttons = Bits<KEY_MAX>;

// Sticks never rest exactly in the middle, so the first part does not count.
void stick(std::map<std::string, double>& keys, const std::string& name, double x, double y, double ignored) {
    const double length = std::hypot(x, y);
    if (length <= ignored) return;
    const double part = std::min((length - ignored) / (1 - ignored), 1.0) / length;
    if (x > 0) keys[name + " right"] = x * part;
    if (x < 0) keys[name + " left"] = -x * part;
    if (y < 0) keys[name + " up"] = -y * part;
    if (y > 0) keys[name + " down"] = y * part;
}

class LinuxControllers final : public ControllerReader {
public:
    LinuxControllers() = default;
    ~LinuxControllers() override {
        for (const auto& one : open_) {
            if (one.file >= 0) ::close(one.file);
        }
    }
    LinuxControllers(const LinuxControllers&) = delete;
    LinuxControllers& operator=(const LinuxControllers&) = delete;

    std::vector<ControllerState> read() override {
        if (const auto now = Clock::now(); now >= lookAgain_) {
            look();
            lookAgain_ = now + betweenLooks;
        }
        std::vector<ControllerState> found;
        for (std::size_t i = 0; i < open_.size(); ++i) {
            if (open_[i].file < 0) continue;
            ControllerState state{static_cast<int>(i), {}};
            if (readOne(open_[i], state.keys)) {
                found.push_back(std::move(state));
            } else { // it was unplugged
                ::close(open_[i].file);
                open_[i] = {};
            }
        }
        return found;
    }

private:
    struct Open {
        int file = -1;
        std::string path;
        bool swapped = false; // most call the left button X, and Linux calls the upper one that for these
    };

    void look() {
        std::error_code none;
        for (const auto& entry : std::filesystem::directory_iterator("/dev/input", none)) {
            const std::string path = entry.path().string();
            if (entry.path().filename().string().rfind("event", 0) != 0) continue;
            if (std::any_of(open_.begin(), open_.end(), [&](const Open& one) { return one.path == path; })) continue;
            const auto place = std::find_if(open_.begin(), open_.end(), [](const Open& one) { return one.file < 0; });
            if (place == open_.end()) return;
            const int file = ::open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
            if (file < 0) continue; // keyboards and mice are not for everyone to read
            Buttons buttons;
            input_id id{};
            if (ioctl(file, EVIOCGBIT(EV_KEY, Buttons::size), buttons.data()) < 0 || !buttons.has(BTN_GAMEPAD) || ioctl(file, EVIOCGID, &id) < 0) {
                ::close(file);
                continue;
            }
            constexpr int sony = 0x054C, nintendo = 0x057E;
            *place = {file, path, id.vendor == sony || id.vendor == nintendo};
        }
    }

    // From -1 to 1, or from 0 to 1 for a trigger. In the middle when it does not have this one, and -1 for a trigger.
    static double amount(int file, int axis, bool trigger = false) {
        input_absinfo info{};
        if (ioctl(file, EVIOCGABS(axis), &info) < 0 || info.maximum <= info.minimum) return trigger ? -1 : 0;
        const double part = static_cast<double>(info.value - info.minimum) / (info.maximum - info.minimum);
        return trigger ? part : part * 2 - 1;
    }

    static bool readOne(const Open& one, std::map<std::string, double>& keys) {
        Buttons down;
        if (ioctl(one.file, EVIOCGKEY(Buttons::size), down.data()) < 0) return false;
        const std::array<std::pair<int, const char*>, 14> buttons{{
            {BTN_SOUTH, "pad a"}, {BTN_EAST, "pad b"}, {one.swapped ? BTN_WEST : BTN_NORTH, "pad x"}, {one.swapped ? BTN_NORTH : BTN_WEST, "pad y"},
            {BTN_DPAD_UP, "pad up"}, {BTN_DPAD_DOWN, "pad down"}, {BTN_DPAD_LEFT, "pad left"}, {BTN_DPAD_RIGHT, "pad right"},
            {BTN_START, "pad start"}, {BTN_SELECT, "pad back"}, {BTN_TL, "pad left bumper"}, {BTN_TR, "pad right bumper"},
            {BTN_THUMBL, "pad left stick press"}, {BTN_THUMBR, "pad right stick press"}}};
        for (const auto& [button, name] : buttons) {
            if (down.has(button)) keys[name] = 1;
        }
        const double across = amount(one.file, ABS_HAT0X), along = amount(one.file, ABS_HAT0Y);
        if (across < -0.5) keys["pad left"] = 1;
        if (across > 0.5) keys["pad right"] = 1;
        if (along < -0.5) keys["pad up"] = 1;
        if (along > 0.5) keys["pad down"] = 1;
        stick(keys, "pad left stick", amount(one.file, ABS_X), amount(one.file, ABS_Y), leftIgnored);
        stick(keys, "pad right stick", amount(one.file, ABS_RX), amount(one.file, ABS_RY), rightIgnored);
        for (const auto& [axis, button, name] : {std::tuple{ABS_Z, BTN_TL2, "pad left trigger"}, {ABS_RZ, BTN_TR2, "pad right trigger"}}) {
            double pulled = amount(one.file, axis, true);
            if (pulled < 0) pulled = down.has(button) ? 1 : 0; // some have buttons there
            if (pulled > triggerIgnored) keys[name] = (pulled - triggerIgnored) / (1 - triggerIgnored);
        }
        return true;
    }

    std::array<Open, most> open_;
    Clock::time_point lookAgain_{};
};

} // namespace

std::unique_ptr<ControllerReader> makeControllerReader() { return std::make_unique<LinuxControllers>(); }

} // namespace accursed
