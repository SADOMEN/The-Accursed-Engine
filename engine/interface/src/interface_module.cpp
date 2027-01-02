// Made by AI
#include "accursed/interface/interface.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <deque>
#include <initializer_list>
#include <map>
#include <optional>
#include <sstream>
#include <utility>

#include "accursed/commands/commands.hpp"
#include "accursed/controls/controls.hpp"
#include "accursed/input/input.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/project/project.hpp"

namespace accursed {

namespace {

// ---- Numbers worth changing ----
constexpr double textPart = 1.0 / 32;    // height of the letters, as a part of the window's
constexpr double widestMenu = 0.6;       // of the window
constexpr double widestImage = 0.6, besideImage = 0.3; // a menu with a picture, and the choices next to it
constexpr double tallestMenu = 0.85, tallestSide = 0.95; // the second is for one at the side, next to something to see
constexpr double wideList = 0.9, highList = 0.82; // of the window, for menus with tabs, categories or details
constexpr double groupColumn = 0.19, thingColumn = 0.36; // of such a menu. The details have the rest
constexpr double treePart = 0.7;         // of such a menu is for the tree, when it has one
constexpr double dimmed = 0.45;          // how clear a line is that cannot be chosen
constexpr Color goodColor{0.55f, 0.85f, 0.5f}, badColor{0.95f, 0.45f, 0.4f};
constexpr double shortestSaid = 2.5;     // seconds a line of text stays
constexpr double readingSpeed = 16;      // letters per second, for longer lines
const std::string hudName = "a hud ", menuName = "b menu", menuImageName = "b menu image", saidName = "b said", backdropName = "a backdrop"; // before the settings menu in the alphabet, so that one covers them

constexpr const char* mainMenu = "main menu"; // is not a [menu], but can have [button]s as well. See main_menu.hpp

constexpr std::array<const char*, 9> places{"top left", "top", "top right", "left", "middle", "right", "bottom left", "bottom", "bottom right"};

// A [text], [bar], [image] or [button] on the screen, or a [button] of a menu.
struct Item {
    std::string kind, name, scene; // scene is empty for every scene
    int line = 0;
    std::string file;
    std::string text, shownWhen, commands, menu, picture, shows;
    std::string value, most;       // of a bar
    std::size_t place = 0;         // which of the places
    double size = 1, width = 8;    // compared with the usual letters
    std::optional<Color> color;
};

struct NamedMenu {
    std::string name, scene, title, text, key;
    bool pauses = true, canClose = true, startsOpen = false;
};

struct Area {
    int left = 0, top = 0, width = 0, height = 0;
    [[nodiscard]] bool has(double x, double y) const { return x >= left && y >= top && x < left + width && y < top + height; }
};

constexpr std::size_t longestSearch = 40; // letters

class InterfaceModule final : public Module, public Interface, public GamePart {
public:
    InterfaceModule() { painters_.add("letters", makeLetterPainter); }

    ModuleInfo info() const override {
        return {"AI_accursed-interface", {0, 1}, {{"interface", {1, 8}}}, {{"platform", {1, 0}}, {"rendering", {1, 8}}, {"input", {1, 0}}, {"assets", {1, 0}}, {"commands", {1, 0}}, {"game parts", {1, 0}}}};
    }

    void start(Kernel& kernel) override {
        platform_ = &kernel.get<Platform>();
        rendering_ = &kernel.get<Rendering>();
        input_ = &kernel.get<Input>();
        assets_ = &kernel.get<Assets>();
        commands_ = &kernel.get<Commands>();
        controls_ = kernel.find<ControlsMenu>();
        parts_ = &kernel.get<GameParts>();
        parts_->add(*this);
        presses_ = kernel.messages().subscribe<InputPress>([this](const InputPress& press) {
            if (press.down) this->press(press.key);
            else if (press.key == pullsWith_) pullsWith_.clear();
        });
        typed_ = kernel.messages().subscribe<TextTyped>([this](const TextTyped& text) { type(text.text); });
        addCommands();
        kernel.provide<Interface>(*this);
    }

    void stop() noexcept override {
        parts_->remove(*this);
        presses_.reset();
        typed_.reset();
        leave();
        painter_.reset();
        items_.clear();
        menus_.clear();
        words_.clear();
        language_.clear();
    }

    // ---- The contract ----

    void open(MenuData menu) override {
        const std::string name = menu.name;
        open_.push_back({std::move(menu), name, 0, 0});
        if (open_.back().data.refill) open_.back().data.refill(open_.back().data);
        seek(open_.back());
        opened();
    }
    bool back() override {
        if (open_.empty() || open_.back().path.empty()) return false;
        Open& menu = open_.back();
        const std::string from = menu.path.back();
        menu.path.pop_back();
        const auto all = choices(menu);
        const auto found = std::find_if(all.begin(), all.end(), [&](const Choice& one) { return one.group == from; });
        menu.chosen = found == all.end() ? 0 : static_cast<std::size_t>(found - all.begin());
        menu.first = 0;
        return true;
    }
    const std::vector<std::string>& path() const override {
        static const std::vector<std::string> none;
        return open_.empty() ? none : open_.back().path;
    }
    void openTab(std::size_t tab) override {
        if (open_.empty() || tab >= open_.back().data.tabs.size() || tab == open_.back().data.tab) return;
        Open& menu = open_.back();
        menu.data.tab = tab;
        menu.path.clear();
        menu.chosen = menu.first = 0;
        refill();
    }
    void openNamed(const std::string& name) override {
        const NamedMenu* menu = findMenu(name);
        if (!menu) throw CommandError("There is no menu named '" + name + "' here");
        if (!open_.empty() && open_.back().name == name) return;
        MenuData data{menu->title, menu->text, {}, menu->pauses, menu->canClose, false, name};
        open_.push_back({std::move(data), name, 0, 0});
        opened();
    }
    void close() override {
        if (open_.empty()) return;
        open_.pop_back();
        closed();
        refill(); // something can have changed in the one on top of it
    }
    void closeAll() override {
        if (open_.empty()) return;
        open_.clear();
        closed();
    }
    const MenuData* menu() const override {
        if (open_.empty()) return nullptr;
        shownMenu_ = open_.back().data;
        shownMenu_.choices.clear();
        for (const auto& choice : choices(open_.back())) {
            shownMenu_.choices.push_back({.text = choice.text, .chosen = choice.run, .closes = false, .path = open_.back().path, .details = choice.details, .dim = choice.dim, .value = choice.value, .turned = choice.turned,  .typed = choice.typed, .longest = choice.longest, .spot = choice.spot});
        }
        return &shownMenu_;
    }
    void move(int by) override {
        if (open_.empty()) return;
        const auto count = static_cast<int>(choices(open_.back()).size());
        if (count > 0) open_.back().chosen = static_cast<std::size_t>(((static_cast<int>(open_.back().chosen) + by) % count + count) % count);
    }
    void choose() override {
        if (open_.empty()) return;
        const auto all = choices(open_.back());
        if (open_.back().chosen < all.size()) all[open_.back().chosen].run();
        else if (all.empty() && open_.back().data.canClose) close();
    }
    std::size_t chosen() const override { return open_.empty() ? 0 : open_.back().chosen; }

    void lendKeys(bool lent) override { lent_ = lent; }

    void say(const std::string& text) override {
        if (!text.empty()) saying_.push_back({text, std::max(shortestSaid, static_cast<double>(text.size()) / readingSpeed)});
    }
    const std::string& said() const override {
        static const std::string none;
        return saying_.empty() ? none : saying_.front().first;
    }
    std::string textOfItem(const std::string& name) const override {
        for (const auto* item : shownItems()) {
            if (item->name == name) return written(item->text);
        }
        return {};
    }

    std::string translate(const std::string& text) const override {
        const auto found = words_.find(text);
        return found == words_.end() ? text : found->second;
    }
    void setLanguage(const std::string& language) override {
        words_ = language.empty() ? std::map<std::string, std::string>{} : wordsOf(language);
        language_ = language;
    }
    const std::string& language() const override { return language_; }
    PartShelf<Painter>& painters() override { return painters_; }
    void givePicture(const std::string& name, std::shared_ptr<const Image> picture) override {
        if (picture) given_[name] = std::move(picture);
        else given_.erase(name);
    }

    // ---- As a part of the game ----

    std::vector<std::string> sections() const override { return {"text", "bar", "image", "button", "menu", "theme", "language"}; }

