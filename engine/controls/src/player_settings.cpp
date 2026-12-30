// Made by AI
#include "accursed/controls/player_settings.hpp"

#include <algorithm>
#include <fstream>

namespace accursed {

PlayerSettings loadPlayerSettings(const std::filesystem::path& file) {
    PlayerSettings settings;
    std::ifstream from(file);
    const std::string keysFor = "keys for ";
    for (std::string line; std::getline(from, line);) {
        const std::size_t equals = line.find(" = ");
        if (equals == std::string::npos) continue;
        const std::string name = line.substr(0, equals), value = line.substr(equals + 3);
        if (name == "captions") settings.captions = value != "no";
        else if (name == "full screen") settings.fullScreen = value == "yes";
        else if (name == "keyboard") settings.keyboards.push_back(value);
        else if (name.starts_with(keysFor)) {
            try {
                settings.keys[name.substr(keysFor.size())] = parseKeys(value);
            } catch (const InputError&) {
                // Someone made a mistake in the file. The usual keys still work.
            }
        }
    }
    return settings;
}

void savePlayerSettings(const PlayerSettings& settings, const std::filesystem::path& file) {
    std::ofstream to(file);
    to << "captions = " << (settings.captions ? "yes" : "no") << "\n";
    if (settings.fullScreen) to << "full screen = yes\n";
    for (const auto& [action, keys] : settings.keys) to << "keys for " << action << " = " << textOfKeys(keys) << "\n";
    for (const auto& keyboard : settings.keyboards) to << "keyboard = " << keyboard << "\n"; // the first one is KB_1
}

void useSettings(const PlayerSettings& settings, Input& input, ControlsMenu& menu, const Platform& platform) {
    for (const auto& action : input.actions()) {
        if (const auto chosen = settings.keys.find(action.name); chosen != settings.keys.end()) input.setKeys(action.name, chosen->second);
    }
    const auto attached = platform.attachedKeyboards();
    const bool known = std::any_of(settings.keyboards.begin(), settings.keyboards.end(), [&](const std::string& mark) {
        return std::find(attached.begin(), attached.end(), mark) != attached.end();
    });
    if (known || attached.empty()) input.setKeyboards(settings.keyboards);
    else if (attached.size() == 1) input.setKeyboards(attached);
    else menu.askForKeyboard();
}

} // namespace accursed