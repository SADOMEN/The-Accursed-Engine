// Made by AI
#include "accursed/modding/scripts.hpp"

#include <algorithm>
#include <map>
#include <sstream>
#include <utility>
#include <vector>

#include "accursed/kernel/kernel.hpp"
#include "accursed/project/project.hpp"

namespace accursed {

namespace {

constexpr std::size_t mostRunning = 200; // scripts at once, so one that starts itself cannot stop the game

// The engine's own language: a command on each line. "wait 2" on a line of its own holds up all
// lines after it, "again" goes back to the first line, and "stop" ends the script. Those two also
// work after a condition, such as "if coins >= 3: stop".
class LineScript final : public Script {
public:
    LineScript(const std::string& text, const std::string& file, const Commands& commands) {
        std::istringstream all(text);
        int number = 0;
        bool waits = false;
        for (std::string line; std::getline(all, line);) {
            ++number;
            line = trimmed(line);
            if (line.empty() || line.front() == '#') continue;
            const auto [first, rest] = firstWord(line);
            const auto seconds = first == "wait" ? numberIn(rest) : std::nullopt;
            if (first == "wait" && rest.find(';') == std::string::npos && (!seconds || *seconds < 0)) throw ProjectError(file, number, "'wait' needs a number of seconds, such as 'wait 2'");
            waits = waits || seconds.value_or(0) > 0;
            std::string when;
            for (const std::string last : {"stop", "again"}) {
                if (!line.starts_with("if ") || !line.ends_with(": " + last)) continue;
                when = trimmed(line.substr(3, line.size() - 5 - last.size()));
                line = last;
            }
            if (line == "again" && !waits) throw ProjectError(file, number, "'again' needs a line such as 'wait 1' before it");
            const bool own = line == "again" || line == "stop";
            if (!seconds && (!own || !when.empty())) {
                try {
                    commands.check(own ? "if " + when + ": pause" : line);
                } catch (const std::exception& error) {
                    throw ProjectError(file, number, error.what());
                }
            }
            lines_.push_back({line, when, seconds});
        }
    }

    bool go(double seconds, Commands& commands, const Doer& doer) override {
        left_ -= seconds;
        while (left_ <= 0) {
            if (at_ >= lines_.size()) return false;
            const Line& line = lines_[at_++];
            if (!line.when.empty() && !commands.isSo(line.when, doer)) continue;
            if (line.wait) left_ = *line.wait;
            else if (line.text == "stop") return false;
            else if (line.text == "again") at_ = 0;
            else (void)commands.run(line.text, doer);
        }
        return true;
    }

private:
    struct Line {
        std::string text, when; // when is only for stop and again
        std::optional<double> wait;
    };
    std::vector<Line> lines_;
    std::size_t at_ = 0;
    double left_ = 0;
};

class ScriptsModule final : public Module, public Scripts, public GamePart {
public:
    ScriptsModule() {
        languages_[".txt"] = [](const std::string& text, const std::string& file, const Commands& commands) { return std::make_unique<LineScript>(text, file, commands); };
    }

    ModuleInfo info() const override { return {"AI_accursed-scripts", {0, 1}, {{"scripts", {1, 0}}}, {{"assets", {1, 0}}, {"commands", {1, 0}}, {"game parts", {1, 0}}}}; }

    void start(Kernel& kernel) override {
        assets_ = &kernel.get<Assets>();
        commands_ = &kernel.get<Commands>();
        parts_ = &kernel.get<GameParts>();
        parts_->add(*this);
        const auto check = [this](const std::string& rest) {
            if (!texts_.contains(rest)) throw CommandError("There is no script named '" + rest + "' in the folder scripts");
        };
        commands_->add({"run", "run <script>: does everything in scripts/<script>.txt", [this](const std::string& rest, const Doer& doer) { run(rest, doer); }, check});
        commands_->add({"end script", "end script <script>: stops one that is still running", [this](const std::string& rest, const Doer&) {
            for (auto& one : running_) one.ended = one.ended || one.name == rest;
        }, check});
        kernel.provide<Scripts>(*this);
    }
    void stop() noexcept override {
        parts_->remove(*this);
        running_.clear();
        texts_.clear();
        rules_.clear();
        project_ = nullptr;
    }

    void addLanguage(const std::string& ending, Language language) override { languages_[lowercase(ending)] = std::move(language); }

