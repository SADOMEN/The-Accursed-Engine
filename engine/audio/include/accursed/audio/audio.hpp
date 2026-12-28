// Made by AI
#pragma once

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "accursed/audio/output.hpp"
#include "accursed/kernel/module.hpp"
#include "accursed/kernel/part_shelf.hpp"
#include "accursed/world/scene.hpp"

namespace accursed {

// Something that can be heard. It works the same without a clip, only silently,
// so a game can be made and tested before it has any sound files.
struct Sound {
    static constexpr double mostVolume = 200;
    std::string name;
    std::string caption;  // what captions say, or empty for the name
    double volume = 16;   // how many meters away it can be heard
    double seconds = 1.5; // how long it lasts while it has no clip
    std::shared_ptr<const SoundClip> clip;
    std::string group = "sounds"; // for turning some of them up or down together, such as music
    double loudness = 1;          // from 0 to 1, for a file that is too loud
    bool everywhere = false;      // just as loud however far away it is

    [[nodiscard]] double length() const { return clip ? clip->seconds() : seconds; }
    [[nodiscard]] const std::string& text() const { return caption.empty() ? name : caption; }
};

// Who hears the sounds. right has length 1.
struct Listener {
    std::string scene;
    Vec3 position;
    Vec3 right{1, 0, 0};
};

// A sound that is playing now in the listener's scene, also when it is too far away to be heard.
struct HeardSound {
    PlayId id = 0;
    std::string sound;
    ObjectId object = 0; // what it comes from, or 0 for a place
    Vec3 position;
    double distance = 0; // meters from the listener
    double loudness = 0; // from 0 at the edge of its volume, and beyond it, to 1 right at the source
    double side = 0;     // -1 is left and 1 is right
};

// How loud a sound is from 0 to 1. It fades evenly, until nothing is left where its volume ends.
[[nodiscard]] double loudnessAt(double distance, double volume);

// The "audio" contract.
class Audio {
public:
    virtual ~Audio() = default;

    // Every sound there is, in place of the ones before. Sounds that are no longer there stop.
    virtual void setSounds(const std::vector<Sound>& sounds) = 0;
    [[nodiscard]] virtual const std::map<std::string, Sound>& sounds() const = 0;
    // Changes how many meters away a sound can be heard, also while it plays.
    virtual void setVolume(const std::string& sound, double meters) = 0;

    // Plays a sound that follows an object. One that loops goes on until it is stopped or the object is gone.
    virtual PlayId play(const std::string& sound, const std::string& scene, ObjectId object, bool loops = false) = 0;
    virtual PlayId playAt(const std::string& sound, const std::string& scene, Vec3 position, bool loops = false) = 0;
    // Comes from nowhere, and goes on in every scene, such as music.
    virtual PlayId playEverywhere(const std::string& sound, bool loops = false) = 0;
    // For one that is playing, from 0 to 1, such as to let it fade away. Nothing happens when it is over.
    virtual void setPlayLoudness(PlayId id, double loudness) = 0;
    virtual void stop(PlayId id) = 0;

    virtual void setListener(const Listener& listener) = 0;
    [[nodiscard]] virtual const std::vector<HeardSound>& heard() const = 0;

    // How loud everything is, from 0 to 1. This does not change how far away sounds can be heard.
    virtual void setLoudness(double loudness) = 0;
    // The same for one group. Each starts at 1.
    virtual void setGroupLoudness(const std::string& group, double loudness) = 0;
    [[nodiscard]] virtual double groupLoudness(const std::string& group) const = 0;

    // Mods add their own ways to make sound here. "speakers" and "silent" are there already.
    [[nodiscard]] virtual PartShelf<AudioOutput>& outputs() = 0;
};

// The Audio module that comes with the engine. The output starts with the first sound that has a clip.
[[nodiscard]] std::unique_ptr<Module> makeAudio(std::string output = "speakers");

} // namespace accursed
