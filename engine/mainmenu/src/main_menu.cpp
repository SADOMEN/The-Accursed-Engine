// Made by AI
#include "accursed/mainmenu/main_menu.hpp"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <random>
#include <utility>
#include <vector>

#include "accursed/commands/commands.hpp"
#include "accursed/controls/controls.hpp"
#include "accursed/input/input.hpp"
#include "accursed/interface/interface.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/network/network.hpp"
#include "accursed/project/project.hpp"
#include "accursed/saves/saves.hpp"

namespace accursed {

namespace {

constexpr const char* menuName = "main menu";
constexpr const char* storyName = "game";  // the one saved game of a game without worlds
constexpr std::size_t longestName = 32;    // of a world
constexpr int mostChoices = 20;            // of a [world choice]
constexpr std::uint32_t mostSeed = 1000000000;

// Only what can be in the name of a saved game.
std::string cleaned(const std::string& text) {
    std::string name;
    for (const char c : text) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ' || c == '-' || c == '_') name += c;
    }
    return name;
}

// A number is used as it is. Words always give the same number.
std::uint32_t seedOf(const std::string& given) {
    const std::string text = trimmed(given);
    if (text.empty()) return std::random_device{}() % mostSeed;
    if (const auto number = numberIn(text); number && *number >= 0 && *number < mostSeed) return static_cast<std::uint32_t>(*number);
    std::uint32_t mixed = 2166136261u;
    for (const char c : text) mixed = (mixed ^ static_cast<unsigned char>(c)) * 16777619u;
    return mixed % mostSeed;
}

struct WorldType {
    std::string name, title, scene;
};
struct WorldChoice {
    std::string name, title;
    std::vector<std::pair<std::string, std::string>> choices; // the text, and the commands to do
    std::size_t usual = 0;
};
struct MenuKind {
    bool there = false;
    std::string title, text, picture, scene;
    bool worlds = true; // or only one saved game
    bool together = false; // whether there is a [network]
    bool seeds = true;  // whether each world is another one
    std::vector<WorldType> types;
    std::vector<WorldChoice> choices;
};

class MainMenuModule final : public Module, public MainMenu, public GamePart {
public:
    ModuleInfo info() const override {
        return {"AI_accursed-main-menu", {0, 1}, {{"main menu", {1, 0}}},
                {{"interface", {1, 2}}, {"saves", {1, 1}}, {"controls", {1, 1}}, {"commands", {1, 0}}, {"assets", {1, 0}}, {"game parts", {1, 0}}}};
    }

    void start(Kernel& kernel) override {
        messages_ = &kernel.messages();
        interface_ = &kernel.get<Interface>();
        saves_ = &kernel.get<Saves>();
        controls_ = &kernel.get<ControlsMenu>();
        commands_ = &kernel.get<Commands>();
        assets_ = &kernel.get<Assets>();
        parts_ = &kernel.get<GameParts>();
        parts_->add(*this);
        commands_->add({menuName, "main menu: saves the world and goes to the main menu", [this](const std::string&, const Doer&) { open(); }, {}});
        commands_->addReader([this](const std::string& name, const Doer&) -> std::optional<std::string> {
            if (name == "world") return world_.empty() ? "none" : world_;
            if (!name.starts_with("choice ")) return std::nullopt;
            const auto found = chosen_.find(name.substr(7));
            return found == chosen_.end() ? std::nullopt : std::optional(found->second);
        });
        opened_ = messages_->subscribe<GameOpened>([this](const GameOpened& game) {
            if (kind_.there) use(game.name);
        });
        joins_ = messages_->subscribe<NetworkChanged>([this](const NetworkChanged& change) {
            if (change.role == NetworkRole::joining) saveWorld(); // the world of the host takes its place
        });
        ends_ = messages_->subscribe<GameEnds>([this](const GameEnds&) { saveWorld(); });
        kernel.provide<MainMenu>(*this);
    }

    void stop() noexcept override {
        parts_->remove(*this);
        opened_.reset();
        ends_.reset();
        joins_.reset();
        kind_ = {};
        world_.clear();
        chosen_.clear();
        begins_.reset();
        project_ = nullptr;
        atMenu_ = shown_ = expected_ = started_ = false;
    }

    // ---- The contract ----

