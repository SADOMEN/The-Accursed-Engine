// Made by AI
#pragma once

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "accursed/kernel/module.hpp"
#include "accursed/world/scene.hpp"

namespace accursed {

class CommandError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// Who does a command, and what it is about. Any of these can be empty.
struct Doer {
    std::string scene;
    ObjectId player = 0;
    ObjectId object = 0; // such as the thing that was touched
    std::optional<Vec3> at = {}; // where it happens, when that is not at the object or the player
};

// Something a game's text files can ask for, such as "go to cave".
struct Command {
    std::string name; // in small letters, such as "go to"
    std::string help; // one line for people, such as "go to <scene>: starts another scene"
    // rest is what comes after the name.
    std::function<void(const std::string& rest, const Doer& doer)> run;
    // Finds mistakes before the game runs, by throwing. Can be left out.
    std::function<void(const std::string& rest)> check = {};
};

// Sent when a command could not be done while the game runs. The game goes on.
struct CommandFailed {
    std::string text, problem;
};
// Sent for each command that is done, for tools.
struct CommandDone {
    std::string text;
};

// The "commands" contract: short lines of text that make something happen. They are used by
// touched objects, buttons, conversations, scripts and the console, so one new command works in all.
//
//   add 1 coins; disappear           one after the other
//   if coins >= 3: go to cave        the rest of the line only happens when this is so
//   wait 2; disappear                the rest of the line happens 2 seconds later
class Commands {
public:
    virtual ~Commands() = default;

    // Adds a command. A second one with the same name takes its place, so a mod can change it.
    virtual void add(Command command) = 0;
    [[nodiscard]] virtual const std::map<std::string, Command>& all() const = 0;

    // Throws CommandError when something is wrong with a line.
    virtual void check(const std::string& line) const = 0;
    // Does a line now. Mistakes are sent as CommandFailed, and false comes back.
    virtual bool run(const std::string& line, const Doer& doer) = 0;
    // Forgets what still waits in a scene, or in all of them when it is empty.
    virtual void forget(const std::string& scene) = 0;

    // Tells what a word such as "coins" stands for, or nothing when it does not know it.
    using Reader = std::function<std::optional<std::string>(const std::string& name, const Doer& doer)>;
    virtual void addReader(Reader reader) = 0;
    [[nodiscard]] virtual std::optional<std::string> read(const std::string& name, const Doer& doer) const = 0;

    // Whether something such as "coins >= 3 and key = 1" is so. Throws for one it cannot understand.
    [[nodiscard]] virtual bool isSo(const std::string& condition, const Doer& doer) const = 0;
    // Puts values in a text: "Coins: {coins}".
    [[nodiscard]] virtual std::string fill(const std::string& text, const Doer& doer) const = 0;
};

[[nodiscard]] std::unique_ptr<Module> makeCommands();

// ---- For writing commands ----
[[nodiscard]] std::string trimmed(const std::string& text);
[[nodiscard]] std::optional<double> numberIn(const std::string& text); // the whole text has to be a number
[[nodiscard]] std::string textOf(double number);                       // 3 instead of 3.000000
// The first word, and what comes after it.
[[nodiscard]] std::pair<std::string, std::string> firstWord(const std::string& text);

} // namespace accursed