    void load(const GameData& game) override {
        std::vector<Item> items;
        std::vector<NamedMenu> menus;
        std::map<std::string, GameTheme> themes;
        std::string language, painter = "letters";
        for (const bool whole : {true, false}) {
            for (const auto& [scene, section] : game.others) {
                if (section.kind == "theme" && scene.empty() == whole) themes[scene] = readTheme(section, themes[""], whole ? &painter : nullptr);
            }
        }
        for (const auto& [scene, section] : game.others) {
            if (section.kind == "menu") menus.push_back(readMenu(section, scene));
            else if (section.kind == "language") {
                Fields fields(section);
                language = fields.text("use", "");
                fields.finish();
                if (language == "none") language.clear();
                if (!language.empty()) (void)wordsOf(language);
            } else if (section.kind == "text" || section.kind == "bar" || section.kind == "image" || section.kind == "button") items.push_back(readItem(section, scene));
        }
        for (const auto& item : items) {
            if (item.menu.empty() || item.menu == mainMenu) continue;
            if (std::none_of(menus.begin(), menus.end(), [&](const NamedMenu& menu) { return menu.name == item.menu && (menu.scene.empty() || menu.scene == item.scene); })) throw ProjectError(item.file, item.line, "There is no [menu " + item.menu + "] here");
        }
        items_ = std::move(items);
        menus_ = std::move(menus);
        themes_ = std::move(themes);
        if (language != gameLanguage_) {
            gameLanguage_ = language;
            setLanguage(language);
        } else if (!language_.empty()) setLanguage(assets_->find("languages/" + language_ + ".txt") ? language_ : gameLanguage_);
        if (painter != painterName_) painter_.reset();
        painterName_ = painter;
    }

    void check(const GameData&) override {
        for (const auto& item : items_) {
            try {
                if (!item.commands.empty()) commands_->check(item.commands);
                if (!item.shownWhen.empty()) commands_->check("if " + item.shownWhen + ": close");
            } catch (const std::exception& error) {
                throw ProjectError(item.file, item.line, error.what());
            }
        }
    }

    void enter(Project& project, const RunningScene& scene) override {
        project_ = &project;
        scene_ = scene.name;
        const auto own = themes_.find(scene_);
        theme_ = own != themes_.end() ? own->second : themes_[""];
        for (const auto& menu : menus_) {
            if (menu.startsOpen && (menu.scene.empty() || menu.scene == scene_)) openNamed(menu.name);
        }
    }
    void leave() override {
        closeAll();
        saying_.clear();
        for (const auto& [name, drawn] : drawn_) rendering_->setPicture(name, nullptr, 0, 0);
        drawn_.clear();
        buttons_.clear();
        rows_.clear();
        project_ = nullptr;
        scene_.clear();
    }
    void save(SaveData& to) const override { to["interface"]["language"] = language_; }
    void restore(const SaveData& from) override {
        const auto found = from.find("interface");
        if (found == from.end() || !found->second.contains("language")) return;
        const std::string& wanted = found->second.at("language");
        if (wanted.empty() || assets_->find("languages/" + wanted + ".txt")) setLanguage(wanted);
    }

    void tick(double seconds) override {
        if (!project_) return;
        if (!saying_.empty() && (open_.empty() || !open_.back().data.pauses)) {
            saying_.front().second -= seconds;
            if (saying_.front().second <= 0) saying_.pop_front();
        }
        const bool settings = controls_ && controls_->isOpen();
        // Closing the settings gives the keys back to the game, but this menu may still be open.
        if (!open_.empty() && !settings) input_->onlyPresses(true);
        settingsOpen_ = settings;
        if (!open_.empty() && open_.back().data.again > 0 && (waited_ += seconds) >= open_.back().data.again) {
            waited_ = 0;
            refill();
        }
        point();
        draw();
    }

private:
    struct Open {
        MenuData data;
        std::string name; // of a [menu], or empty
        std::size_t chosen = 0, first = 0;
        std::vector<std::string> path = {}; // the open category
        // The text at the side: whose it is, and how many of its lines are above what shows.
        std::pair<std::vector<std::string>, std::size_t> reads = {};
        std::size_t readsTab = 0;
        int skipped = 0;
        bool typing = false; // in the box to search in
        std::vector<std::size_t> found = {}; // the choices that fit what is sought
    };
    struct Choice {
        std::string text;
        std::function<void()> run;
        std::function<std::string()> value = {};
        std::function<void(int)> turned = {};
        std::function<void(const std::string&)> typed = {};
        std::size_t longest = 0;
        std::string group = {}; // the name of a category, or empty
        std::function<std::vector<MenuDetail>()> details = {};
        bool dim = false;
        std::optional<MenuSpot> spot = {};
    };

    [[nodiscard]] Doer doer() const { return {scene_, project_ ? project_->player() : 0, 0}; }
    [[nodiscard]] std::string written(const std::string& text) const { return commands_->fill(translate(text), doer()); }

    void addCommands() {
        const auto needsMenu = [this](const std::string& name) {
            if (std::none_of(menus_.begin(), menus_.end(), [&](const NamedMenu& menu) { return menu.name == name; })) throw CommandError("There is no [menu " + name + "]");
        };
        commands_->add({"open", "open <menu>: opens a [menu]", [this](const std::string& rest, const Doer&) { openNamed(rest); }, needsMenu});
        commands_->add({"close", "close: closes the menu that is open", [this](const std::string&, const Doer&) { close(); }, {}});
        commands_->add({"say", "say <text>: shows a line of text for a moment. It can have values, such as {scene}", [this](const std::string& rest, const Doer& who) { say(commands_->fill(translate(rest), who)); }, [](const std::string& rest) {
            if (rest.empty()) throw CommandError("'say' needs a text");
        }});
        commands_->add({"settings", "settings: opens the menu with the keys and the default keyboard", [this](const std::string&, const Doer&) {
            if (controls_) controls_->open(true);
        }, {}});
        commands_->add({"language", "language <name>: uses languages/<name>.txt, or the game's own words with 'none'", [this](const std::string& rest, const Doer&) { setLanguage(rest == "none" ? "" : rest); }, [this](const std::string& rest) {
            if (rest != "none") (void)wordsOf(rest);
        }});
        commands_->addReader([this](const std::string& name, const Doer&) -> std::optional<std::string> {
            if (name == "language") return language_.empty() ? "none" : language_;
            if (name == "menu") return open_.empty() ? "none" : open_.back().name;
            return std::nullopt;
        });
    }

    // Each line is the game's own words, = and the other language's.
    std::map<std::string, std::string> wordsOf(const std::string& language) const {
        const std::string file = "languages/" + language + ".txt";
        const auto path = assets_->find(file);
        if (!path) throw ProjectError("There is no language named '" + language + "'. Expected " + file);
        std::map<std::string, std::string> words;
        const std::string text = readTextFile(*path, file);
        std::istringstream lines(text.starts_with("\xEF\xBB\xBF") ? text.substr(3) : text);
        std::string raw;
        for (int number = 1; std::getline(lines, raw); ++number) {
            const std::string line = trimmed(raw);
            if (line.empty() || line.front() == '#') continue;
            const auto equals = line.find(" = ");
            if (equals == std::string::npos) throw ProjectError(file, number, "Expected 'words = other words'");
            words[trimmed(line.substr(0, equals))] = trimmed(line.substr(equals + 3));
        }
        return words;
    }

    // ---- Menus ----

    [[nodiscard]] const NamedMenu* findMenu(const std::string& name) const {
        const NamedMenu* best = nullptr;
        for (const auto& menu : menus_) {
            if (menu.name == name && (menu.scene == scene_ || (menu.scene.empty() && !best))) best = &menu;
        }
        return best;
    }

    [[nodiscard]] bool isShown(const Item& item) const {
        if (!item.scene.empty() && item.scene != scene_) return false;
        try {
            return item.shownWhen.empty() || commands_->isSo(item.shownWhen, doer());
        } catch (const std::exception&) {
            return false;
        }
    }

    [[nodiscard]] std::vector<const Item*> shownItems() const {
        std::vector<const Item*> all;
        for (const auto& item : items_) {
            if (item.menu.empty() && isShown(item)) all.push_back(&item);
        }
        return all;
    }

