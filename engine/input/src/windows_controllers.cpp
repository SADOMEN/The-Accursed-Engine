// Made by AI
#include <windows.h>

#include <xinput.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

#include "accursed/input/controllers.hpp"

namespace accursed {

namespace {

constexpr ULONGLONG betweenLooks = 1000; // milliseconds. Looking for a missing controller is slow

constexpr std::array<std::pair<int, const char*>, 14> buttons{{
    {XINPUT_GAMEPAD_A, "pad a"}, {XINPUT_GAMEPAD_B, "pad b"}, {XINPUT_GAMEPAD_X, "pad x"}, {XINPUT_GAMEPAD_Y, "pad y"},
    {XINPUT_GAMEPAD_DPAD_UP, "pad up"}, {XINPUT_GAMEPAD_DPAD_DOWN, "pad down"}, {XINPUT_GAMEPAD_DPAD_LEFT, "pad left"}, {XINPUT_GAMEPAD_DPAD_RIGHT, "pad right"},
    {XINPUT_GAMEPAD_START, "pad start"}, {XINPUT_GAMEPAD_BACK, "pad back"},
    {XINPUT_GAMEPAD_LEFT_SHOULDER, "pad left bumper"}, {XINPUT_GAMEPAD_RIGHT_SHOULDER, "pad right bumper"},
    {XINPUT_GAMEPAD_LEFT_THUMB, "pad left stick press"}, {XINPUT_GAMEPAD_RIGHT_THUMB, "pad right stick press"}}};

// Sticks never rest exactly in the middle, so the first part does not count.
void stick(std::map<std::string, double>& keys, const std::string& name, SHORT x, SHORT y, int ignored) {
    const double length = std::hypot(x, y);
    if (length <= ignored) return;
    const double part = std::min((length - ignored) / (32767.0 - ignored), 1.0) / length;
    if (x > 0) keys[name + " right"] = x * part;
    if (x < 0) keys[name + " left"] = -x * part;
    if (y > 0) keys[name + " up"] = y * part;
    if (y < 0) keys[name + " down"] = -y * part;
}

void trigger(std::map<std::string, double>& keys, const std::string& name, BYTE amount) {
    constexpr int ignored = XINPUT_GAMEPAD_TRIGGER_THRESHOLD;
    if (amount > ignored) keys[name] = (amount - ignored) / (255.0 - ignored);
}

class XInputReader final : public ControllerReader {
public:
    std::vector<ControllerState> read() override {
        std::vector<ControllerState> found;
        const ULONGLONG now = GetTickCount64();
        for (DWORD i = 0; i < XUSER_MAX_COUNT; ++i) {
            if (now < lookAgain_[i]) continue;
            XINPUT_STATE state{};
            if (XInputGetState(i, &state) != ERROR_SUCCESS) {
                lookAgain_[i] = now + betweenLooks + i * betweenLooks / XUSER_MAX_COUNT; // not all at once
                continue;
            }
            ControllerState one{static_cast<int>(i), {}};
            const auto& pad = state.Gamepad;
            for (const auto& [button, name] : buttons) {
                if (pad.wButtons & button) one.keys[name] = 1;
            }
            stick(one.keys, "pad left stick", pad.sThumbLX, pad.sThumbLY, XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE);
            stick(one.keys, "pad right stick", pad.sThumbRX, pad.sThumbRY, XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE);
            trigger(one.keys, "pad left trigger", pad.bLeftTrigger);
            trigger(one.keys, "pad right trigger", pad.bRightTrigger);
            found.push_back(std::move(one));
        }
        return found;
    }

private:
    std::array<ULONGLONG, XUSER_MAX_COUNT> lookAgain_{};
};

} // namespace

std::unique_ptr<ControllerReader> makeControllerReader() { return std::make_unique<XInputReader>(); }

} // namespace accursed