    void open() override {
        if (!kind_.there) throw CommandError("This game has no [main menu]");
        if (!project_ || atMenu_) return;
        saveWorld();
        use("");
        saves_->holdAutosaves(true);
        atMenu_ = true;
        shown_ = false;
        begins_.reset();
        chosen_.clear();
        startIn(kind_.scene, std::nullopt);
    }
    bool isOpen() const override { return atMenu_; }
    const std::string& world() const override { return world_; }

    void make(const NewWorld& wanted) override {
        if (!kind_.there || !project_) throw CommandError("This game has no [main menu]");
        const auto type = std::find_if(kind_.types.begin(), kind_.types.end(), [&](const WorldType& one) { return one.name == wanted.type; });
        const WorldType& used = type == kind_.types.end() ? kind_.types.front() : *type;
        begins_.emplace();
        chosen_.clear();
        for (const auto& choice : kind_.choices) {
            const auto given = wanted.choices.find(choice.name);
            auto found = given == wanted.choices.end() ? choice.choices.end() : std::find_if(choice.choices.begin(), choice.choices.end(), [&](const auto& one) { return one.first == given->second; });
            if (found == choice.choices.end()) found = choice.choices.begin() + static_cast<std::ptrdiff_t>(choice.usual);
            chosen_[choice.name] = found->first;
            if (!found->second.empty()) begins_->push_back(found->second);
        }
        use(kind_.worlds ? freeName(wanted.name) : storyName);
        leaveMenu();
        startIn(used.scene, kind_.seeds && hasLandscape(used.scene) ? std::optional(seedOf(wanted.seed)) : std::nullopt);
    }

    void play(const std::string& world) override {
        saves_->open(world); // also tells that it was opened
        begins_.reset();
        expected_ = true;
        leaveMenu();
    }

    // ---- As a part of the game ----

    std::vector<std::string> sections() const override { return {"main", "world"}; }

    void load(const GameData& game) override {
        MenuKind kind{.title = game.title, .scene = game.start};
        const auto needsScene = [&](const Section& section, const std::string& scene) {
            if (!game.scenes.contains(scene)) throw ProjectError(section.file, section.line, "There is no scene named '" + scene + "'. The choices are: " + sceneNames(game));
        };
        for (const auto& [scene, section] : game.others) {
            if (section.kind == "network") kind.together = true;
            if (section.kind != "main" && section.kind != "world") continue;
            const auto wrong = [&section = section](const std::string& what) { throw ProjectError(section.file, section.line, what); };
            if (!scene.empty()) wrong("This belongs in game.txt, because it is for the whole game");
            Fields fields(section);
            if (section.kind == "main") {
                if (section.name != "menu") wrong("This should be [main menu]");
                if (kind.there) wrong("There can only be one [main menu]");
                kind.there = true;
                kind.title = fields.text("title", kind.title);
                kind.text = fields.text("text", "");
                kind.picture = fields.text("picture", "");
                kind.scene = fields.text("scene", kind.scene);
                kind.worlds = fields.yes("worlds", true);
                kind.seeds = fields.yes("seeds", kind.worlds);
                needsScene(section, kind.scene);
                if (!kind.picture.empty()) try {
                    (void)assets_->picture(kind.picture);
                } catch (const std::exception& error) {
                    wrong(error.what());
                }
            } else {
                const auto [what, name] = firstWord(section.name);
                if ((what != "type" && what != "choice") || name.empty()) wrong("This should be [world type <name>] or [world choice <name>], such as [world choice difficulty]");
                std::string title = fields.text("title", name);
                if (what == "type") {
                    kind.types.push_back({name, std::move(title), fields.text("scene", name)});
                    needsScene(section, kind.types.back().scene);
                } else kind.choices.push_back(readChoice(section, fields, name, std::move(title)));
            }
            fields.finish();
        }
        if (kind.types.empty()) kind.types.push_back({game.start, game.start, game.start});
        kind_ = std::move(kind);
        starts_ = !game.startsElsewhere;
        landscapes_.clear();
        for (const auto& [name, scene] : game.scenes) {
            if (scene.landscape) landscapes_.push_back(name);
        }
        if (!kind_.there && std::exchange(atMenu_, false)) saves_->holdAutosaves(false);
    }

