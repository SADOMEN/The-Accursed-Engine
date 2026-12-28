// Made by AI
#pragma once

#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace accursed {

class AudioError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// A sound that was loaded, in one channel. Where it comes from decides how
// much of it each speaker plays.
struct SoundClip {
    int rate = 44100; // samples per second
    std::vector<std::int16_t> samples;
    [[nodiscard]] double seconds() const { return static_cast<double>(samples.size()) / rate; }
};

// Reads everything in a .wav file. Sounds with more channels become one.
[[nodiscard]] SoundClip readWav(const std::string& bytes);

} // namespace accursed
