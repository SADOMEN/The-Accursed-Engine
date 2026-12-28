// Made by AI
// Reads .wav files. To support another kind of file, turn it into a SoundClip like this.

#include <algorithm>
#include <cmath>
#include <cstring>

#include "accursed/audio/sound_clip.hpp"

namespace accursed {

namespace {

// Numbers in these files begin with their smallest byte.
std::uint32_t whole(const std::string& bytes, std::size_t at, std::size_t size) {
    if (at + size > bytes.size()) throw AudioError("This .wav file stops too early");
    std::uint32_t value = 0;
    for (std::size_t i = 0; i < size; ++i) value |= static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[at + i])) << (8 * i);
    return value;
}

// From -1 to 1.
double sampleAt(const std::string& bytes, std::size_t at, std::size_t size, bool isFloat) {
    const std::uint32_t value = whole(bytes, at, size);
    if (isFloat) {
        float number = 0;
        std::memcpy(&number, &value, sizeof(number));
        return std::isfinite(number) ? number : 0;
    }
    if (size == 1) return (static_cast<double>(value) - 128) / 128;
    const auto high = static_cast<std::int32_t>(value << (32 - 8 * size)); // so the first bit is the sign
    return high / 2147483648.0;
}

} // namespace

SoundClip readWav(const std::string& bytes) {
    if (bytes.size() < 12 || bytes.compare(0, 4, "RIFF") != 0 || bytes.compare(8, 4, "WAVE") != 0) throw AudioError("This is not a .wav file");
    std::uint32_t kind = 0, channels = 0, rate = 0, bits = 0;
    for (std::size_t at = 12; at + 8 <= bytes.size();) {
        const std::string name = bytes.substr(at, 4);
        const std::size_t size = whole(bytes, at + 4, 4), start = at + 8;
        if (name == "fmt ") {
            kind = whole(bytes, start, 2);
            channels = whole(bytes, start + 2, 2);
            rate = whole(bytes, start + 4, 4);
            bits = whole(bytes, start + 14, 2);
            if (kind == 0xFFFE && size >= 26) kind = whole(bytes, start + 24, 2); // the real kind comes later
        } else if (name == "data") {
            const bool isFloat = kind == 3 && bits == 32, isWhole = kind == 1 && (bits == 8 || bits == 16 || bits == 24 || bits == 32);
            if ((!isFloat && !isWhole) || channels == 0 || channels > 32 || rate < 1000 || rate > 200000) {
                throw AudioError("This kind of .wav file is not supported. Save it as 16-bit PCM");
            }
            const std::size_t each = bits / 8, frame = each * channels;
            const std::size_t count = std::min(size, bytes.size() - start) / frame;
            if (count == 0) throw AudioError("This .wav file has no sound in it");
            SoundClip clip{static_cast<int>(rate), {}};
            clip.samples.reserve(count);
            for (std::size_t i = 0; i < count; ++i) {
                double sum = 0;
                for (std::size_t c = 0; c < channels; ++c) sum += sampleAt(bytes, start + i * frame + c * each, each, isFloat);
                clip.samples.push_back(static_cast<std::int16_t>(std::lround(std::clamp(sum / channels, -1.0, 1.0) * 32767)));
            }
            return clip;
        }
        at = start + size + size % 2; // parts begin at even places
    }
    throw AudioError("This .wav file has no sound in it");
}

} // namespace accursed
