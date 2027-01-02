// Made by AI
#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "accursed/blocks/block_grid.hpp"
#include "accursed/kernel/module.hpp"
#include "accursed/project/game_files.hpp"
#include "accursed/project/game_part.hpp"
#include "accursed/project/save_data.hpp"

namespace accursed {

// Sent when a scene has been built, also when it starts again.
struct SceneEntered {
    std::string scene;
};

// Sent right before the program closes, while everything still runs. For a last save.
struct GameEnds {};
// The player hit an object that has 'when hit'. Sent before its commands are done.
struct Struck {
    ObjectId by = 0, object = 0;
};

// The "project" contract: plays a game made of text files.
// How a player digs one block.
struct Digging {
    double seconds = 0;
    bool gives = true; // or the block is only gone
};

// Decides what the mouse buttons do when players can fight with them. See Project::useFighter.
class Fighter {
public:
    virtual ~Fighter() = default;
    [[nodiscard]] virtual bool fighting() const = 0; // then there is no digging and no building
    virtual void attack(bool left) = 0;              // while fighting
    [[nodiscard]] virtual double reach() const { return 0; } // how many meters further than usual the player can hit
};

// How players hurt creatures. Arrows are weapons too, and helpers are those that they summon.
enum class Harm { weapon, spell, helper };
// Knows whom they do not hurt. See Project::useMercy.
class Mercy {
public:
    virtual ~Mercy() = default;
    // Empty when it has nothing to say about this object.
    [[nodiscard]] virtual std::optional<bool> spares(ObjectId object, Harm how) const = 0;
};

// What the key for using things would do something with now.
struct Usable {
    ObjectId object = 0; // or 0 for a block
    Vec3 top;            // the middle of its upper side
    std::string name;    // of the object or the block, as in the game's files
    std::string title, item; // of the block, or empty
};

// Something that knows about tools.
class Digger {
public:
    virtual ~Digger() = default;
    [[nodiscard]] virtual Digging digging(const std::string& block, const BlockSounds& about) const = 0;
    // The player has dug one up by hand, after that long.
    virtual void dug(const std::string& block, const BlockSounds& about) = 0;
    // The player has built one by hand, and paid for it with an item.
    virtual void built(const BlockPlace& /*place*/, const BlockSounds& /*about*/) {}
    // How many blocks further than usual the player can dig and build.
    [[nodiscard]] virtual double reach() const { return 0; }
};

// Where an NPC should go, instead of what it wants itself.
struct Errand {
    std::optional<Vec3> goal; // empty to stand still
    double speed = 1;         // a part of its own speed
    bool determined = false;  // looks further for a way, and gets as near as it can
    bool flies = false;       // straight there through the air, also up and down. Without a goal it stays where it is
    std::string clip = {};    // the animation meanwhile, or empty for the usual ones
    std::optional<Vec3> looks = {}; // turns to this place, instead of the way it goes
};

// How somebody goes, instead of the usual way.
struct Gait {
    double pace = 1;                    // a part of their own speed. There is no sprinting
    std::string still = {}, walks = {}; // animations, or empty for the usual ones
};

// Knows which places are bad for an NPC, so that it goes around them. Without one, NPCs only mind walls and deep drops.
class Warner {
public:
    virtual ~Warner() = default;
    // Whether it would be hurt, or feel bad, in the space from low to high.
    [[nodiscard]] virtual bool isBad(ObjectId npc, const Vec3& low, const Vec3& high) const = 0;
};

// Decides which players an NPC knows about. Without one it knows all that are near.
struct Noticed {
    Vec3 place;          // where it thinks that the player is
    double distance = 0; // it comes when this is less than its 'chases'
};
class Noticer {
public:
    virtual ~Noticer() = default;
    // chases is 0 while the NPC does not come for anybody. It is asked every frame, also about players elsewhere.
    [[nodiscard]] virtual std::optional<Noticed> notices(ObjectId npc, ObjectId player, double chases, double seconds) = 0;
};

class Project {
public:
    virtual ~Project() = default;

    [[nodiscard]] virtual const std::string& currentScene() const = 0;
    // The scene that a place in the current one belongs to: the current one, or another dimension of it.
    [[nodiscard]] virtual const SceneData& areaAt(const Vec3& at) const = 0;
    // Starts a scene, at the next update.
    virtual void goTo(const std::string& scene) = 0;
    // The mistake in the latest saved files, or empty. The last good version keeps playing.
    [[nodiscard]] virtual const std::string& problem() const = 0;

    // Everything from the game's files.
    [[nodiscard]] virtual const GameData& game() const = 0;
    // The objects of the current scene, and one of them by name. Null when it is not there now.
    [[nodiscard]] virtual const std::vector<PlacedObject>& objects() const = 0;
    [[nodiscard]] virtual const PlacedObject* find(const std::string& name) const = 0;
    [[nodiscard]] virtual ObjectId player() const = 0; // the first one, or 0

    // Where the players of this computer begin in this scene, and are sent back to. They go there at once, and it is
    // saved with the game. It is the place of their feet.
    virtual void setStart(const Vec3& feet) = 0;

    // Adds one more of an [object] of this scene, also one with 'starts = no'. Without a place, it
    // goes where the file says.
    virtual ObjectId make(const std::string& name, const Vec3* at = nullptr) = 0;

