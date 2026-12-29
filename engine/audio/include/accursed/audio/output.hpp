// Made by AI
#pragma once

#include <cstdint>
#include <memory>

#include "accursed/audio/sound_clip.hpp"

namespace accursed {

using PlayId = std::uint64_t; // one time that a sound plays

// Makes sounds that can really be heard. Swap this to support another sound system.
class AudioOutput {
public:
    virtual ~AudioOutput() = default;
    // Starts somewhere in the clip. It has no loudness until place is called.
    virtual void play(PlayId id, std::shared_ptr<const SoundClip> clip, bool loops, double fromSeconds) = 0;
    // loudness is from 0 to 1, and side from -1 for left to 1 for right.
    virtual void place(PlayId id, double loudness, double side) = 0;
    virtual void stop(PlayId id) = 0;
};

// The speakers or headphones: windows_speakers.cpp or linux_speakers.cpp.
[[nodiscard]] std::unique_ptr<AudioOutput> makeSpeakers();

} // namespace accursed