    // Makes the lists of the open menu again, and stays as near as it can to where it was.
    void refill() {
        if (open_.empty() || (!open_.back().data.refill && !open_.back().data.searches)) return;
        const auto again = open_.back().data.refill; // a copy, because it writes in there
        if (again) again(open_.back().data);
        seek(open_.back());
        while (!open_.back().path.empty() && choices(open_.back()).empty()) (void)back();
        const std::size_t count = choices(open_.back()).size();
        open_.back().chosen = std::min(open_.back().chosen, count == 0 ? 0 : count - 1);
    }
    // Names that begin with it come first, then those that have it, and then what is in a category that has it.
    void seek(Open& menu) const {
        menu.found.clear();
        if (!menu.data.searches || menu.data.sought.empty()) return;
        std::array<std::vector<std::size_t>, 3> ranks;
        const std::string sought = lowercase(menu.data.sought);
        for (std::size_t i = 0; i < menu.data.choices.size(); ++i) {
            const std::string text = lowercase(translate(menu.data.choices[i].text));
            std::string path;
            for (const auto& each : menu.data.choices[i].path) path += translate(each) + " ";
            if (text.starts_with(sought)) ranks[0].push_back(i);
            else if (isSought(sought, text)) ranks[1].push_back(i);
            else if (isSought(sought, text + " " + path)) ranks[2].push_back(i);
        }
        for (const auto& rank : ranks) menu.found.insert(menu.found.end(), rank.begin(), rank.end());
    }
    void setSought(const std::string& text) {
        Open& menu = open_.back();
        menu.data.sought = text;
        menu.path.clear();
        menu.chosen = menu.first = 0;
        refill();
    }
    // Text that is too long for its box moves up and down.
    void scrollDetails(int by) {
        if (by > 0 && !moreDetails_) return;
        open_.back().skipped = std::max(open_.back().skipped + by, 0);
    }

    [[nodiscard]] std::vector<Choice> choices(const Open& menu) const { return choices(menu, menu.path); }

    // What there is in one category of a menu: first more categories, in the order that they come in, and things.
    [[nodiscard]] std::vector<Choice> choices(const Open& menu, const std::vector<std::string>& path) const {
        auto* self = const_cast<InterfaceModule*>(this);
        std::vector<Choice> all;
        const auto line = [&](const MenuChoice& choice) {
            Choice made{written(choice.text), [self, choice] {
                if (choice.turned) return choice.turned(1);
                if (choice.typed && !choice.chosen) return self->move(1);
                if (choice.dim) return;
                if (choice.closes) self->close();
                if (choice.chosen) choice.chosen();
                self->refill();
            }, choice.value, choice.turned, choice.typed, choice.longest};
            made.details = choice.details;
            made.dim = choice.dim;
            made.spot = choice.spot;
            return made;
        };
        if (menu.data.searches && !menu.data.sought.empty() && path.empty()) {
            for (const std::size_t i : menu.found) all.push_back(line(menu.data.choices[i]));
            return all;
        }
        const auto addOwn = [&](bool last) {
            for (const auto& choice : menu.data.choices) {
                if (choice.last != last || choice.path.size() < path.size() || !std::equal(path.begin(), path.end(), choice.path.begin())) continue;
                if (choice.path.size() > path.size()) {
                    const std::string& group = choice.path[path.size()];
                    if (std::any_of(all.begin(), all.end(), [&](const Choice& one) { return one.group == group; })) continue;
                    Choice made{translate(group), [self, group] {
                        self->open_.back().path.push_back(group);
                        self->open_.back().chosen = self->open_.back().first = 0;
                    }};
                    made.group = group;
                    all.push_back(std::move(made));
                    continue;
                }
                all.push_back(line(choice));
            }
        };
        addOwn(false);
        for (const auto& item : items_) {
            if (menu.name.empty() || !path.empty()) break;
            if (item.kind == "button" && item.menu == menu.name && isShown(item)) all.push_back({written(item.text), [self, line = item.commands] { (void)self->commands_->run(line, self->doer()); }});
        }
        addOwn(true);
        return all;
    }

    void opened() {
        letGo();
        input_->onlyPresses(true);
        if (project_ && open_.back().data.pauses) project_->pause(true);
        const auto pointer = input_->pointer();
        if (pointer) pointed_ = {pointer->x, pointer->y}; // only a mouse that moves chooses
    }
    void letGo() {
        imageArea_ = {}; // until it is drawn
        pullsWith_.clear();
    }
    void closed() {
        letGo();
        rows_.clear();
        otherRows_.clear();
        tabs_.clear();
        detailsArea_ = {};
        const bool pauses = std::any_of(open_.begin(), open_.end(), [](const Open& one) { return one.data.pauses; });
        if (project_ && !pauses) project_->pause(false);
        if (open_.empty() && !lent_ && !(controls_ && controls_->isOpen())) input_->onlyPresses(false);
    }

    // As much of the end of a text as fits, because that is where it is typed.
    [[nodiscard]] std::string endOf(std::string text, int width) {
        while (text.size() > 1 && painter().measure(text, theme_.font, letters_, 100000).first > width) {
            do text.erase(0, 1);
            while (!text.empty() && (static_cast<unsigned char>(text.front()) & 0xC0) == 0x80);
        }
        return text;
    }

    // Typing in the box that is chosen.
    void type(const std::string& text) {
        if (!project_ || lent_ || settingsOpen_ || open_.empty()) return;
        if (Open& menu = open_.back(); menu.data.searches && (menu.typing || text == "/")) {
            if (!std::exchange(menu.typing, true)) return;
            if (menu.data.sought.size() + text.size() <= longestSearch) setSought(menu.data.sought + text);
            return;
        }
        if (!canType_) return;
        const auto all = choices(open_.back());
        if (open_.back().chosen >= all.size()) return;
        const Choice& box = all[open_.back().chosen];
        if (box.typed && box.value && box.value().size() + text.size() <= box.longest) box.typed(box.value() + text);
    }

    void press(const std::string& key) {
        if (!project_ || lent_ || settingsOpen_ || (controls_ && controls_->isOpen())) return;
        const auto is = [&](std::initializer_list<const char*> keys) { return std::find(keys.begin(), keys.end(), key) != keys.end(); };
        const auto pointer = input_->pointer();
        if (open_.empty()) {
            for (const auto& menu : menus_) {
                if (!menu.key.empty() && menu.key == key && (menu.scene.empty() || menu.scene == scene_)) {
                    openNamed(menu.name);
                    return;
                }
            }
            if (key != "mouse left" || !pointer) return;
            for (const auto& [area, line] : buttons_) {
                if (!area.has(pointer->x, pointer->y)) continue;
                (void)commands_->run(std::string(line), doer());
                return;
            }
            return;
        }
        // The picture of a menu can be pulled along, such as a map.
        if (pointer && imageArea_.has(pointer->x, pointer->y)) {
            if (open_.back().data.dragged && is({"mouse left", "mouse right"})) {
                pullsWith_ = key;
                pulled_ = {pointer->x, pointer->y};
                return;
            }
            if (open_.back().data.scrolled && is({"wheel up", "wheel down"})) return open_.back().data.scrolled(key == "wheel up" ? 1 : -1);
        }
        if (Open& menu = open_.back(); menu.data.searches) {
            if (key == "mouse left") {
                menu.typing = pointer && searchArea_.has(pointer->x, pointer->y);
                if (menu.typing) return;
            }
            if (menu.typing) {
                // The letters are for writing. The arrows and Enter still go through what was found.
                if (key == "backspace") {
                    std::string text = menu.data.sought;
                    while (!text.empty() && (static_cast<unsigned char>(text.back()) & 0xC0) == 0x80) text.pop_back();
                    if (!text.empty()) text.pop_back();
                    return setSought(text);
                }
                if (key == "escape") {
                    menu.typing = false;
                    return setSought("");
                }
                if (key.size() == 1 || is({"space", "left", "right"})) return;
            }
        }
        const NamedMenu* named = open_.back().name.empty() ? nullptr : findMenu(open_.back().name);
        // In a text box, the letters are for writing.
        const auto lines = choices(open_.back());
        const Choice* line = open_.back().chosen < lines.size() ? &lines[open_.back().chosen] : nullptr;
        if (line && line->typed) {
            if (key == "backspace" && line->value) {
                std::string text = line->value();
                while (!text.empty() && (static_cast<unsigned char>(text.back()) & 0xC0) == 0x80) text.pop_back();
                if (!text.empty()) text.pop_back();
                line->typed(text);
                return;
            }
            if (is({"w", "s", "e", "space", "backspace"}) || (named && named->key == key)) return;
        }
        const std::size_t tabs = open_.back().data.tabs.size();
        if (detailsArea_.width > 0) {
            const bool over = pointer && detailsArea_.has(pointer->x, pointer->y);
            if (is({"page down"}) || (over && key == "wheel down")) return scrollDetails(1);
            if (is({"page up"}) || (over && key == "wheel up")) return scrollDetails(-1);
        }
        if (isTree(open_.back())) {
            const bool up = is({"up", "w", "pad up", "pad left stick up"}), down = is({"down", "s", "pad down", "pad left stick down"});
            const bool left = is({"left", "a", "pad left", "pad left stick left"}), right = is({"right", "d", "pad right", "pad left stick right"});
            if (up || down || left || right) return climb(right ? 1 : left ? -1 : 0, down ? 1 : up ? -1 : 0);
        }
        if (tabs > 1 && is({"tab", "r", "pad right bumper"})) openTab((open_.back().data.tab + 1) % tabs);
        else if (tabs > 1 && is({"q", "pad left bumper"})) openTab((open_.back().data.tab + tabs - 1) % tabs);
        else if (!open_.back().path.empty() && is({"left", "a", "backspace", "pad b", "pad left", "pad left stick left", "mouse right"})) (void)back();
        else if (line && !line->group.empty() && is({"right", "d", "pad right", "pad left stick right"})) line->run();
        else if (line && line->turned && is({"left", "a", "pad left", "pad left stick left"})) line->turned(-1);
        else if (line && line->turned && is({"right", "d", "pad right", "pad left stick right"})) line->turned(1);
        else if (is({"up", "w", "pad up", "pad left stick up", "wheel up"})) move(-1);
        else if (is({"down", "s", "pad down", "pad left stick down", "wheel down"})) move(1);
        else if (is({"enter", "space", "e", "pad a"})) choose();
        else if (is({"escape", "pad b"}) || (named && !named->key.empty() && named->key == key)) {
            if (open_.back().data.canClose) close();
        } else if (key == "mouse left" && pointer) {
            for (const auto& [area, tab] : tabs_) {
                if (area.has(pointer->x, pointer->y)) return openTab(tab);
            }
            for (const auto& other : otherRows_) {
                if (!other.area.has(pointer->x, pointer->y)) continue;
                Open& menu = open_.back();
                menu.path = other.path;
                menu.chosen = other.index;
                menu.first = 0;
                // A category opens at once, and a thing is only looked at.
                const auto there = choices(menu);
                if (menu.chosen < there.size() && !there[menu.chosen].group.empty()) there[menu.chosen].run();
                return;
            }
            for (const auto& [area, index] : rows_) {
                if (!area.has(pointer->x, pointer->y)) continue;
                open_.back().chosen = index;
                if (index < lines.size() && lines[index].typed) return;
                // The arrow at the left goes back.
                if (index < lines.size() && lines[index].turned && backArrows_.contains(index) && backArrows_.at(index).has(pointer->x, pointer->y)) lines[index].turned(-1);
                else choose();
                return;
            }
        }
    }

