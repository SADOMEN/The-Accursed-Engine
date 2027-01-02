// Made by AI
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
#include "accursed/project/assets.hpp"
#include "accursed/project/model.hpp"
#include "accursed/project/text_file.hpp"
#include "accursed/rendering/rendering.hpp"

namespace accursed {

// A line of commands from a file, such as "disappear". See commands.hpp for what it can say.
struct CommandLine {
    std::string text; // empty for nothing
    std::string file;
    int line = 0;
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
    double scale = 1;                   // of the model, which is already that large
    bool ownSize = false, ownSpacing = false; // false when they come from the model
    std::array<int, 3> copies{1, 1, 1};
    Vec3 spacing{1, 1, 1};
    std::optional<bool> onGround; // height is measured from the landscape. Players do this unless told otherwise
    CommandLine touched, used; // when a player touches it, or stands near it and uses it
    CommandLine hit;           // when a player clicks on it from nearby
    bool starts = true;        // false when it is not there until a command makes it
    bool player = false, npc = false;
    double speed = 6, jump = 11; // for players
    double sprint = 1;           // how many times as fast a player sprints
    double watches = 8;          // NPCs turn to a player this many meters away, or 0 for never
    double wanders = 0;          // NPCs walk around, up to this many meters from where they start, or 0 for never
    bool swims = false;          // NPCs that live in a fluid and never leave it
    double hops = 0;             // NPCs get around by hopping, this many meters a second upwards, or 0 to walk
    bool ethereal = false;       // NPCs that float, and go through everything
    bool squeezes = false;       // NPCs that get through bars, and make themselves small for tight places
    double chases = 0;           // NPCs come after a player this many meters away, or 0 for never
    std::string mind;            // decides what an NPC does, or empty for the usual one. See ai.hpp
    std::string group;           // NPCs of one group help each other
    bool needsToSee = false;     // whether walls hide players from it
    CommandLine chasesWhen;      // a condition, such as trust < 0, or empty for always
    std::string animation;       // to play while standing still, or empty for the usual one
    // Names of sounds, or empty for none.
    std::string sound;           // plays all the time, or again every so many seconds
    double soundEvery = 0;       // seconds, or 0 for all the time
    std::string touchSound, stepSound, jumpSound, chaseSound;
    Facing facing;               // the way a player or NPC with a model faces at first
    std::shared_ptr<const Rig> rig; // for models that move. Filled in by fitted
    std::vector<Setting> others; // settings for parts of the game. See game_part.hpp
    [[nodiscard]] bool moves() const { return model && look && (player || npc || !animation.empty() || hasPhysics(*model)); }
};

// The same object, ready for a world where z is height or a world where it is
// not. Its model stands at the bottom of its body.
[[nodiscard]] ObjectData fitted(ObjectData object, bool zIsHeight);

// The rig of an object that is ready, with something else in place of its model, such as the same body with a hat.
// It stands where the object's own model would.
[[nodiscard]] Rig rigLike(const ObjectData& object, const Model& model, bool zIsHeight);

// The place of every copy, starting with the first. With a landscape, objects
// that belong on the ground stand on it.
[[nodiscard]] std::vector<Placement> placesOf(const ObjectData& object, const Landscape* landscape = nullptr);

// The names of the sounds a kind of block makes, or empty for none.
struct BlockSounds {
    std::string dig, build;
    std::string item; // what a player gets for digging it up and needs to build it, or empty
    std::string used, dug; // commands, for when a player uses it or digs it up
    std::string found;     // the same for each one it gave, unless a player had put it there
    std::string bonus;     // a value that gives more of the item then, or empty
    std::string title;     // what players call it, or empty for the title of its item
    double hardness = 0;   // seconds to dig it with bare hands, or 0 for at once
    std::string tool;      // the kind of tool that is made for it, or empty
    int toolLevel = 0;     // how good that has to be to get anything out of it
    std::string tree;      // trunk or leaves, for a tree that comes down when nothing holds it up any more
    std::string held;      // above, below or any, for what comes down when nothing there holds it any more, or empty
    bool facesBuilder = false; // its front goes to whoever builds it
    bool facesAway = false;    // or its back does
    bool facesTouched = false; // or its back goes to the block that it is put on, such as a shaft
};

// The [landscape] of a scene, made of blocks or tiles.
struct LandscapeData {
    LandscapeSettings settings;
    std::shared_ptr<const BlockKinds> kinds;
    std::map<std::string, BlockSounds> sounds; // by the name of the block
    double view = 64;  // meters
    bool build = true; // whether the player can dig and place blocks
    bool buildCarried = false; // and only those they have the item of
    bool outline = true;       // lines around the block that is pointed at
    std::string file;
    int line = 0;
};

// One file in the scenes folder.
struct SceneData {
    std::string name;
    std::string file;
    EnvironmentChoice environment;
    std::string camera; // empty means the environment's own
    bool cameraTurns = true; // whether players in 3D can turn it and zoom, up to seeing through their own eyes
    Color background{0.09f, 0.10f, 0.14f};
    std::optional<Color> caveBackground; // the same, for who is below the ground of a landscape
    Daylight daylight; // shines everywhere
    std::optional<Vec3> gravity;
    Vec3 lookAt;            // only used when there is no player
    double fallLimit = -30; // players below this start again
    std::optional<LandscapeData> landscape;
    std::vector<ObjectData> objects;
    // Another dimension of a scene: it is not played by itself, but far away in that one. See LandscapeSettings::region.
    std::string regionOf;
    int region = 0;
    double scale = 1; // how many meters in that scene one meter here is, for who travels
    double pull = 1;  // gravity, as a part of what it is in that scene
    std::string title; // for players, or empty
    bool keeps = false;          // whether it is as the player left it when they come back
    std::vector<Setting> others; // settings for parts of the game
};

// A [section] for a part of the game, from game.txt or from a scene.
struct OtherSection {
    std::string scene; // or empty
    Section section;
};

// Everything in a game's folder.
struct GameData {
    std::filesystem::path folder;
    std::string title;
    std::string start; // the first scene
    bool startsElsewhere = false; // because someone wants to try that scene, and not the whole game
    int width = 1280, height = 720;
    std::map<std::string, std::string> modules; // contract to module name
    std::map<std::string, SceneData> scenes;
    std::vector<Clip> clips; // from the animations folder
    std::vector<Sound> sounds; // from every [sound], wherever it is
    std::vector<GameAction> actions; // the usual ones, with the keys from [controls]
    std::vector<OtherSection> others;
};

// What players can do in every game, and the keys for it.
[[nodiscard]] std::vector<GameAction> usualActions();

// Things to use as if they were in the game's folder, without saving them
// there. They replace what has the same name.
struct GameExtras {
    std::map<std::string, std::shared_ptr<const Model>> models; // by names such as player/hero
    std::map<std::string, std::string> scenes;                  // the text of each
    std::string start;                                          // the first scene, or empty for the game's own
    Assets* assets = nullptr; // reads the files, or null for the usual way
};

// Only the first lines of game.txt, for before the engine starts.
struct GameInfo {
    std::string title = "The Accursed Engine";
    int width = 1280, height = 720;
    std::map<std::string, std::string> modules; // contract to module name
};
[[nodiscard]] GameInfo readGameInfo(const std::filesystem::path& folder);

[[nodiscard]] std::string sceneNames(const GameData& game); // with commas
// The settings that every object and every scene can have, with commas.
[[nodiscard]] std::string usualObjectSettings();
[[nodiscard]] std::string usualSceneSettings();

// Reads game.txt, every .txt file in the scenes folder, and the models they use.
[[nodiscard]] GameData loadGame(const std::filesystem::path& folder, const GameExtras& extras = {});

// One animation, and all of a game's, by name.
[[nodiscard]] Clip parseClip(const std::string& text, const std::string& name, const std::string& file);
[[nodiscard]] std::vector<Clip> loadClips(const std::filesystem::path& game);
[[nodiscard]] std::vector<Clip> loadClips(const Assets& assets);
// The text for such a file, and saving it.
[[nodiscard]] std::string writeClip(const Clip& clip);
void saveClip(const Clip& clip, const std::filesystem::path& path);
// Everything in a file. name is only for the message when it cannot be opened.
[[nodiscard]] std::string readTextFile(const std::filesystem::path& path, const std::string& name);

[[nodiscard]] SaveTimes saveTimes(const std::filesystem::path& folder);

} // namespace accursed
