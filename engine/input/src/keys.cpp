// Made by AI
#include <algorithm>

#include "accursed/input/input.hpp"

namespace accursed {

const std::vector<std::string>& mouseKeys() {
    static const std::vector<std::string> keys{"mouse left", "mouse middle", "mouse right", "wheel up", "wheel down"};
    return keys;
}

const std::vector<std::string>& controllerKeys() {
    static const std::vector<std::string> keys{
        "pad a", "pad b", "pad x", "pad y", "pad up", "pad down", "pad left", "pad right", "pad start", "pad back",
        "pad left bumper", "pad right bumper", "pad left trigger", "pad right trigger",
        "pad left stick up", "pad left stick down", "pad left stick left", "pad left stick right", "pad left stick press",
        "pad right stick up", "pad right stick down", "pad right stick left", "pad right stick right", "pad right stick press"};
    return keys;
}

bool isKey(const std::string& name) {
    const auto within = [&](const std::vector<std::string>& keys) { return std::find(keys.begin(), keys.end(), name) != keys.end(); };
    const auto [keyboard, key] = keyboardOf(name);
    if (keyboard > 0) return std::find(keyboardKeys().begin(), keyboardKeys().end(), key) != keyboardKeys().end();
    return within(keyboardKeys()) || within(mouseKeys()) || within(controllerKeys());
}

bool isControllerKey(const std::string& name) { return name.starts_with("pad "); }

std::pair<int, std::string> keyboardOf(const std::string& name) {
    const std::size_t dash = name.find('-');
    if (!name.starts_with("kb_") || dash == std::string::npos || dash < 4 || dash > 5 || name[3] == '0') return {0, name};
    int number = 0;
    for (std::size_t i = 3; i < dash; ++i) {
        if (name[i] < '0' || name[i] > '9') return {0, name};
        number = number * 10 + (name[i] - '0');
    }
    return {number, name.substr(dash + 1)};
}

std::vector<std::string> parseKeys(const std::string& text) {
    std::vector<std::string> keys;
    std::size_t from = 0;
    while (from <= text.size()) {
        const std::size_t to = std::min(text.find(',', from), text.size());
        std::string key = text.substr(from, to - from);
        from = to + 1;
        key.erase(0, std::min(key.find_first_not_of(" \t"), key.size()));
        key.erase(key.find_last_not_of(" \t") + 1);
        std::transform(key.begin(), key.end(), key.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
        if (key == "none" && keys.empty() && from > text.size()) return {};
        if (!isKey(key)) throw InputError("There is no key named '" + key + "'");
        if (std::find(keys.begin(), keys.end(), key) == keys.end()) keys.push_back(key);
    }
    return keys;
}

std::string textOfKeys(const std::vector<std::string>& keys) {
    std::string text;
    for (const auto& key : keys) text += (text.empty() ? "" : ", ") + key;
    return text.empty() ? "none" : text;
}

} // namespace accursed