// Made by AI
#pragma once

#include <memory>
#include <string>

#include "accursed/kernel/module.hpp"

namespace accursed {

// The "music" contract: one piece of music at a time, that slowly takes the place of the one
// before. Scenes use the setting 'music', and commands 'music <sound>' and 'stop music'.
class Music {
public:
    virtual ~Music() = default;
    // The name of a [sound]. Empty is silence. Nothing happens when it is playing already.
    virtual void play(const std::string& sound, double fadeSeconds = 1.5) = 0;
    [[nodiscard]] virtual const std::string& playing() const = 0;
};

[[nodiscard]] std::unique_ptr<Module> makeMusic();

} // namespace accursed