    [[nodiscard]] static bool isTree(const Open& menu) {
        return std::any_of(menu.data.choices.begin(), menu.data.choices.end(), [](const MenuChoice& one) { return one.spot.has_value(); });
    }
    // To the nearest box of a tree that is more to that side than to another one.
    void climb(int right, int down) {
        const auto now = std::find_if(rows_.begin(), rows_.end(), [&](const auto& one) { return one.second == open_.back().chosen; });
        if (now == rows_.end()) return;
        const auto middle = [](const Area& area) { return std::pair{area.left + area.width / 2.0, area.top + area.height / 2.0}; };
        const auto [x, y] = middle(now->first);
        double nearest = 1e18;
        std::size_t best = now->second;
        for (const auto& [area, index] : rows_) {
            const auto [toX, toY] = middle(area);
            const double along = (toX - x) * right + (toY - y) * down, aside = std::abs((toX - x) * down) + std::abs((toY - y) * right);
            if (index == now->second || along < 1 || (right != 0 && aside > along)) continue;
            if (const double far_ = along + 2 * aside; far_ < nearest) {
                nearest = far_;
                best = index;
            }
        }
        open_.back().chosen = best;
    }

    // The mouse chooses what it moves over.
    void point() {
        const auto pointer = input_->pointer();
        if (!pointer || open_.empty() || pointed_ == std::pair{pointer->x, pointer->y}) return;
        pointed_ = {pointer->x, pointer->y};
        if (!pullsWith_.empty() && open_.back().data.dragged && imageArea_.width > 0 && imageArea_.height > 0) {
            const auto from = std::exchange(pulled_, pointed_);
            const auto dragged = open_.back().data.dragged; // it can make the menu again
            return dragged((pulled_.first - from.first) / imageArea_.width, (pulled_.second - from.second) / imageArea_.height);
        }
        for (const auto& [area, index] : rows_) {
            if (area.has(pointer->x, pointer->y)) open_.back().chosen = index;
        }
    }

    // ---- Drawing ----

    Painter& painter() {
        if (!painter_) painter_ = painters_.make(painterName_);
        return *painter_;
    }

    // Only paints when something looks different from last time.
    void show(const std::string& name, int left, int top, int width, int height, const std::vector<Paint>& paints) {
        std::string looks = std::to_string(width) + "," + std::to_string(height);
        for (const auto& one : paints) {
            looks += "|" + std::to_string(static_cast<int>(one.kind)) + "," + std::to_string(one.left) + "," + std::to_string(one.top) + "," + std::to_string(one.width) + "," + std::to_string(one.height) + "," +
                     std::to_string(one.size) + "," + textOf(one.color.red) + "," + textOf(one.color.green) + "," + textOf(one.color.blue) + "," + textOf(one.solid) + "," + std::to_string(reinterpret_cast<std::uintptr_t>(one.image.get())) + "," + one.text;
        }
        Drawn& drawn = drawn_[name];
        drawn.now = true;
        if (looks != drawn.looks) {
            drawn.picture = std::make_shared<const Image>(painter().paint(width, height, paints, theme_.font));
            drawn.looks = std::move(looks);
        } else if (drawn.left == left && drawn.top == top) return;
        drawn.left = left;
        drawn.top = top;
        rendering_->setPicture(name, drawn.picture, left, top);
    }

    // Only the picture, as large as asked. Much faster than painting, for those that change all the time.
    void showImage(const std::string& name, const std::shared_ptr<const Image>& image, int left, int top, int width, int height) {
        const std::string looks = std::to_string(width) + "," + std::to_string(height);
        Drawn& drawn = drawn_[name];
        drawn.now = true;
        if (drawn.of != image || drawn.looks != looks) {
            Image made{width, height, std::vector<std::uint8_t>(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4)};
            std::vector<std::size_t> from(static_cast<std::size_t>(width));
            for (std::size_t x = 0; x < from.size(); ++x) from[x] = x * static_cast<std::size_t>(image->width) / from.size() * 4;
            std::uint8_t* to = made.pixels.data();
            for (int y = 0; y < height; ++y) {
                const std::uint8_t* row = &image->pixels[static_cast<std::size_t>(y) * static_cast<std::size_t>(image->height) / static_cast<std::size_t>(height) * static_cast<std::size_t>(image->width) * 4];
                for (const std::size_t x : from) {
                    std::memcpy(to, row + x, 4);
                    to += 4;
                }
            }
            drawn.picture = std::make_shared<const Image>(std::move(made));
            drawn.of = image;
            drawn.looks = looks;
        } else if (drawn.left == left && drawn.top == top) return;
        drawn.left = left;
        drawn.top = top;
        rendering_->setPicture(name, drawn.picture, left, top);
    }

    void draw() {
        const WindowSize window = platform_->windowSize();
        if (window.width <= 0 || window.height <= 0) return;
        for (auto& [name, drawn] : drawn_) drawn.now = false;
        letters_ = std::max(static_cast<int>(window.height * textPart * theme_.textSize), 11);
        const bool alone = !open_.empty() && std::any_of(open_.begin(), open_.end(), [](const Open& one) { return one.data.alone; });
        const bool side = !open_.empty() && open_.back().data.atSide;
        if (!alone && !side) drawItems(window);
        else buttons_.clear();
        if (alone && !open_.back().data.picture.empty()) drawBackdrop(window, open_.back().data.picture);
        if (!saying_.empty() && (open_.empty() || !open_.back().data.atBottom)) drawSaid(window);
        if (!open_.empty()) drawMenu(window);
        // A letter that chose a box is not typed in it.
        canType_ = !open_.empty() && lastChosen_ == std::pair{open_.size(), open_.back().chosen};
        lastChosen_ = open_.empty() ? std::pair<std::size_t, std::size_t>{} : std::pair{open_.size(), open_.back().chosen};
        std::erase_if(drawn_, [&](const auto& entry) {
            if (!entry.second.now) rendering_->setPicture(entry.first, nullptr, 0, 0);
            return !entry.second.now;
        });
    }

    [[nodiscard]] double numberOf(const std::string& text) const {
        if (const auto number = numberIn(text)) return *number;
        return numberIn(commands_->read(text, doer()).value_or("0")).value_or(0);
    }