    void check(const GameData& game) override {
        for (const auto& choice : kind_.choices) {
            for (const auto& [text, line] : choice.choices) {
                if (line.empty()) continue;
                try {
                    commands_->check(line);
                } catch (const std::exception& error) {
                    for (const auto& [scene, section] : game.others) {
                        if (section.kind == "world" && section.name == "choice " + choice.name) throw ProjectError(section.file, section.line, "'" + text + "': " + error.what());
                    }
                    throw;
                }
            }
        }
    }

    void enter(Project& project, const RunningScene& scene) override {
        project_ = &project;
        if (!std::exchange(started_, true) && kind_.there && starts_) {
            atMenu_ = true;
            saves_->holdAutosaves(true);
            if (scene.name != kind_.scene) project.goTo(kind_.scene);
        }
        shown_ = false;
        controls_->setMore(kind_.there && !atMenu_ ? "Save and go to the main menu" : "", [this] { open(); });
    }
    void leave() override { shown_ = false; }

    void save(SaveData& to) const override {
        for (const auto& [name, text] : chosen_) to["world"][name] = text;
    }
    void restore(const SaveData& from) override {
        // Something else started a game, such as joining the one of a friend.
        if (!std::exchange(expected_, false) && atMenu_) {
            leaveMenu();
            controls_->setMore("Save and go to the main menu", [this] { open(); });
        }
        const auto game = from.find("game");
        const bool joined = game != from.end() && game->second.contains("joined");
        if (joined) {
            begins_.reset();
            use(""); // it is the host's, so it is not saved here
        }
        if (begins_ || atMenu_) return; // chosen just now
        const auto found = from.find("world");
        chosen_ = found == from.end() ? std::map<std::string, std::string>{} : found->second;
        if (!joined || game->second.at("joined") == "again") return; // whoever was here before has it all already
        // What the host chose counts for everybody. Texts that are not known here do nothing.
        begins_.emplace();
        for (const auto& choice : kind_.choices) {
            const auto given = chosen_.find(choice.name);
            if (given == chosen_.end()) continue;
            for (const auto& [text, line] : choice.choices) {
                if (text == given->second && !line.empty()) begins_->push_back(line);
            }
        }
    }

    void tick(double) override {
        if (!project_) return;
        if (atMenu_) {
            if (shown_ && (interface_->menu() || controls_->isOpen())) return;
            interface_->closeAll();
            showMain();
            shown_ = true;
        } else if (begins_) {
            const std::vector<std::string> lines = *std::exchange(begins_, std::nullopt);
            for (const auto& line : lines) (void)commands_->run(line, {project_->currentScene(), project_->player(), 0});
            saveWorld(); // so that it is in the list from the start
        }
    }

private:
    static WorldChoice readChoice(const Section& section, Fields& fields, const std::string& name, std::string title) {
        WorldChoice choice{.name = name, .title = std::move(title)};
        for (int i = 1; i <= mostChoices; ++i) {
            const auto* setting = fields.find("choice " + std::to_string(i));
            if (!setting) continue;
            const auto colon = setting->value.find(':');
            choice.choices.push_back({trimmed(setting->value.substr(0, colon)), colon == std::string::npos ? "" : trimmed(setting->value.substr(colon + 1))});
        }
        if (choice.choices.empty()) throw ProjectError(section.file, section.line, "This needs choices, such as: choice 1 = Hard: set hearts to 2");
        if (const auto* usual = fields.find("usual")) {
            const auto found = std::find_if(choice.choices.begin(), choice.choices.end(), [&](const auto& one) { return one.first == usual->value; });
            if (found == choice.choices.end()) throw ProjectError(usual->file, usual->line, "'usual' should be the text of one of the choices");
            choice.usual = static_cast<std::size_t>(found - choice.choices.begin());
        }
        return choice;
    }

    [[nodiscard]] bool hasLandscape(const std::string& scene) const { return std::find(landscapes_.begin(), landscapes_.end(), scene) != landscapes_.end(); }

    void use(const std::string& world) {
        world_ = world;
        saves_->useName(world);
    }

    void saveWorld() {
        if (!project_ || world_.empty() || atMenu_) return;
        try {
            saves_->save(world_);
        } catch (const std::exception& error) {
            messages_->publish(SaveFailed{world_, error.what()});
        }
    }