    // ---- For playing together ----
    // Something that looks like the player and does nothing by itself. 0 when there is no player.
    virtual ObjectId makeFigure(const Vec3& at) = 0;
    // Objects that NPCs notice as if they were players too.
    virtual void setOthers(std::vector<ObjectId> objects) = 0;
    // The players that are in the scene now, here and on other computers.
    [[nodiscard]] virtual std::vector<ObjectId> everyone() const = 0;
    // While this is on nobody plays here, and the world only runs for others: its own player is out
    // of the way, no menu can pause it, and what the player had is saved as it was before.
    virtual void setAbsent(bool absent) = 0;
    // While this is on NPCs do nothing by themselves, because another computer moves them.
    virtual void setGuided(bool guided) = 0;

    // While this is on nothing moves and players cannot do anything, such as behind a menu.
    virtual void pause(bool paused) = 0;
    [[nodiscard]] virtual bool paused() const = 0;

    // How fast players walk, as a part of their own speed, and whether they can sprint.
    virtual void setPace(double part, bool sprints) = 0;
    // The same on top of that, for walking and for how fast a jump leaves the ground. 1 is as usual.
    virtual void setStride(double walking, double jumping) = 0;
    // Players rise at this many meters each second while they jump, wherever they are, and otherwise glide down. 0 is no flying.
    virtual void setWings(double rise) = 0;

    // Null takes it away.
    virtual void useFighter(Fighter* fighter) = 0;
    // Hits the object that is pointed at, if it has 'when hit' and is close enough.
    virtual bool strike() = 0;
    // The same for one object, wherever it is, such as with an arrow. False when it has no 'when hit'.
    virtual bool strike(ObjectId object, const Vec3& way) = 0;
    [[nodiscard]] virtual bool canStrike(ObjectId object) const = 0;
    // Whom the player does not hurt. Blows and arrows go past those. Null takes it away.
    virtual void useMercy(const Mercy* mercy) = 0;
    [[nodiscard]] virtual std::optional<bool> spares(ObjectId object, Harm how) const = 0;

    // What the player points at if it can be used and is close enough, or else the nearest thing that can be.
    [[nodiscard]] virtual std::optional<Usable> usable() const = 0;

    // The first block that the player points at within their reach, and the empty place before it. In a 2D world both are the same.
    [[nodiscard]] virtual std::optional<BlockHit> pointed(bool fluidsToo) const = 0;

    // Whether the player can turn the camera in this scene and zoom, and whether they look through their own eyes now.
    [[nodiscard]] virtual bool cameraTurns() const = 0;
    [[nodiscard]] virtual bool firstPerson() const = 0;
    virtual void turnCamera(double across, double down) = 0; // degrees, on top of what it is
    virtual void zoomCamera(double steps) = 0;               // positive is closer, and past the closest is first person
    // The same for one player or NPC, on top of that. 1 is as usual. It lasts until the scene ends.
    virtual void setPaceOf(ObjectId object, double part) = 0;
    // Until it is called again without one, or the scene ends.
    virtual void setGait(ObjectId object, const std::optional<Gait>& gait) = 0;
    // Null takes it away.
    virtual void useNoticer(Noticer* noticer) = 0;
    virtual void useWarner(Warner* warner) = 0; // or null for none
    // While this is on another part moves a player or NPC, such as someone who sits in a vehicle. It neither walks nor
    // thinks. clip is how it looks then, or empty for what fits its speed. letGo happens when a player presses the key
    // for using things. Nothing ends it, and so does the end of the scene.
    struct Held {
        std::string clip;
        std::function<void()> letGo;
    };
    virtual void hold(ObjectId object, std::optional<Held> held) = 0;
    // Sends an NPC somewhere, until this is called again without an errand. It finds the way by itself.
    virtual void direct(ObjectId npc, const std::optional<Errand>& errand) = 0;

    // The block that the player would build with, and the one that they dig up now. Empty for none.
    [[nodiscard]] virtual std::string chosenBlock() const = 0;
    [[nodiscard]] virtual std::string diggingUp() const = 0;

    // Another color behind everything above the ground, until the scene ends.
    virtual void setSky(const Color& color) = 0;

    // Digs up a block as if the player did it, with all that it gives. False when there is nothing to dig.
    virtual bool digUp(const BlockPlace& place) = 0;
    // Decides how long players dig, instead of the hardness of each block alone. Null takes it away.
    virtual void useDigger(Digger* digger) = 0;

    // Reads the game's files again at the next update, also when none was saved.
    virtual void reload() = 0;

    // The whole game as it is now, and back to it at the next update.
    // Only {"game", {{"scene", name}}} starts anew there. With a "seed" too, every landscape is another one.
    [[nodiscard]] virtual SaveData save() const = 0;
    virtual void restore(SaveData data) = 0;
    // What belongs to the player and not to the world: what they carry, know and wear, and where they are. A group
    // 'character' says in which scene that is, and how they can build.
    [[nodiscard]] virtual SaveData savePlayer() const = 0;
    // The same out of data that came from somewhere else.
    [[nodiscard]] virtual SaveData onlyPlayer(SaveData data) const = 0;
};

// The Project module that comes with the engine. It reloads the game whenever
// one of its files is saved. Extras, if any, are asked for each time it loads.
// While still, a scene is only shown and never played: nothing moves, and only the parts that show something work.
[[nodiscard]] std::unique_ptr<Module> makeProject(std::filesystem::path folder, std::function<GameExtras()> extras = {}, bool still = false);

} // namespace accursed