    // Items in the same place stand below each other, in the order of the files.
    void drawItems(const WindowSize& window) {
        struct Ready {
            const Item* item;
            int width, height;
            std::vector<Paint> paints;
            std::shared_ptr<const Image> image = nullptr; // instead of those
        };
        std::array<std::vector<Ready>, places.size()> ready;
        for (const Item* item : shownItems()) {
            const int size = std::max(static_cast<int>(letters_ * item->size), 8), pad = size / 3;
            const Color color = item->color.value_or(item->kind == "bar" ? theme_.chosen : item->kind == "image" ? Color{} : theme_.text);
            Ready made{item, 0, 0, {}};
            if (item->kind == "text" || item->kind == "button") {
                const std::string text = written(item->text);
                if (text.empty()) continue; // nothing to say now, so no empty box either
                const auto [wide, high] = painter().measure(text, theme_.font, size, static_cast<int>(window.width * 0.5));
                made.width = wide + 2 * pad;
                made.height = high + pad;
                made.paints.push_back({Paint::Kind::box, 0, 0, made.width, made.height, item->kind == "button" ? theme_.button : theme_.back, item->kind == "button" ? theme_.solid : theme_.solid * 0.6});
                made.paints.push_back({Paint::Kind::text, pad, pad / 2, wide, high, color, 1, nullptr, text, size, false, true});
            } else if (item->kind == "bar") {
                const double most = numberOf(item->most), part = most > 0 ? std::clamp(numberOf(item->value) / most, 0.0, 1.0) : 0;
                made.width = static_cast<int>(size * item->width);
                made.height = size;
                const int edge = std::max(size / 8, 1), inside = made.width - 2 * edge;
                made.paints.push_back({Paint::Kind::box, 0, 0, made.width, made.height, theme_.back, theme_.solid});
                made.paints.push_back({Paint::Kind::box, edge, edge, static_cast<int>(std::lround(inside * part)), made.height - 2 * edge, color});
                if (!item->text.empty()) made.paints.push_back({Paint::Kind::text, edge, 0, inside, made.height, theme_.text, 1, nullptr, written(item->text), std::max(size * 3 / 5, 8), true});
            } else {
                try {
                    std::shared_ptr<const Image> image;
                    if (item->shows.empty()) image = assets_->picture(item->picture);
                    else if (const auto given = given_.find(item->shows); given != given_.end()) image = given->second;
                    if (!image) continue;
                    made.height = size * 2;
                    made.width = std::max(made.height * image->width / std::max(image->height, 1), 1);
                    if (!item->shows.empty()) made.image = image;
                    made.paints.push_back({Paint::Kind::picture, 0, 0, made.width, made.height, color, 1, image});
                } catch (const std::exception&) {
                    continue; // it was there when the game was read
                }
            }
            ready[item->place].push_back(std::move(made));
        }
        buttons_.clear();
        const int edge = letters_ / 2, between = letters_ / 4;
        for (std::size_t place = 0; place < places.size(); ++place) {
            int whole = -between;
            for (const auto& one : ready[place]) whole += one.height + between;
            const std::size_t row = place / 3, column = place % 3;
            int top = row == 0 ? edge : row == 1 ? (window.height - whole) / 2 : window.height - edge - whole;
            for (const auto& one : ready[place]) {
                const int left = column == 0 ? edge : column == 1 ? (window.width - one.width) / 2 : window.width - edge - one.width;
                const std::string name = hudName + one.item->scene + " " + one.item->kind + " " + one.item->name;
                if (one.image) showImage(name, one.image, left, top, one.width, one.height);
                else show(name, left, top, one.width, one.height, one.paints);
                if (!one.item->commands.empty()) buttons_.push_back({{left, top, one.width, one.height}, one.item->commands});
                top += one.height + between;
            }
        }
    }

    void drawSaid(const WindowSize& window) {
        const int pad = letters_ / 2;
        const auto [wide, high] = painter().measure(said(), theme_.font, letters_, static_cast<int>(window.width * widestMenu));
        const int width = wide + 2 * pad, height = high + 2 * pad;
        show(saidName, (window.width - width) / 2, window.height * 4 / 5 - height / 2, width, height,
             {{Paint::Kind::box, 0, 0, width, height, theme_.back, theme_.solid}, {Paint::Kind::text, pad, pad, wide, high, theme_.text, 1, nullptr, said(), letters_, true, true}});
    }

    // Fills the window, and what does not fit falls off at the sides.
    void drawBackdrop(const WindowSize& window, const std::string& file) {
        std::shared_ptr<const Image> image;
        try {
            image = assets_->picture(file);
        } catch (const std::exception&) {
            return; // it was there when the game was read
        }
        if (image->width <= 0 || image->height <= 0) return;
        const double scale = std::max(static_cast<double>(window.width) / image->width, static_cast<double>(window.height) / image->height);
        const int width = static_cast<int>(std::ceil(image->width * scale)), height = static_cast<int>(std::ceil(image->height * scale));
        show(backdropName, 0, 0, window.width, window.height, {{Paint::Kind::picture, (window.width - width) / 2, (window.height - height) / 2, width, height, {}, 1, image}});
    }

    // Tabs at the top, a column for each open category and one for what comes next, and details at the right.
    void drawLists(const WindowSize& window, Open& menu, const std::vector<Choice>& all) {
        const int pad = letters_, row = letters_ * 7 / 4, high = row - letters_ / 5, between = letters_ / 2;
        const int width = static_cast<int>(window.width * wideList), height = static_cast<int>(window.height * highList), inside = width - 2 * pad;
        const int left = (window.width - width) / 2, down = (window.height - height) / 2, end = height - pad;
        std::vector<Paint> paints{{Paint::Kind::box, 0, 0, width, height, theme_.back, theme_.solid}};
        rows_.clear();
        otherRows_.clear();
        tabs_.clear();
        backArrows_.clear();

        int top = pad, along = pad;
        const std::string title = written(menu.data.title), text = written(menu.data.text);
        if (menu.data.tabs.size() > 1) {
            for (std::size_t i = 0; i < menu.data.tabs.size(); ++i) {
                const std::string name = written(menu.data.tabs[i]);
                const int wide = painter().measure(name, theme_.font, letters_ * 5 / 4).first + 2 * pad;
                paints.push_back({Paint::Kind::box, along, top, wide, row * 5 / 4, i == menu.data.tab ? theme_.chosen : theme_.button});
                paints.push_back({Paint::Kind::text, along, top, wide, row * 5 / 4, i == menu.data.tab ? theme_.title : theme_.text, 1, nullptr, name, letters_ * 5 / 4, true});
                tabs_.push_back({{left + along, down + top, wide, row * 5 / 4}, i});
                along += wide + between;
            }
        } else if (!title.empty()) {
            const int wide = painter().measure(title, theme_.font, letters_ * 3 / 2).first + pad;
            paints.push_back({Paint::Kind::text, along, top, wide, row * 5 / 4, theme_.title, 1, nullptr, title, letters_ * 3 / 2});
            along += wide + between;
        }
        if (menu.data.searches) {
            const int wide = std::min(letters_ * 15, width - pad - along), high_ = row * 5 / 4, edge = std::max(letters_ / 10, 1);
            const bool blank = menu.data.sought.empty() && !menu.typing;
            paints.push_back({Paint::Kind::box, along, top, wide, high_, menu.typing ? theme_.chosen : theme_.button});
            paints.push_back({Paint::Kind::box, along + edge, top + edge, wide - 2 * edge, high_ - 2 * edge, theme_.back, 1});
            paints.push_back({Paint::Kind::text, along + letters_ / 2, top, wide - letters_, high_, theme_.text, blank ? dimmed : 1, nullptr, blank ? translate("Search (/)") : endOf(menu.data.sought + (menu.typing ? "|" : ""), wide - letters_), letters_});
            searchArea_ = {left + along, down + top, wide, high_};
            along += wide + between;
            if (all.empty() && !menu.data.sought.empty()) paints.push_back({Paint::Kind::text, pad, top + high_ + between, inside, row, theme_.text, 1, nullptr, translate("Nothing here has that in its name"), letters_});
        }
        if (!text.empty()) {
            const int wide = std::min(painter().measure(text, theme_.font, letters_).first + letters_ / 2, width - pad - along);
            paints.push_back({Paint::Kind::text, width - pad - wide, top, wide, row * 5 / 4, theme_.text, 1, nullptr, text, letters_});
        }
        top += row * 5 / 4 + between;

        // ---- The columns ----
        struct Column {
            std::vector<std::string> path;
            std::vector<Choice> lines;
            std::optional<std::size_t> chosen;
            bool now = false;
            int width = 0;
        };
        std::vector<Column> columns;
        for (std::size_t depth = 0; depth < menu.path.size(); ++depth) {
            Column made{{menu.path.begin(), menu.path.begin() + static_cast<std::ptrdiff_t>(depth)}, {}, {}, false, 0};
            made.lines = choices(menu, made.path);
            for (std::size_t i = 0; i < made.lines.size(); ++i) {
                if (made.lines[i].group == menu.path[depth]) made.chosen = i;
            }
            columns.push_back(std::move(made));
        }
        columns.push_back({menu.path, all, menu.chosen, true, 0});
        if (menu.chosen < all.size() && !all[menu.chosen].group.empty()) {
            Column next{menu.path, {}, {}, false, 0};
            next.path.push_back(all[menu.chosen].group);
            next.lines = choices(menu, next.path);
            columns.push_back(std::move(next));
        }
        int whole = 0;
        for (auto& column : columns) {
            const bool groups = std::all_of(column.lines.begin(), column.lines.end(), [](const Choice& one) { return !one.group.empty(); }) && !column.lines.empty();
            column.width = static_cast<int>(inside * (groups ? groupColumn : thingColumn));
            whole += column.width + between;
        }
        const int room = inside - letters_ * 10;
        while (columns.size() > 1 && whole > room && !columns.front().now) {
            whole -= columns.front().width + between;
            columns.erase(columns.begin());
        }
        const std::size_t fits = static_cast<std::size_t>(std::max((end - top) / row, 1));
        along = pad;
        for (const auto& column : columns) {
            const std::size_t count = std::min(column.lines.size(), fits), most = column.lines.size() - count;
            std::size_t first = 0;
            if (column.now) {
                menu.first = std::min(menu.first, most);
                if (menu.chosen < menu.first) menu.first = menu.chosen;
                if (count > 0 && menu.chosen >= menu.first + count) menu.first = menu.chosen + 1 - count;
                first = menu.first;
            } else if (column.chosen && *column.chosen > count / 2) first = std::min(*column.chosen - count / 2, most);
            for (std::size_t i = first; i < first + count; ++i) {
                const Choice& line = column.lines[i];
                const int at = top + static_cast<int>(i - first) * row;
                const bool chosen = column.chosen == i;
                paints.push_back({Paint::Kind::box, along, at, column.width, high, chosen ? theme_.chosen : theme_.button, chosen && !column.now ? 0.55 : column.now ? 1 : 0.6});
                const std::string value = line.value ? line.value() : line.group.empty() ? "" : "\xE2\x96\xBA";
                const int side = value.empty() ? 0 : painter().measure(value, theme_.font, line.group.empty() ? letters_ : letters_ * 2 / 3).first + letters_ / 2;
                const double solid = line.dim ? dimmed : column.now || chosen ? 1 : 0.7;
                paints.push_back({Paint::Kind::text, along + letters_ / 2, at, column.width - letters_ / 2 - side, high, theme_.text, solid, nullptr, line.text, letters_});
                if (side > 0) paints.push_back({Paint::Kind::text, along + column.width - side, at, side, high, theme_.title, solid, nullptr, value, line.group.empty() ? letters_ : letters_ * 2 / 3});
                const Area area{left + along, down + at, column.width, high};
                if (column.now) rows_.push_back({area, i});
                else otherRows_.push_back({area, column.path, i});
            }
            const auto arrow = [&](int at, const char* shape) { paints.push_back({Paint::Kind::text, along, at, column.width, between, theme_.title, 1, nullptr, shape, letters_ / 2, true}); };
            if (first > 0) arrow(top - between, "\xE2\x96\xB2");
            if (first + count < column.lines.size()) arrow(top + static_cast<int>(count) * row, "\xE2\x96\xBC");
            along += column.width + between;
        }

        // ---- The details ----
        const int wide = width - pad - along;
        if (menu.chosen < all.size() && all[menu.chosen].details && wide > letters_ * 4) {
            detailsArea_ = {left + along, down + top, wide, end - top};
            drawDetails(paints, all[menu.chosen], {along, top, wide, end - top});
        }
        show(menuName, left, down, width, height, paints);
    }

