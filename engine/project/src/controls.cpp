// Made by AI
// What players can do in a game made of text files, and the keys for it at first.

#include "accursed/project/game_files.hpp"

namespace accursed {

std::vector<GameAction> usualActions() {
    std::vector<GameAction> actions{
        {"walk left", "Walk left", {"a", "left", "pad left stick left"}},
        {"walk right", "Walk right", {"d", "right", "pad left stick right"}},
        {"walk up", "Walk up or away", {"w", "up", "pad left stick up"}},
        {"walk down", "Walk down or closer", {"s", "down", "pad left stick down"}},
        {"jump", "Jump", {"space", "pad a"}},
        {"sprint", "Sprint", {"shift", "pad left stick press"}},
        {"use", "Use or talk", {"x", "pad x"}},
        {"dig", "Dig", {"mouse left", "pad right trigger"}},
        {"build", "Build", {"mouse right", "pad left trigger"}},
        {"next block", "Next block", {"pad right bumper"}},
        {"previous block", "Previous block", {"pad left bumper"}},
        {"no block", "Empty hand, to dig without building", {"0", "grave"}},
        {"turn block", "Turn block around", {"r", "pad up"}},
        {"thin walls", "Build thin walls or whole blocks", {"tab"}},
        {"turn block forwards", "Turn block forwards", {"t", "pad right"}},
        {"turn block sideways", "Turn block sideways", {"f", "pad down"}},
        {"look left", "Look left", {"pad right stick left"}},
        {"look right", "Look right", {"pad right stick right"}},
        {"look up", "Look up", {"pad right stick up"}},
        {"look down", "Look down", {"pad right stick down"}},
        {"turn camera", "Turn the camera", {"mouse middle", "pad right stick press"}},
        {"zoom in", "Zoom in", {"wheel up"}},
        {"zoom out", "Zoom out", {"wheel down"}},
        {"captions", "Captions on or off", {"c", "pad back"}},
        // These have no title, so the settings do not list them.
        {"settings", "", {"escape", "pad start"}},
        {"quit", "", {}}}; // the settings have a line for it
    for (int i = 1; i <= 9; ++i) actions.push_back({"block " + std::to_string(i), "", {std::to_string(i)}});
    return actions;
}

} // namespace accursed