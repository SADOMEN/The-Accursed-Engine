// Made by AI
#pragma once

// A small window with questions, such as the name of a new scene. The one who asks makes a list of
// fields, and gets it back filled in.

#include <windows.h>

#include <functional>
#include <string>
#include <vector>

namespace accursed {

struct AskField {
    enum class Kind { text, choice, check, folder, picture, note, list };
    Kind kind = Kind::text;
    std::string label;
    std::string value;                // the text, the chosen line, a path, or "yes" and "no"
    std::vector<std::string> choices; // for choice and list
    std::vector<std::string> chosen;  // for list, where any number can be chosen
};

// Waits for the person. False when they stop. done does the work, and what it returns or throws is
// shown while the window stays open, so that nothing has to be filled in twice. Empty when it worked.
[[nodiscard]] bool ask(HWND over, bool dark, const std::string& title, std::vector<AskField>& fields, const std::string& button,
                       const std::function<std::string(const std::vector<AskField>&)>& done);

} // namespace accursed