    // The box with what is written about the choice.
    void drawDetails(std::vector<Paint>& paints, const Choice& choice, const Area& area) {
        const int pad = letters_, between = letters_ / 2, end = area.top + area.height;
        paints.push_back({Paint::Kind::box, area.left, area.top, area.width, area.height, theme_.button, 0.5});
        Open& menu = open_.back();
        if (std::pair now{menu.path, menu.chosen}; menu.data.tab != menu.readsTab || now != menu.reads) {
            menu.reads = std::move(now);
            menu.readsTab = menu.data.tab;
            menu.skipped = 0;
        }
        moreDetails_ = false;
        int at = area.top + between, skip = menu.skipped;
        for (const auto& detail : choice.details()) {
            if (skip-- > 0) continue;
            const int size = detail.look == MenuDetail::Look::title ? letters_ * 5 / 4 : letters_;
            const std::string words = written(detail.text);
            if (words.empty()) {
                at += between;
                continue;
            }
            const int tall = painter().measure(words, theme_.font, size, area.width - pad).second;
            if (at + tall > end) {
                moreDetails_ = at > area.top + between; // one that is too long by itself cannot be helped
                break;
            }
            const Color color = detail.look == MenuDetail::Look::title ? theme_.title : detail.look == MenuDetail::Look::good ? goodColor : detail.look == MenuDetail::Look::bad ? badColor : theme_.text;
            paints.push_back({Paint::Kind::text, area.left + pad / 2, at, area.width - pad, tall, color, 1, nullptr, words, size, false, true});
            at += tall + letters_ / 5;
        }
        const auto arrow = [&](int top, const char* shape) { paints.push_back({Paint::Kind::text, area.left + area.width - pad, top, pad, between, theme_.title, 1, nullptr, shape, letters_ / 2, true}); };
        if (menu.skipped > 0) arrow(area.top, "\xE2\x96\xB2");
        if (moreDetails_) arrow(end - between, "\xE2\x96\xBC");
    }

    // Boxes with lines between them, details at the right, and the choices that are not in the tree below it.
    void drawTree(const WindowSize& window, Open& menu, const std::vector<Choice>& all) {
        const int pad = letters_, between = letters_ / 2, row = letters_ * 7 / 4;
        const int width = static_cast<int>(window.width * wideList), height = static_cast<int>(window.height * highList);
        const int left = (window.width - width) / 2, down = (window.height - height) / 2;
        std::vector<Paint> paints{{Paint::Kind::box, 0, 0, width, height, theme_.back, theme_.solid}};
        rows_.clear();
        otherRows_.clear();
        tabs_.clear();
        backArrows_.clear();
        const std::string title = written(menu.data.title), text = written(menu.data.text);
        paints.push_back({Paint::Kind::text, pad, pad, width / 2, row * 5 / 4, theme_.title, 1, nullptr, title, letters_ * 3 / 2});
        const int wideText = std::min(painter().measure(text, theme_.font, letters_).first + letters_ / 2, width - 2 * pad);
        paints.push_back({Paint::Kind::text, width - pad - wideText, pad, wideText, row * 5 / 4, theme_.text, 1, nullptr, text, letters_});
        const int top = pad + row * 5 / 4 + between, bottom = height - pad - row - between, wide = static_cast<int>((width - 2 * pad) * treePart);

        // ---- The boxes ----
        double columns = 0, rows = 0;
        for (const auto& one : all) {
            if (!one.spot) continue;
            columns = std::max(columns, one.spot->column + 1);
            rows = std::max(rows, one.spot->row + 1);
        }
        const double across = wide / std::max(columns, 1.0), high = (bottom - top) / std::max(rows, 1.0);
        const int letters = std::max(letters_ * 4 / 5, 9);
        const int boxWide = std::max(std::min(static_cast<int>(across * 0.88), letters_ * 9), 8), boxHigh = std::max(std::min(static_cast<int>(high * 0.62), letters * 3), 6);
        std::vector<Area> boxes(all.size());
        for (std::size_t i = 0; i < all.size(); ++i) {
            if (!all[i].spot) continue;
            const double x = pad + (all[i].spot->column + 0.5) * across, y = bottom - (all[i].spot->row + 0.5) * high;
            boxes[i] = {static_cast<int>(x) - boxWide / 2, static_cast<int>(y) - boxHigh / 2, boxWide, boxHigh};
        }
        using Look = MenuSpot::Look;
        const int thin = std::max(letters_ / 9, 2);
        for (std::size_t i = 0; i < all.size(); ++i) {
            if (!all[i].spot) continue;
            for (const std::size_t before : all[i].spot->after) {
                if (before >= all.size() || !all[before].spot) continue;
                const Look from = all[before].spot->look;
                const Color color = from == Look::done || from == Look::begun ? theme_.title : theme_.button;
                // Up from the one before, to the side, and up again.
                const int x1 = boxes[before].left + boxWide / 2, y1 = boxes[before].top, x2 = boxes[i].left + boxWide / 2, y2 = boxes[i].top + boxHigh;
                const int turn = y2 + static_cast<int>((high - boxHigh) / 2);
                const auto line = [&](int x, int y, int toX, int toY) { paints.push_back({Paint::Kind::box, std::min(x, toX) - thin / 2, std::min(y, toY) - thin / 2, std::abs(toX - x) + thin, std::abs(toY - y) + thin, color, 1}); };
                line(x1, y1, x1, turn);
                line(x1, turn, x2, turn);
                line(x2, turn, x2, y2);
            }
        }
        for (std::size_t i = 0; i < all.size(); ++i) {
            if (!all[i].spot) continue;
            const Area& box = boxes[i];
            const Look look = all[i].spot->look;
            const bool chosen = i == menu.chosen;
            const Color edge = chosen ? theme_.text : look == Look::done || look == Look::begun ? theme_.title : look == Look::open ? goodColor : theme_.button;
            const int rim = chosen ? thin * 2 : thin;
            paints.push_back({Paint::Kind::box, box.left - rim, box.top - rim, box.width + 2 * rim, box.height + 2 * rim, edge, 1});
            paints.push_back({Paint::Kind::box, box.left, box.top, box.width, box.height, chosen || look == Look::done ? theme_.chosen : theme_.back, 1});
            const int tall = std::min(painter().measure(all[i].text, theme_.font, letters, boxWide - letters / 2).second, boxHigh);
            // Lines that wrap start at the left, so one line is put in the middle by itself.
            const int inside = painter().measure(all[i].text, theme_.font, letters).first <= boxWide - letters / 2 ? 0 : letters / 4;
            paints.push_back({Paint::Kind::text, box.left + inside, box.top + (boxHigh - tall) / 2, boxWide - 2 * inside, tall, theme_.text, look == Look::closed ? dimmed * 1.4 : 1, nullptr, all[i].text, letters, true, inside > 0});
            rows_.push_back({{left + box.left, down + box.top, box.width, box.height}, i});
        }

        // ---- The rest ----
        int along = pad;
        for (std::size_t i = 0; i < all.size(); ++i) {
            if (all[i].spot) continue;
            const int size = painter().measure(all[i].text, theme_.font, letters_).first + 2 * pad;
            paints.push_back({Paint::Kind::box, along, height - pad - row, size, row, i == menu.chosen ? theme_.chosen : theme_.button});
            paints.push_back({Paint::Kind::text, along, height - pad - row, size, row, theme_.text, all[i].dim ? dimmed : 1, nullptr, all[i].text, letters_, true});
            rows_.push_back({{left + along, down + height - pad - row, size, row}, i});
            along += size + between;
        }
        if (menu.chosen < all.size() && all[menu.chosen].details) {
            detailsArea_ = {left + pad + wide + between, down + top, width - 2 * pad - wide - between, bottom - top};
            drawDetails(paints, all[menu.chosen], {pad + wide + between, top, width - 2 * pad - wide - between, bottom - top});
        }
        show(menuName, left, down, width, height, paints);
    }

