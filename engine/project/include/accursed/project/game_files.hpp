#pragma once

#include <array>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "accursed/animation/clip.hpp"
#include "accursed/audio/audio.hpp"
#include "accursed/blocks/blocks.hpp"
#include "accursed/input/input.hpp"
#include "accursed/physics/physics.hpp"
#include "accursed/project/model.hpp"
#include "accursed/project/text_file.hpp"
#include "accursed/rendering/rendering.hpp"

namespace accursed {

// What happens when a player touches an object.
struct TouchAction {
    enum class Kind { nothing, disappear, restart, sendBack, goTo } kind = Kind::nothing;
    std::string scene; // for goTo
};

// One [object] in a scene file, or one [light], which is an object that only gives light.
struct ObjectData {
    std::string name;
    std::string file;
    int line = 0;
    Placement placement;
    std::optional<Look> look; // empty when it is invisible
    std::optional<Body> body; // empty when nothing bumps into it
    std::optional<Light> light; // from its middle
    std::vector<Light> glow;    // from glowing pixels of its model. Filled in by fitted
    std::shared_ptr<const Model> model; // empty when it is one plain box
    bool ownSize = false, ownSpacing = false; // false when they come from the model
    std::array<int, 3> copies{1, 1, 1};
    Vec3 spacing{1, 1, 1};
    std::optional<bool> onGround; // height is measured from the landscape. Players do this unless told otherwise
    TouchAction touched;
    bool player = false, npc = false;
    double speed = 6, jump = 11; // for players
    double watches = 8;          // NPCs turn to a player this many meters away, or 0 for never
    double wanders = 0;          // NPCs walk around, up to this many meters from where they start, or 0 for never
    double chases = 0;           // NPCs come after a player this many meters away, or 0 for never
    std::string animation;       // to play while standing still, or empty for the usual one
    // Names of sounds, or empty for none.
    std::string sound;           // plays all the time, or again every so many seconds
    double soundEvery = 0;       // seconds, or 0 for all the time
    std::string touchSound, stepSound, jumpSound, chaseSound;
    Facing facing;               // the way a player or NPC with a model faces at first
    std::shared_ptr<const Rig> rig; // for models that move. Filled in by fitted
    [[nodiscard]] bool moves() const { return model && look && (player || npc || !animation.empty()); }
};

// The same object, ready for a world where z is height or a world where it is
// not. Its model stands at the bottom of its body.
[[nodiscard]] ObjectData fitted(ObjectData object, bool zIsHeight);

// The place of every copy, starting with the first. With a landscape, objects
// that belong on the ground stand on it.
[[nodiscard]] std::vector<Placement> placesOf(const ObjectData& object, const Landscape* landscape = nullptr);

// The names of the sounds a kind of block makes, or empty for none.
struct BlockSounds {
    std::string dig, build;
};

// The [landscape] of a scene, made of blocks or tiles.
struct LandscapeData {
    LandscapeSettings settings;
    std::shared_ptr<const BlockKinds> kinds;
    std::map<std::string, BlockSounds> sounds; // by the name of the block
    double view = 64;  // meters
    bool build = true; // whether the player can dig and place blocks
    std::string file;
    int line = 0;
};

// One file in the scenes folder.
struct SceneData {
    std::string name;
    std::string file;
    EnvironmentChoice environment;
    std::string camera; // empty means the environment's own
    Color background{0.09f, 0.10f, 0.14f};
    Daylight daylight; // shines everywhere
    std::optional<Vec3> gravity;
    Vec3 lookAt;            // only used when there is no player
    double fallLimit = -30; // players below this start again
    std::optional<LandscapeData> landscape;
    std::vector<ObjectData> objects;
};

// Everything in a game's folder.
struct GameData {
    std::string title;
    std::string start; // the first scene
    int width = 1280, height = 720;
    std::map<std::string, std::string> modules; // contract to module name
    std::map<std::string, SceneData> scenes;
    std::vector<Clip> clips; // from the animations folder
    std::vector<Sound> sounds; // from every [sound], wherever it is
    std::vector<GameAction> actions; // the usual ones, with the keys from [controls]
};

// What players can do in every game, and the keys for it.
[[nodiscard]] std::vector<GameAction> usualActions();

// Things to use as if they were in the game's folder, without saving them
// there. They replace what has the same name.
struct GameExtras {
    std::map<std::string, std::shared_ptr<const Model>> models; // by names such as player/hero
    std::map<std::string, std::string> scenes;                  // the text of each
    std::string start;                                          // the first scene, or empty for the game's own
};

// Reads game.txt, every .txt file in the scenes folder, and the models they use.
[[nodiscard]] GameData loadGame(const std::filesystem::path& folder, const GameExtras& extras = {});

// One animation, and all of a game's, by name.
[[nodiscard]] Clip parseClip(const std::string& text, const std::string& name, const std::string& file);
[[nodiscard]] std::vector<Clip> loadClips(const std::filesystem::path& game);
// Everything in a file. name is only for the message when it cannot be opened.
[[nodiscard]] std::string readTextFile(const std::filesystem::path& path, const std::string& name);

// When each of the game's files was last saved, to notice changes.
using SaveTimes = std::map<std::filesystem::path, std::filesystem::file_time_type>;
[[nodiscard]] SaveTimes saveTimes(const std::filesystem::path& folder);

} // namespace accursed