    void run(const std::string& name, const Doer& doer) override {
        const auto found = texts_.find(name);
        if (found == texts_.end()) throw CommandError("There is no script named '" + name + "'");
        if (running_.size() >= mostRunning) throw CommandError("There are too many scripts running already");
        running_.push_back({name, doer, languages_.at(found->second.ending)(found->second.text, found->second.file, *commands_)});
    }
    std::size_t running() const override { return running_.size(); }

    // ---- As a part of the game ----

    std::vector<std::string> sections() const override { return {"rule"}; }

    void load(const GameData& game) override {
        std::map<std::string, Text> texts;
        std::vector<std::string> endings;
        for (const auto& [ending, language] : languages_) endings.push_back(ending);
        for (const auto& file : assets_->list("scripts", endings)) {
            const auto path = toPath(file);
            if (!texts.emplace(toText(path.stem()), Text{readTextFile(*assets_->find(file), file), file, lowercase(toText(path.extension()))}).second) throw ProjectError("There are two scripts named '" + toText(path.stem()) + "', with another ending");
        }
        std::vector<Rule> rules;
        for (const auto& [scene, section] : game.others) {
            if (section.kind != "rule") continue;
            Fields fields(section);
            Rule rule{.scene = scene, .when = fields.text("when", ""), .commands = fields.text("do", ""), .every = fields.number("every", 0), .file = section.file, .line = section.line};
            fields.finish();
            if (rule.commands.empty()) throw ProjectError(section.file, section.line, "A rule needs 'do', with commands");
            if (rule.every < 0 || (rule.every > 0 && rule.every < 0.05)) throw ProjectError(section.file, section.line, "'every' should be at least 0.05 seconds");
            rules.push_back(std::move(rule));
        }
        texts_ = std::move(texts);
        rules_ = std::move(rules);
    }

    void check(const GameData&) override {
        for (const auto& [name, text] : texts_) (void)languages_.at(text.ending)(text.text, text.file, *commands_);
        for (const auto& rule : rules_) {
            try {
                commands_->check(rule.commands);
                if (!rule.when.empty()) commands_->check("if " + rule.when + ": pause");
            } catch (const std::exception& error) {
                throw ProjectError(rule.file, rule.line, error.what());
            }
        }
    }

    void enter(Project& project, const RunningScene& scene) override {
        project_ = &project;
        scene_ = scene.name;
        for (auto& rule : rules_) {
            rule.was = false;
            rule.left = rule.every;
        }
    }
    void leave() override {
        scene_.clear();
        for (auto& one : running_) one.ended = true;
    }

    void tick(double seconds) override {
        if (!project_ || project_->paused()) return;
        const std::string scene = scene_;
        const Doer doer{scene, project_->player(), 0};
        for (std::size_t i = 0; i < rules_.size() && scene_ == scene; ++i) {
            Rule& rule = rules_[i];
            if (!rule.scene.empty() && rule.scene != scene) continue;
            bool so = true;
            try {
                so = rule.when.empty() || commands_->isSo(rule.when, doer);
            } catch (const std::exception&) {
                so = false; // it is about something that is not there now
            }
            bool now = so && !rule.was; // once, each time that it becomes so
            rule.was = so;
            if (rule.every > 0) {
                rule.left = so ? rule.left - seconds : rule.every;
                now = rule.left <= 0;
                if (now) rule.left += rule.every;
            }
            if (now) (void)commands_->run(std::string(rule.commands), doer);
        }
        // By number, because a script can start another one.
        for (std::size_t i = 0; i < running_.size(); ++i) {
            if (running_[i].ended) continue;
            const std::shared_ptr<Script> script = running_[i].script;
            const Doer who = running_[i].doer;
            const bool goesOn = script->go(seconds, *commands_, who);
            if (!goesOn) running_[i].ended = true;
        }
        std::erase_if(running_, [](const Running& one) { return one.ended; });
    }

private:
    struct Text {
        std::string text, file, ending;
    };
    struct Rule {
        std::string scene, when, commands;
        double every = 0;
        std::string file;
        int line = 0;
        bool was = false;
        double left = 0;
    };
    struct Running {
        std::string name;
        Doer doer;
        std::shared_ptr<Script> script;
        bool ended = false;
    };

    std::map<std::string, Language> languages_;
    std::map<std::string, Text> texts_;
    std::vector<Rule> rules_;
    std::vector<Running> running_;
    std::string scene_;
    Assets* assets_ = nullptr;
    Commands* commands_ = nullptr;
    GameParts* parts_ = nullptr;
    Project* project_ = nullptr;
};

} // namespace

std::unique_ptr<Module> makeScripts() { return std::make_unique<ScriptsModule>(); }

} // namespace accursed