    void drawMenu(const WindowSize& window) {
        detailsArea_ = {};
        searchArea_ = {};
        Open& menu = open_.back();
        const auto all = choices(menu);
        menu.chosen = std::min(menu.chosen, all.empty() ? 0 : all.size() - 1);
        if (isTree(menu)) return drawTree(window, menu, all);
        if (menu.data.searches || (menu.data.tabs.size() > 1 && !menu.data.atSide) || std::any_of(menu.data.choices.begin(), menu.data.choices.end(), [](const MenuChoice& one) { return !one.path.empty() || one.details; })) return drawLists(window, menu, all);
        otherRows_.clear();
        tabs_.clear();
        const int pad = letters_, row = menu.data.atSide ? letters_ * 7 / 5 : letters_ * 2, high = row - (menu.data.atSide ? std::max(letters_ / 12, 1) : letters_ / 4), most = static_cast<int>(window.width * (menu.data.image ? besideImage : widestMenu)), large = menu.data.alone ? letters_ * 5 / 2 : letters_ * 3 / 2;
        const std::string title = written(menu.data.title), text = written(menu.data.text);
        int inside = letters_ * 12, top = pad;
        std::pair<int, int> titleSize{0, 0}, textSize{0, 0};
        if (!title.empty()) titleSize = painter().measure(title, theme_.font, large, most);
        if (!text.empty()) textSize = painter().measure(text, theme_.font, letters_, most);
        inside = std::max({inside, titleSize.first, textSize.first});
        // Lines that set something have their text at the left, and what it is now at the right.
        std::vector<std::string> values(all.size());
        int names = 0, things = 0;
        for (std::size_t i = 0; i < all.size(); ++i) {
            if (all[i].value) values[i] = all[i].value();
            const int wide = painter().measure(all[i].text, theme_.font, letters_).first + pad;
            if (!all[i].value) inside = std::max(inside, std::min(wide, most));
            else {
                names = std::max(names, wide);
                things = std::max(things, std::max(painter().measure(values[i], theme_.font, letters_).first + 3 * pad, letters_ * (all[i].typed ? 14 : 9)));
            }
        }
        inside = std::max(inside, std::min(names + things, most));
        // Tabs of a menu at the side are small, and it stays where it is for each of them.
        const bool tabbed = menu.data.atSide && menu.data.tabs.size() > 1;
        std::vector<int> tabWidths;
        if (tabbed) {
            int total = 0;
            for (const auto& one : menu.data.tabs) total += tabWidths.emplace_back(painter().measure(written(one), theme_.font, letters_).first + pad) + pad / 4;
            inside = std::max({inside, total - pad / 4, letters_ * 22});
        }
        int width = inside + 2 * pad;

        std::vector<Paint> paints(1);
        if (!title.empty()) {
            paints.push_back({Paint::Kind::text, pad, top, inside, titleSize.second, theme_.title, 1, nullptr, title, large, !menu.data.atBottom, true});
            top += titleSize.second + pad / 2;
        }
        if (!text.empty()) {
            paints.push_back({Paint::Kind::text, pad, top, inside, textSize.second, theme_.text, 1, nullptr, text, letters_, menu.data.alone, true});
            top += textSize.second + pad / 2;
        }
        const int fromLeft = letters_, fromTop = letters_ * 2;
        for (std::size_t i = 0, along = 0; i < tabWidths.size(); ++i) {
            const int from = pad + static_cast<int>(along);
            const bool now = i == menu.data.tab;
            paints.push_back({Paint::Kind::box, from, top, tabWidths[i], row, now ? theme_.chosen : theme_.button, 1});
            paints.push_back({Paint::Kind::text, from, top, tabWidths[i], row, now ? theme_.title : theme_.text, 1, nullptr, written(menu.data.tabs[i]), letters_, true});
            tabs_.push_back({{fromLeft + from, fromTop + top, tabWidths[i], row}, i});
            along += static_cast<std::size_t>(tabWidths[i] + pad / 4);
        }
        if (tabbed) top += row + pad / 2;
        // Long lists show the part around the choice.
        const std::size_t fits = std::min(all.size(), static_cast<std::size_t>(std::max((static_cast<int>(window.height * (menu.data.atSide ? tallestSide : tallestMenu)) - top - pad) / row, 1)));
        menu.first = std::min(menu.first, all.size() - fits);
        if (menu.chosen < menu.first) menu.first = menu.chosen;
        if (fits > 0 && menu.chosen >= menu.first + fits) menu.first = menu.chosen + 1 - fits;
        rows_.clear();
        backArrows_.clear();
        for (std::size_t i = menu.first; i < menu.first + fits; ++i) {
            const bool now = i == menu.chosen;
            paints.push_back({Paint::Kind::box, pad, top, inside, high, now ? theme_.chosen : theme_.button, 1});
            paints.push_back({Paint::Kind::text, pad + pad / 2, top, inside - pad, high, theme_.text, 1, nullptr, all[i].text, letters_, !menu.data.atBottom && !all[i].value});
            if (all[i].value) {
                const int from = pad + std::min(names, inside / 2), wide = inside - (from - pad), edge = std::max(letters_ / 8, 1);
                if (all[i].typed) {
                    paints.push_back({Paint::Kind::box, from, top + edge, wide - edge, high - 2 * edge, theme_.back, 1});
                    paints.push_back({Paint::Kind::text, from + pad / 2, top, wide - pad, high, theme_.text, 1, nullptr, now ? endOf(values[i] + "|", wide - pad) : values[i], letters_, false});
                } else {
                    paints.push_back({Paint::Kind::text, from + pad, top, wide - 2 * pad, high, theme_.title, 1, nullptr, values[i], letters_, true});
                    if (all[i].turned) {
                        paints.push_back({Paint::Kind::text, from, top, pad, high, theme_.text, 1, nullptr, "\xE2\x97\x84", letters_ * 2 / 3, true});
                        paints.push_back({Paint::Kind::text, from + wide - pad, top, pad, high, theme_.text, 1, nullptr, "\xE2\x96\xBA", letters_ * 2 / 3, true});
                        backArrows_[i] = {from - pad / 2, top, 2 * pad, high};
                    }
                }
            }
            rows_.push_back({{pad, top, inside, high}, i});
            top += row;
        }
        if (menu.first > 0) paints.push_back({Paint::Kind::text, width - pad, pad / 2, pad, row / 2, theme_.title, 1, nullptr, "\xE2\x96\xB2", letters_ * 2 / 3, true});
        if (menu.first + fits < all.size()) paints.push_back({Paint::Kind::text, width - pad, top - row / 2, pad, row / 2, theme_.title, 1, nullptr, "\xE2\x96\xBC", letters_ * 2 / 3, true});
        int height = top + pad * 3 / 4;
        // A picture has the left side, and everything else moves over.
        imageArea_ = {};
        if (const auto image = menu.data.image ? menu.data.image() : nullptr; image && image->width > 0 && image->height > 0) {
            const double scale = std::min(static_cast<double>(window.height * tallestMenu - 2 * pad) / image->height, static_cast<double>(window.width) * widestImage / image->width);
            const int wide = std::max(static_cast<int>(image->width * scale), 1), tall = std::max(static_cast<int>(image->height * scale), 1), over = wide + pad;
            for (auto& one : paints) one.left += over;
            for (auto& [area, index] : rows_) area.left += over;
            for (auto& [index, area] : backArrows_) area.left += over;
            width += over;
            height = std::max(height, tall + 2 * pad);
            imageArea_ = {(window.width - width) / 2 + pad, std::max((window.height - height) / 2, 0) + pad, wide, tall};
            showImage(menuImageName, image, imageArea_.left, imageArea_.top, wide, tall);
        }
        paints.front() = {Paint::Kind::box, 0, 0, width, height, theme_.back, theme_.solid};
        const int left = menu.data.atSide ? fromLeft : (window.width - width) / 2, down = tabbed ? fromTop : menu.data.atBottom ? window.height - height - letters_ : (window.height - height) / 2;
        show(menuName, left, std::max(down, 0), width, height, paints);
        for (auto& [area, index] : rows_) {
            area.left += left;
            area.top += std::max(down, 0);
        }
        for (auto& [index, area] : backArrows_) {
            area.left += left;
            area.top += std::max(down, 0);
        }
    }

