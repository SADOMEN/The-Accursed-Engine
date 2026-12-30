// Made by AI
#include <chrono>
#include <string>

#include "accursed/commands/commands.hpp"
#include "accursed/interface/interface.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/log/log.hpp"
#include "accursed/network/network.hpp"
#include "accursed/platform/platform.hpp"
#include "accursed/project/project.hpp"
#include "accursed/saves/saves.hpp"
#include "accursed/work/work.hpp"

namespace accursed {

namespace {

// ---- Numbers worth changing ----
constexpr double slowAfter = 0.5;     // seconds for one frame
constexpr double slowAgainAfter = 10; // seconds before the next line about that
constexpr double lookEvery = 0.25;    // seconds

class LogModule final : public Module {
public:
    ModuleInfo info() const override {
        return {"AI_accursed-log", {0, 1}, {{"log", {1, 0}}}, {{"platform", {1, 0}}, {"commands", {1, 0}}, {"interface", {1, 0}}, {"saves", {1, 0}}, {"network", {1, 0}}, {"work", {1, 0}}}};
    }

    void start(Kernel& kernel) override {
        kernel_ = &kernel;
        platform_ = &kernel.get<Platform>();
        interface_ = &kernel.get<Interface>();
        network_ = &kernel.get<Network>();
        setLogWindow(platform_->nativeWindow());
        listen<SceneEntered>([this](const SceneEntered& now) {
            const Project* project = kernel_->find<Project>();
            std::string seed;
            if (project) {
                const SaveData all = project->save();
                if (const auto game = all.find("game"); game != all.end() && game->second.contains("seed")) seed = ", seed " + game->second.at("seed");
            }
            logLine("scene", now.scene + seed);
        });
        listen<GameSaved>([](const GameSaved& now) { logLine("saved", now.name); });
        listen<GameOpened>([](const GameOpened& now) { logLine("opened", now.name); });
        listen<SaveFailed>([](const SaveFailed& now) { logLine("problem", "'" + now.name + "' could not be saved: " + now.problem); });
        listen<CommandFailed>([](const CommandFailed& now) { logLine("problem", "'" + now.text + "': " + now.problem); });
        listen<WorkFailed>([](const WorkFailed& now) { logLine("problem", "In the background: " + now.problem); });
        listen<ChatSaid>([](const ChatSaid& now) { logLine("chat", now.name + ": " + now.text); });
        listen<NetworkChanged>([this](const NetworkChanged& now) {
            const char* role = now.role == NetworkRole::host ? "host" : now.role == NetworkRole::guest ? "guest" : now.role == NetworkRole::joining ? "joining" : "alone";
            const std::string text = std::string(role) + (now.role == NetworkRole::alone || now.role == NetworkRole::joining ? "" : ", " + std::to_string(network_->players().size()) + " players");
            if (text != role_) logLine("network", role_ = text);
        });
        kernel.get<Commands>().add({"log", "log <text>: writes a line in the log file. Without a text it says which file that is", [this](const std::string& rest, const Doer&) {
            if (!rest.empty()) return logLine("game", rest);
            const auto file = logFile();
            interface_->say(file.empty() ? "There is no log now" : "The log is " + file.filename().string() + " in the folder " + file.parent_path().filename().string());
        }, {}});
        std::string all;
        for (const auto& name : kernel.startOrder()) all += (all.empty() ? "" : ", ") + name;
        logLine("modules", all);
    }

    void stop() noexcept override {
        subscriptions_.clear();
        setLogWindow(nullptr);
        kernel_ = nullptr;
        begun_ = looked_ = focused_ = false;
        size_ = {};
        menu_.clear();
        problem_.clear();
        role_.clear();
        untilLook_ = 0;
    }

    void update(double seconds) override {
        const auto now = std::chrono::steady_clock::now();
        const double took = begun_ ? std::chrono::duration<double>(now - before_).count() : 0;
        before_ = now;
        logBeat();
        sinceSlow_ += took;
        if (took > slowAfter && sinceSlow_ > slowAgainAfter) {
            sinceSlow_ = 0;
            logLine("slow", "One frame took " + std::to_string(static_cast<int>(took * 1000)) + " ms");
        }
        if (!begun_ && !lastBadLog().empty()) interface_->say("Last time this did not end well. What happened is in the folder logs, next to the program");
        begun_ = true;
        if ((untilLook_ -= seconds) > 0) return;
        untilLook_ = lookEvery;
        look();
    }

private:
    template <typename Message, typename Handler>
    void listen(Handler handler) {
        subscriptions_.push_back(kernel_->messages().template subscribe<Message>(handler));
    }

    // What nobody sends messages about.
    void look() {
        if (const bool focused = platform_->focused(); focused != focused_ || !looked_) logLine("window", (focused_ = focused) ? "in front" : "another window is in front");
        const WindowSize size = platform_->windowSize();
        if (size.width != size_.width || size.height != size_.height) {
            logLine("window", size.width == 0 ? "minimised" : std::to_string(size.width) + " x " + std::to_string(size.height));
            size_ = size;
        }
        const MenuData* open = interface_->menu();
        const std::string menu = open ? (open->title.empty() ? "without a title" : open->title) : "";
        if (menu != menu_) logLine("menu", menu.empty() ? "closed" : menu);
        menu_ = menu;
        if (const Project* project = kernel_->find<Project>(); project && project->problem() != problem_) {
            problem_ = project->problem();
            logLine(problem_.empty() ? "files" : "problem", problem_.empty() ? "The game's files are fine again" : problem_);
        }
        looked_ = true;
    }

    Kernel* kernel_ = nullptr;
    Platform* platform_ = nullptr;
    Interface* interface_ = nullptr;
    Network* network_ = nullptr;
    std::vector<Subscription> subscriptions_;
    std::chrono::steady_clock::time_point before_;
    double sinceSlow_ = slowAgainAfter, untilLook_ = 0;
    bool begun_ = false, looked_ = false, focused_ = false;
    WindowSize size_;
    std::string menu_, problem_, role_;
};

} // namespace

std::unique_ptr<Module> makeLog() { return std::make_unique<LogModule>(); }

} // namespace accursed
