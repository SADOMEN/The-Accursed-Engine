// Made by AI
#include "accursed/project/game_part.hpp"

#include <algorithm>

#include "accursed/kernel/kernel.hpp"

namespace accursed {

namespace {

class GamePartsModule final : public Module, public GameParts {
public:
    ModuleInfo info() const override { return {"AI_accursed-game-parts", {0, 1}, {{"game parts", {1, 2}}}, {}}; }
    void start(Kernel& kernel) override { kernel.provide<GameParts>(*this); }
    void stop() noexcept override { parts_.clear(); }

    void add(GamePart& part) override { parts_.push_back(&part); }
    void remove(GamePart& part) override { std::erase(parts_, &part); }
    const std::vector<GamePart*>& all() const override { return parts_; }

private:
    std::vector<GamePart*> parts_;
};

} // namespace

std::unique_ptr<Module> makeGameParts() { return std::make_unique<GamePartsModule>(); }

Section othersOf(const ObjectData& object) { return {"object", object.name, object.file, object.line, object.others}; }
Section othersOf(const SceneData& scene) { return {"", scene.name, scene.file, 1, scene.others}; }

std::string writeSave(const SaveData& data) {
    // Values may hold anything, so ends of lines are written as \n.
    const auto oneLine = [](const std::string& text) {
        std::string safe;
        for (const char c : text) safe += c == '\\' ? "\\\\" : c == '\n' ? "\\n" : c == '\r' ? "" : std::string(1, c);
        return safe;
    };
    std::string text;
    for (const auto& [group, values] : data) {
        text += (text.empty() ? "[" : "\n[") + group + "]\n";
        for (const auto& [name, value] : values) text += oneLine(name) + " = \"" + oneLine(value) + "\"\n";
    }
    return text;
}

SaveData readSave(const std::string& text, const std::string& name) {
    SaveData data;
    std::string group;
    int number = 0;
    for (std::size_t from = 0; from < text.size();) {
        ++number;
        const auto end = std::min(text.find('\n', from), text.size());
        std::string line = text.substr(from, end - from);
        from = end + 1;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (line.empty() || line.front() == '#') continue;
        if (line.front() == '[' && line.back() == ']') {
            group = line.substr(1, line.size() - 2);
            (void)data[group];
            continue;
        }
        const auto equals = line.find(" = \"");
        if (group.empty() || equals == std::string::npos || line.size() < equals + 5 || line.back() != '"') throw ProjectError(name, number, "This saved game is damaged");
        const auto plain = [](const std::string& safe) {
            std::string result;
            for (std::size_t i = 0; i < safe.size(); ++i) {
                if (safe[i] != '\\' || i + 1 == safe.size()) result += safe[i];
                else result += safe[++i] == 'n' ? '\n' : safe[i];
            }
            return result;
        };
        data[group][plain(line.substr(0, equals))] = plain(line.substr(equals + 4, line.size() - equals - 5));
    }
    return data;
}

} // namespace accursed