    // ---- Reading ----

    static void named(const Section& section) {
        if (section.name.empty()) throw ProjectError(section.file, section.line, "This needs a name, such as [" + section.kind + " coins]");
    }

    Item readItem(const Section& section, const std::string& scene) const {
        named(section);
        Item item{.kind = section.kind, .name = section.name, .scene = scene, .line = section.line, .file = section.file};
        Fields fields(section);
        const bool button = item.kind == "button", bar = item.kind == "bar", image = item.kind == "image";
        item.text = fields.text("text", button ? section.name : "");
        item.shownWhen = fields.text("shown when", "");
        if (button) {
            item.commands = fields.text("do", "");
            item.menu = fields.text("menu", "");
            if (item.commands.empty()) throw ProjectError(section.file, section.line, "A button needs 'do', with the commands it is for, such as: do = close");
        }
        if (bar) {
            item.value = fields.text("value", section.name);
            item.most = fields.text("most", "100");
            item.width = fields.number("width", item.width);
        }
        if (image) {
            item.shows = fields.text("shows", "");
            if (item.shows.empty()) {
                item.picture = fields.text("picture", section.name + ".png");
                (void)assets_->picture(item.picture);
            }
        }
        if (item.kind == "text" && item.text.empty()) throw ProjectError(section.file, section.line, "This needs a 'text', such as: text = Coins: {coins}");
        if (const auto* setting = fields.find("place")) {
            const auto found = std::find(places.begin(), places.end(), lowercase(setting->value));
            std::string known;
            for (const char* place : places) known += (known.empty() ? "" : ", ") + std::string(place);
            if (found == places.end()) throw ProjectError(setting->file, setting->line, "'place' should be one of: " + known);
            item.place = static_cast<std::size_t>(found - places.begin());
        }
        item.size = fields.number("size", 1);
        if (item.size < 0.2 || item.size > 20 || item.width < 1 || item.width > 100) throw ProjectError(section.file, section.line, "'size' should be from 0.2 to 20, and 'width' from 1 to 100");
        if (fields.find("color")) item.color = fields.color("color", {});
        fields.finish();
        return item;
    }

    static NamedMenu readMenu(const Section& section, const std::string& scene) {
        named(section);
        NamedMenu menu{.name = section.name, .scene = scene};
        Fields fields(section);
        menu.title = fields.text("title", "");
        menu.text = fields.text("text", "");
        menu.pauses = fields.yes("pauses", true);
        menu.canClose = fields.yes("can close", true);
        menu.startsOpen = fields.yes("starts open", false);
        menu.key = lowercase(fields.text("key", ""));
        fields.finish();
        if (!menu.key.empty() && !isKey(menu.key)) throw ProjectError(section.file, section.line, "There is no key named '" + menu.key + "'");
        return menu;
    }

    GameTheme readTheme(const Section& section, GameTheme theme, std::string* painter) const {
        Fields fields(section);
        theme.font = fields.text("font", theme.font);
        theme.textSize = fields.number("text size", theme.textSize);
        theme.text = fields.color("text", theme.text);
        theme.title = fields.color("title", theme.title);
        theme.back = fields.color("back", theme.back);
        theme.button = fields.color("button", theme.button);
        theme.chosen = fields.color("chosen", theme.chosen);
        theme.solid = fields.number("solid", theme.solid);
        if (painter) *painter = fields.text("painter", *painter);
        fields.finish();
        if (theme.textSize < 0.3 || theme.textSize > 5 || theme.solid < 0 || theme.solid > 1) throw ProjectError(section.file, section.line, "'text size' should be from 0.3 to 5, and 'solid' from 0 to 1");
        if (painter && !painters_.has(*painter)) throw ProjectError(section.file, section.line, "There is no painter named '" + *painter + "'");
        return theme;
    }

    struct Drawn {
        std::shared_ptr<const Image> of; // what it was made from, for showImage
        std::string looks;
        std::shared_ptr<const Image> picture;
        int left = 0, top = 0;
        bool now = false;
    };

    PartShelf<Painter> painters_{"painter"};
    std::map<std::string, std::shared_ptr<const Image>> given_; // for each [image] with 'shows'
    std::unique_ptr<Painter> painter_;
    std::string painterName_ = "letters";
    std::vector<Item> items_;
    std::vector<NamedMenu> menus_;
    std::map<std::string, GameTheme> themes_; // by scene. Without a name is for the whole game
    GameTheme theme_;
    std::map<std::string, std::string> words_;
    std::string language_, gameLanguage_;
    std::string scene_;
    std::vector<Open> open_;
    mutable MenuData shownMenu_;
    std::deque<std::pair<std::string, double>> saying_; // with the seconds that are left
    std::map<std::string, Drawn> drawn_;
    std::vector<std::pair<Area, std::string>> buttons_; // on the screen, with their commands
    struct OtherRow {
        Area area;
        std::vector<std::string> path;
        std::size_t index = 0;
    };
    std::vector<OtherRow> otherRows_;                   // of the categories around the open one
    double waited_ = 0; // since the open menu was made again
    std::vector<std::pair<Area, std::size_t>> tabs_;
    std::vector<std::pair<Area, std::size_t>> rows_;    // of the open menu
    std::map<std::size_t, Area> backArrows_;            // of its lines that go on and back
    std::pair<std::size_t, std::size_t> lastChosen_{};
    Area searchArea_;
    bool canType_ = false;
    std::pair<double, double> pointed_{-1, -1};
    Area detailsArea_;                      // of the text at the side, likewise. Without any it is empty
    bool moreDetails_ = false;              // and whether some of it did not fit
    Area imageArea_;                        // of the picture in the open menu, on the screen
    std::string pullsWith_;                 // the mouse button that is down on it, or empty
    std::pair<double, double> pulled_{0, 0}; // where the mouse was then
    bool lent_ = false;
    bool settingsOpen_ = false;
    int letters_ = 16;
    Platform* platform_ = nullptr;
    Rendering* rendering_ = nullptr;
    Input* input_ = nullptr;
    Assets* assets_ = nullptr;
    Commands* commands_ = nullptr;
    ControlsMenu* controls_ = nullptr;
    GameParts* parts_ = nullptr;
    Project* project_ = nullptr;
    Subscription presses_, typed_;
};

} // namespace

bool isSought(const std::string& sought, const std::string& text) {
    const std::string all = lowercase(text);
    std::istringstream words(lowercase(sought));
    for (std::string word; words >> word;) {
        if (all.find(word) == std::string::npos) return false;
    }
    return true;
}

std::unique_ptr<Module> makeInterface() { return std::make_unique<InterfaceModule>(); }

} // namespace accursed
