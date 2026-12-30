// Made by AI
#pragma once

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "accursed/blocks/blocks.hpp"
#include "accursed/building/building.hpp"
#include "accursed/kernel/module.hpp"
#include "accursed/world/scene.hpp"

namespace accursed {

// Somebody who lives in a village. The same world always has the same people.
struct Person {
    std::string id;     // where they live and their number there, such as "200 -400 3"
    std::string first, family;
    bool woman = false;
    int age = 30;       // years
    std::string looks;  // see Looks::chosen
    std::string job, personality; // names of a [job] and a [personality], or empty
    std::vector<std::string> traits;
    BlockPlace home;    // their bed, or the middle of the village

    // What can change.
    double mood = 0;    // from -100 to 100
    std::string order;  // empty, "stay" or "follow"
    double hired = 0;    // seconds that they still work for that player
    std::string follows; // the name of the player, when that is the order. Empty is the one who owns the world
};

// A place where people live together.
struct Village {
    std::string id;     // such as "200 -400", the place of its middle
    Settlement of;
    std::vector<Person> people;
};

// The "people" contract: villages have people with names, faces, jobs, personalities and moods, who can be talked to
// and given things, and who like each player more or less. Games use [people], [job], [personality], [trait], [mood]
// and [way], and the command "meet".
class People {
public:
    virtual ~People() = default;

    // Who an object is, or nothing when it is not one of them.
    [[nodiscard]] virtual std::optional<Person> who(ObjectId object) const = 0;
    // Everybody who is there now, with their objects.
    [[nodiscard]] virtual std::vector<std::pair<ObjectId, Person>> here() const = 0;

    // How much somebody likes the player of this computer, from -100 to 200.
    [[nodiscard]] virtual double hearts(const std::string& person) const = 0;
    virtual void addHearts(const std::string& person, double by) = 0;

    // The same for a player of a shared game, by name. The one who owns the world has none. Only the host knows it of everybody.
    [[nodiscard]] virtual double heartsFor(const std::string& person, const std::string& player) const = 0;

    // The nearest village with its middle within so many blocks along x or z.
    [[nodiscard]] virtual std::optional<Village> villageAt(const Vec3& place, double within) = 0;
    // One more of the people, who comes from elsewhere and sleeps at this place. The same number is always the same
    // person. Whoever asks for it has to do so again when the game is loaded, and on each computer.
    // With a [job], they have that one.
    virtual void settleIn(const std::string& village, int number, const BlockPlace& bed, const std::string& job = "") = 0;
    // That person goes away again, on each computer that asks for it.
    virtual void moveOut(const std::string& village, int number) = 0;
    [[nodiscard]] virtual bool isJob(const std::string& name) const = 0;
    // Changes the mood of everybody there.
    virtual void cheer(const std::string& village, double by) = 0;

    // Opens the menu for talking.
    virtual void meet(ObjectId object) = 0;
    // One [way] of talking, a gift, or asking for "follow", "stay", or nothing to go on as usual. What they say
    // back is in answer(). A guest gets it a moment later, because the host decides.
    virtual void talk(ObjectId object, const std::string& way) = 0;
    virtual void give(ObjectId object, const std::string& item) = 0;
    virtual void ask(ObjectId object, const std::string& order) = 0;
    [[nodiscard]] virtual const std::string& answer() const = 0;
};

[[nodiscard]] std::unique_ptr<Module> makePeople();

} // namespace accursed
