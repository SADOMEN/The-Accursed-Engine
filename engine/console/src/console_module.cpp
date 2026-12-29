// Made by AI
#include "accursed/console/console.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <utility>
#include <vector>

#include "accursed/commands/commands.hpp"
#include "accursed/input/input.hpp"
#include "accursed/interface/interface.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/physics/physics.hpp"
#include "accursed/project/project.hpp"
#include "accursed/rendering/rendering.hpp"
#include "accursed/world/geometry.hpp"
#include "accursed/world/world_module.hpp"

namespace accursed {

namespace {

// ---- Numbers worth changing ----
constexpr double height = 0.45;          // of the window
constexpr double lettersPart = 0.024;    // of the height of the window
constexpr std::size_t mostLines = 500;
constexpr std::size_t mostHistory = 100;
constexpr std::size_t longestLine = 400; // that can be typed
constexpr double secondsBetweenTimes = 0.5;
constexpr const char* font = "Consolas";
constexpr Color backColor{0.05f, 0.06f, 0.08f}, textColor{0.86f, 0.88f, 0.9f}, typedColor{1, 0.84f, 0.43f};

std::string rounded(double number, int digits = 2) {
    char text[64];
    std::snprintf(text, sizeof(text), "%.*f", digits, number);
    return text;
}
std::string placeText(const Vec3& v) { return rounded(v.x) + ", " + rounded(v.y) + ", " + rounded(v.z); }

class ConsoleModule final : public Module, public Console, public GamePart {
public:
    ModuleInfo info() const override {
        return {"AI_accursed-console", {0, 1}, {{"console", {1, 0}}}, {{"platform", {1, 4}}, {"world", {1, 0}}, {"physics", {1, 0}}, {"rendering", {1, 0}}, {"input", {1, 0}}, {"commands", {1, 0}}, {"game parts", {1, 0}}, {"interface", {1, 1}}}};
    }

    void start(Kernel& kernel) override {
        kernel_ = &kernel;
        platform_ = &kernel.get<Platform>();
        world_ = &kernel.get<World>();
        physics_ = &kernel.get<Physics>();
        rendering_ = &kernel.get<Rendering>();
        input_ = &kernel.get<Input>();
        interface_ = &kernel.get<Interface>();
        commands_ = &kernel.get<Commands>();
        parts_ = &kernel.get<GameParts>();
        parts_->add(*this);
        typed_ = kernel.messages().subscribe<TextTyped>([this](const TextTyped& text) {
            if (!shown_ || opening_ || line_.size() + text.text.size() > longestLine) return;
            line_ += text.text;
            fresh_ = true;
        });
        presses_ = kernel.messages().subscribe<InputPress>([this](const InputPress& press) {
            if (press.down) this->press(press.key);
        });
        failures_ = kernel.messages().subscribe<CommandFailed>([this](const CommandFailed& failed) { write("'" + failed.text + "': " + failed.problem); });
        addCommands();
        kernel.provide<Console>(*this);
    }

    void stop() noexcept override {
        parts_->remove(*this);
        typed_.reset();
        presses_.reset();
        failures_.reset();
        shown_ = times_ = false;
        project_ = nullptr;
        painter_.reset();
    }

    // ---- The contract ----

    void open(bool shown) override {
        if (shown == shown_ || (shown && !allowed_)) return;
        shown_ = opening_ = shown;
        fresh_ = true;
        line_.clear();
        at_ = history_.size();
        back_ = 0;
        interface_->lendKeys(shown);
        input_->onlyPresses(shown || interface_->menu() != nullptr);
        if (shown && lines_.empty()) write("Type 'help' for all commands, or the name of a value to see it. Up goes back, and Tab finishes a word.");
    }
    bool isOpen() const override { return shown_; }