    void leaveMenu() {
        atMenu_ = false;
        saves_->holdAutosaves(false);
        interface_->closeAll();
    }

    void startIn(const std::string& scene, std::optional<std::uint32_t> seed) {
        SaveData anew;
        anew["game"]["scene"] = scene;
        if (seed) anew["game"]["seed"] = std::to_string(*seed);
        expected_ = true;
        project_->restore(std::move(anew));
    }

    [[nodiscard]] bool isSaved(const std::string& name) const {
        const auto all = saves_->list();
        // Files do not tell large and small letters apart.
        return std::any_of(all.begin(), all.end(), [&](const SavedGame& one) { return lowercase(one.name) == lowercase(name); });
    }
    [[nodiscard]] std::string freeName(const std::string& wanted) const {
        std::string name = trimmed(cleaned(wanted).substr(0, longestName));
        if (name.empty()) name = "World";
        std::string own = name;
        for (int number = 2; isSaved(own); ++number) own = name + " " + std::to_string(number);
        return own;
    }

    // ---- The menus ----

    [[nodiscard]] MenuData page(std::string title, std::string text = "") const {
        return {.title = std::move(title), .text = std::move(text), .choices = {}, .alone = true, .picture = kind_.picture};
    }

    void showMain() {
        MenuData menu = page(kind_.title, kind_.text);
        menu.canClose = false;
        menu.name = menuName;
        const auto all = saves_->list();
        if (kind_.worlds) {
            if (!all.empty()) menu.choices.push_back({"Continue: " + all.front().name, [this, name = all.front().name] { tryPlay(name); }, false});
            menu.choices.push_back({"Play", [this] { saves_->list().empty() ? showNew() : showWorlds(); }, false});
        } else {
            const bool saved = isSaved(storyName);
            if (saved) menu.choices.push_back({"Continue", [this] { tryPlay(storyName); }, false});
            menu.choices.push_back({"New game", [this, saved] {
                if (saved) ask("Start a new game?", "The one you saved is lost as soon as the new one is saved.", "Start anew", [this] { startStory(); });
                else startStory();
            }, false});
        }
        if (kind_.together) menu.choices.push_back({"Play together", [this] { (void)commands_->run("play together", {project_->currentScene(), project_->player(), 0}); }, false});
        menu.choices.push_back({"Settings", [this] { controls_->open(true); }, false});
        MenuChoice quit{"Quit", [this] {
            messages_->publish(ActionChanged{"quit", true, "", unknownDevice});
            messages_->publish(ActionChanged{"quit", false, "", unknownDevice});
        }, false};
        quit.last = true;
        menu.choices.push_back(std::move(quit));
        interface_->open(std::move(menu));
    }

    // Without worlds there can still be things to choose.
    void startStory() {
        if (kind_.choices.empty() && kind_.types.size() == 1) make({});
        else showNew();
    }

    // A saved game that cannot be opened leaves the menu as it is.
    void tryPlay(const std::string& name) {
        try {
            play(name);
        } catch (const std::exception& error) {
            tell("This world cannot be opened", error.what());
        }
    }

    void tell(const std::string& title, const std::string& text) {
        MenuData menu = page(title, text);
        menu.choices.push_back({"Back", {}});
        interface_->open(std::move(menu));
    }

    void ask(const std::string& title, const std::string& text, const std::string& yes, std::function<void()> chosen) {
        MenuData menu = page(title, text);
        menu.choices.push_back({"Back", {}});
        menu.choices.push_back({yes, std::move(chosen)});
        interface_->open(std::move(menu));
    }

    void showWorlds() {
        MenuData menu = page("Choose a world");
        menu.choices.push_back({"Make a new world", [this] { showNew(); }, false});
        for (const auto& world : saves_->list()) {
            MenuChoice line{world.name, [this, name = world.name] { tryPlay(name); }, false};
            line.value = [when = world.when.substr(0, 16)] { return when; };
            menu.choices.push_back(std::move(line));
        }
        menu.choices.push_back({"Delete a world", [this] { showDelete(); }, false});
        menu.choices.push_back({"Back", {}});
        interface_->open(std::move(menu));
    }

