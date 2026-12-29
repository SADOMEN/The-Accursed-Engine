// Made by AI
#pragma once

#include <map>
#include <memory>
#include <string>
#include <vector>

namespace accursed {

// What one controller is doing. Keys are named as in controllerKeys(), and what is not
// there is not pressed. Sticks and triggers can be anywhere from 0 to 1.
struct ControllerState {
    int number = 0; // stays the same while it is plugged in
    std::map<std::string, double> keys;
};

// Reads controllers. Add another one to Input::controllers() to support another kind.
class ControllerReader {
public:
    virtual ~ControllerReader() = default;
    // Every controller that is plugged in. Called for each picture.
    [[nodiscard]] virtual std::vector<ControllerState> read() = 0;
};

// Xbox controllers and others that work like them: windows_controllers.cpp or linux_controllers.cpp.
[[nodiscard]] std::unique_ptr<ControllerReader> makeControllerReader();

} // namespace accursed