    void enter(const std::string& given) override {
        const std::string line = trimmed(given);
        if (line.empty()) return;
        write("> " + line);
        if (history_.empty() || history_.back() != line) history_.push_back(line);
        if (history_.size() > mostHistory) history_.erase(history_.begin());
        at_ = history_.size();
        const Doer doer = this->doer();
        // A value, unless it is a command as well.
        try {
            commands_->check(line);
        } catch (const std::exception& error) {
            if (const auto value = commands_->read(line, doer)) write(line + " = " + *value);
            else write(error.what());
            return;
        }
        (void)commands_->run(line, doer);
    }

    void write(const std::string& text) override {
        std::istringstream all(text);
        for (std::string line; std::getline(all, line);) lines_.push_back(line);
        while (lines_.size() > mostLines) lines_.pop_front();
        fresh_ = true;
    }
    const std::deque<std::string>& lines() const override { return lines_; }
    void showTimes(bool shown) override { times_ = shown; }

    // ---- As a part of the game ----

    std::vector<std::string> sections() const override { return {"console"}; }
    void load(const GameData& game) override {
        std::string key = "f1";
        bool allowed = true;
        for (const auto& [scene, section] : game.others) {
            if (section.kind != "console") continue;
            Fields fields(section);
            key = lowercase(fields.text("key", key));
            allowed = fields.yes("on", true);
            fields.finish();
            if (!isKey(key)) throw ProjectError(section.file, section.line, "There is no key named '" + key + "'");
        }
        key_ = key;
        allowed_ = allowed;
        if (!allowed_) open(false);
    }
    void enter(Project& project, const RunningScene& scene) override {
        project_ = &project;
        scene_ = scene.name;
        if (shown_) input_->onlyPresses(true);
    }
    void leave() override { scene_.clear(); }

    void tick(double seconds) override {
        opening_ = false; // the key that opened it is not typed
        frames_ += 1;
        passed_ += seconds;
        draw();
        if (passed_ < secondsBetweenTimes) return;
        rate_ = frames_ / passed_;
        frames_ = passed_ = 0;
        drawTimes();
    }

private:
    [[nodiscard]] Doer doer() const { return {scene_, project_ ? project_->player() : 0, 0}; }

    void press(const std::string& key) {
        if (key == key_) return open(!shown_);
        if (!shown_) return;
        fresh_ = true;
        if (key == "escape") open(false);
        else if (key == "enter") {
            const std::string line = std::exchange(line_, {});
            back_ = 0;
            enter(line);
        } else if (key == "backspace") {
            while (!line_.empty() && (static_cast<unsigned char>(line_.back()) & 0xC0) == 0x80) line_.pop_back();
            if (!line_.empty()) line_.pop_back();
        } else if (key == "up" && at_ > 0) line_ = history_[--at_];
        else if (key == "down" && at_ < history_.size()) line_ = ++at_ < history_.size() ? history_[at_] : "";
        else if (key == "page up" || key == "wheel up") back_ = std::min(back_ + 5, lines_.size());
        else if (key == "page down" || key == "wheel down") back_ -= std::min<std::size_t>(back_, 5);
        else if (key == "tab") finishWord();
    }

    // Everything that starts with what was typed. Only as far as they are the same.
    void finishWord() {
        const auto from = line_.rfind(';') == std::string::npos ? 0 : line_.find_first_not_of(' ', line_.rfind(';') + 1);
        if (from == std::string::npos) return;
        const std::string typed = line_.substr(from);
        std::vector<std::string> fits;
        for (const auto& [name, command] : commands_->all()) {
            if (name.starts_with(typed)) fits.push_back(name);
        }
        if (fits.empty()) return;
        std::string same = fits.front();
        for (const auto& one : fits) {
            while (!one.starts_with(same)) same.pop_back();
        }
        if (fits.size() > 1 && same == typed) {
            std::string all;
            for (const auto& one : fits) all += (all.empty() ? "" : ", ") + one;
            write(all);
        }
        line_ = line_.substr(0, from) + same + (fits.size() == 1 ? " " : "");
    }