    void showDelete() {
        MenuData menu = page("Which world should be deleted?");
        menu.choices.push_back({"Back", {}});
        for (const auto& world : saves_->list()) {
            menu.choices.push_back({world.name, [this, name = world.name] {
                ask("Delete " + name + "?", "It cannot be brought back.", "Delete it", [this, name] {
                    saves_->remove(name);
                    shown_ = false; // begins again at the main menu, whose lines may have changed
                });
            }, false});
        }
        interface_->open(std::move(menu));
    }

    void showNew() {
        draft_ = {.name = freeName("New world"), .type = kind_.types.front().name, .seed = "", .choices = {}};
        for (const auto& choice : kind_.choices) draft_.choices[choice.name] = choice.choices[choice.usual].first;
        MenuData menu = page(kind_.worlds ? "New world" : "New game");
        if (kind_.worlds) {
            MenuChoice name{"Name"};
            name.value = [this] { return draft_.name; };
            name.typed = [this](const std::string& text) { draft_.name = cleaned(text); };
            name.longest = longestName;
            menu.choices.push_back(std::move(name));
        }
        if (kind_.types.size() > 1) {
            MenuChoice type{"World type"};
            type.value = [this] { return typeNow().title; };
            type.turned = [this](int by) { draft_.type = next(kind_.types, &typeNow() - kind_.types.data(), by).name; };
            menu.choices.push_back(std::move(type));
        }
        for (std::size_t i = 0; i < kind_.choices.size(); ++i) {
            const WorldChoice& choice = kind_.choices[i];
            MenuChoice line{choice.title};
            line.value = [this, name = choice.name] { return draft_.choices[name]; };
            line.turned = [this, i](int by) {
                const WorldChoice& of = kind_.choices.at(i);
                std::string& now = draft_.choices[of.name];
                const auto found = std::find_if(of.choices.begin(), of.choices.end(), [&](const auto& one) { return one.first == now; });
                now = next(of.choices, found - of.choices.begin(), by).first;
            };
            menu.choices.push_back(std::move(line));
        }
        if (kind_.seeds && std::any_of(kind_.types.begin(), kind_.types.end(), [&](const WorldType& type) { return hasLandscape(type.scene); })) {
            MenuChoice seed{"Seed (empty for a surprise)"};
            seed.value = [this] { return draft_.seed; };
            seed.typed = [this](const std::string& text) { draft_.seed = text; };
            seed.longest = longestName;
            menu.choices.push_back(std::move(seed));
        }
        menu.choices.push_back({kind_.worlds ? "Create the world" : "Start", [this] { make(NewWorld(draft_)); }, false});
        menu.choices.push_back({"Back", {}});
        interface_->open(std::move(menu));
    }

    [[nodiscard]] const WorldType& typeNow() const {
        const auto found = std::find_if(kind_.types.begin(), kind_.types.end(), [&](const WorldType& type) { return type.name == draft_.type; });
        return found == kind_.types.end() ? kind_.types.front() : *found;
    }
    // After the last one comes the first.
    template <typename T>
    static const T& next(const std::vector<T>& all, std::ptrdiff_t now, int by) {
        const auto count = static_cast<std::ptrdiff_t>(all.size());
        return all[static_cast<std::size_t>(((now + by) % count + count) % count)];
    }

    MenuKind kind_;
    std::vector<std::string> landscapes_; // the scenes that have one
    NewWorld draft_;                      // that the player is making
    std::string world_;                   // that is played, or empty
    std::map<std::string, std::string> chosen_;          // for that world
    std::optional<std::vector<std::string>> begins_;     // commands for a world that was just made
    bool starts_ = true;    // whether the game begins with the menu
    bool started_ = false;  // whether it did
    bool atMenu_ = false, shown_ = false;
    bool expected_ = false; // the scene that comes next was asked for here
    MessageBus* messages_ = nullptr;
    Interface* interface_ = nullptr;
    Saves* saves_ = nullptr;
    ControlsMenu* controls_ = nullptr;
    Commands* commands_ = nullptr;
    Assets* assets_ = nullptr;
    GameParts* parts_ = nullptr;
    Project* project_ = nullptr;
    Subscription opened_, ends_, joins_;
};

} // namespace

std::unique_ptr<Module> makeMainMenu() { return std::make_unique<MainMenuModule>(); }

} // namespace accursed
