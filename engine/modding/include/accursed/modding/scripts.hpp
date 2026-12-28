// Made by AI
#pragma once

// Longer lists of commands in the folder scripts, and rules that start them.

#include <functional>
#include <memory>
#include <string>

#include "accursed/commands/commands.hpp"
#include "accursed/kernel/module.hpp"

namespace accursed {

// One script that is running.
class Script {
public:
    virtual ~Script() = default;
    // Goes on until it has to wait. Returns false when it is finished.
    virtual bool go(double seconds, Commands& commands, const Doer& doer) = 0;
};

// The "scripts" contract. Games use it with the command "run" and with [rule].
// A script can do nothing but commands, so it cannot harm the computer it runs on.
class Scripts {
public:
    virtual ~Scripts() = default;

    // How to read scripts whose file has another ending, such as ".lua". It is called once when the
    // game loads, to find mistakes, and then each time that a script starts. Throw for a mistake.
    using Language = std::function<std::unique_ptr<Script>(const std::string& text, const std::string& file, const Commands& commands)>;
    virtual void addLanguage(const std::string& ending, Language language) = 0;

    // Starts one by the name of its file, without the ending.
    virtual void run(const std::string& script, const Doer& doer) = 0;
    [[nodiscard]] virtual std::size_t running() const = 0;
};

[[nodiscard]] std::unique_ptr<Module> makeScripts();

} // namespace accursed