    void addCommands() {
        commands_->add({"help", "help: shows all commands. 'help <command>' shows one", [this](const std::string& rest, const Doer&) {
            bool any = false;
            for (const auto& [name, command] : commands_->all()) {
                if (!rest.empty() && !name.starts_with(rest)) continue;
                write("  " + command.help);
                any = true;
            }
            if (!any) write("There is no command '" + rest + "'");
        }, {}});
        commands_->add({"console", "console: opens or closes this", [this](const std::string&, const Doer&) { open(!shown_); }, {}});
        commands_->add({"profile", "profile: shows or hides how long each module takes", [this](const std::string&, const Doer&) { times_ = !times_; }, {}});
        commands_->add({"modules", "modules: lists the modules that are running", [this](const std::string&, const Doer&) {
            for (const auto& one : kernel_->times()) write("  " + one.module + "   " + rounded(one.milliseconds, 3) + " ms");
        }, {}});
        commands_->add({"inspect", "inspect <object>: tells everything about one object. Without a name, it lists what is near", [this](const std::string& rest, const Doer&) {
            if (rest.empty()) listObjects();
            else inspect(rest);
        }, {}});
    }

    void listObjects() {
        const Scene* scene = world_->findScene(scene_);
        if (!project_ || !scene) return;
        const ObjectId player = project_->player();
        const Vec3 from = player != 0 && scene->has(player) ? scene->placement(player).position : Vec3{};
        std::vector<std::pair<double, std::string>> all;
        for (const auto& object : project_->objects()) {
            if (!scene->has(object.id)) continue;
            const Vec3 way = geometry::minus(scene->placement(object.id).position, from);
            all.push_back({std::sqrt(geometry::dot(way, way)), object.name});
        }
        std::sort(all.begin(), all.end());
        for (std::size_t i = 0; i < std::min<std::size_t>(all.size(), 20); ++i) write("  " + all[i].second + "   " + rounded(all[i].first, 1) + " m");
        write(std::to_string(all.size()) + " objects in " + scene_);
    }

    void inspect(const std::string& name) {
        const PlacedObject* object = project_ ? project_->find(name) : nullptr;
        if (!object) throw CommandError("There is no object named '" + name + "' here now");
        write(object->name + "   from " + object->data->file + ", line " + std::to_string(object->data->line));
        write("  position = " + placeText(world_->findScene(scene_)->placement(object->id).position));
        if (object->data->body) {
            const Body& body = physics_->body(scene_, object->id);
            write("  size = " + placeText(body.size) + "   speed = " + placeText(body.velocity) + (physics_->onGround(scene_, object->id) ? "   on the ground" : ""));
        }
        if (object->data->player) write("  a player");
        if (object->data->npc) write("  an NPC" + (object->data->mind.empty() ? std::string() : " with the mind " + object->data->mind));
        if (!object->data->touched.text.empty()) write("  when touched = " + object->data->touched.text);
        if (!object->data->used.text.empty()) write("  when used = " + object->data->used.text);
        for (const auto& setting : object->data->others) write("  " + setting.key + " = " + setting.value);
    }

    // ---- Drawing ----

    Painter& painter() {
        if (!painter_) painter_ = interface_->painters().make("letters");
        return *painter_;
    }

    void draw() {
        const WindowSize window = platform_->windowSize();
        if (!shown_ || window.width <= 0 || window.height <= 0) {
            if (std::exchange(drawn_, false)) rendering_->setPicture("d console", nullptr, 0, 0);
            return;
        }
        if (!std::exchange(fresh_, false) && drawn_ && size_ == std::pair{window.width, window.height}) return;
        size_ = {window.width, window.height};
        drawn_ = true;
        const int letters = std::max(static_cast<int>(window.height * lettersPart), 13), row = letters * 4 / 3, edge = letters / 2;
        const int tall = std::max(static_cast<int>(window.height * height), 4 * row);
        std::vector<Paint> all{{.kind = Paint::Kind::box, .width = window.width, .height = tall, .color = backColor, .solid = 0.93}};
        int bottom = tall - edge - row;
        all.push_back({.kind = Paint::Kind::text, .left = edge, .top = bottom, .width = window.width - 2 * edge, .height = row, .color = typedColor, .text = "> " + line_ + "_", .size = letters});
        for (std::size_t i = lines_.size() - std::min(back_, lines_.size()); i > 0 && bottom > edge; --i) {
            const std::string& text = lines_[i - 1];
            if (text.empty()) continue;
            const int high = std::max(painter().measure(text, font, letters, window.width - 2 * edge).second, row);
            bottom -= high;
            if (bottom < 0) break;
            all.push_back({.kind = Paint::Kind::text, .left = edge, .top = bottom, .width = window.width - 2 * edge, .height = high, .color = textColor, .text = text, .size = letters, .wraps = true});
        }
        rendering_->setPicture("d console", std::make_shared<const Image>(painter().paint(window.width, tall, all, font)), 0, 0);
    }

    // The slowest modules, and how many pictures there are in a second.
    void drawTimes() {
        const WindowSize window = platform_->windowSize();
        if (!times_ || window.width <= 0 || window.height <= 0) {
            if (std::exchange(timesDrawn_, false)) rendering_->setPicture("d times", nullptr, 0, 0);
            return;
        }
        timesDrawn_ = true;
        auto times = kernel_->times();
        std::sort(times.begin(), times.end(), [](const ModuleTime& a, const ModuleTime& b) { return a.milliseconds > b.milliseconds; });
        const int letters = std::max(static_cast<int>(window.height * lettersPart), 13), row = letters * 4 / 3, edge = letters / 2;
        const std::size_t count = std::min<std::size_t>(times.size(), 10);
        const int wide = letters * 19, tall = static_cast<int>(count + 1) * row + 2 * edge;
        std::vector<Paint> all{{.kind = Paint::Kind::box, .width = wide, .height = tall, .color = backColor, .solid = 0.8}};
        all.push_back({.kind = Paint::Kind::text, .left = edge, .top = edge, .width = wide - 2 * edge, .height = row, .color = typedColor, .text = rounded(rate_, 0) + " pictures per second", .size = letters});
        for (std::size_t i = 0; i < count; ++i) {
            const int top = edge + static_cast<int>(i + 1) * row;
            all.push_back({.kind = Paint::Kind::text, .left = edge, .top = top, .width = letters * 5, .height = row, .color = textColor, .text = rounded(times[i].milliseconds) + " ms", .size = letters});
            all.push_back({.kind = Paint::Kind::text, .left = edge + letters * 5, .top = top, .width = wide - letters * 5 - 2 * edge, .height = row, .color = textColor, .text = times[i].module, .size = letters});
        }
        rendering_->setPicture("d times", std::make_shared<const Image>(painter().paint(wide, tall, all, font)), window.width - wide, 0);
    }

    bool shown_ = false, opening_ = false, allowed_ = true, times_ = false;
    bool fresh_ = false, drawn_ = false, timesDrawn_ = false;
    std::string key_ = "f1", line_, scene_;
    std::deque<std::string> lines_;
    std::vector<std::string> history_;
    std::size_t at_ = 0, back_ = 0; // in the history, and how many lines up
    std::pair<int, int> size_;
    double frames_ = 0, passed_ = 0, rate_ = 0;
    std::unique_ptr<Painter> painter_;

    Kernel* kernel_ = nullptr;
    Platform* platform_ = nullptr;
    World* world_ = nullptr;
    Physics* physics_ = nullptr;
    Rendering* rendering_ = nullptr;
    Input* input_ = nullptr;
    Interface* interface_ = nullptr;
    Commands* commands_ = nullptr;
    GameParts* parts_ = nullptr;
    Project* project_ = nullptr;
    Subscription typed_, presses_, failures_;
};

} // namespace

std::unique_ptr<Module> makeConsole() { return std::make_unique<ConsoleModule>(); }

} // namespace accursed
