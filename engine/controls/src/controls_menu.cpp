// Made by AI
#include "accursed/controls/controls.hpp"

#include <algorithm>
#include <initializer_list>
#include <optional>

#include "accursed/input/input.hpp"
#include "accursed/kernel/kernel.hpp"

namespace accursed {

namespace {

constexpr int smallestText = 13, biggestText = 26; // pixels
constexpr double heightPart = 0.94;                // of the window, for the whole menu
constexpr const char* opens = "settings";          // the action that opens the menu
constexpr const char* pictureName = "controls menu";

class ControlsMenuModule final : public Module, public ControlsMenu {
public:
    ModuleInfo info() const override {
        return {"AI_accursed-controls", {0, 1}, {{"controls", {1, 1}}}, {{"input", {1, 0}}, {"platform", {1, 5}}, {"rendering", {1, 8}}}};
    }

    void start(Kernel& kernel) override {
        input_ = &kernel.get<Input>();
        platform_ = &kernel.get<Platform>();
        rendering_ = &kernel.get<Rendering>();
        kernel_ = &kernel;
        presses_ = kernel.messages().subscribe<InputPress>([this](const InputPress& press) {
            if (open_ && press.down) this->press(press);
        });
        actions_ = kernel.messages().subscribe<ActionChanged>([this](const ActionChanged& change) {
            if (change.down && change.action == opens) open(true);
        });
        kernel.provide<ControlsMenu>(*this);
    }

    void update(double) override {
        if (open_) {
            const auto pointer = input_->pointer();
            const std::pair<double, double> at = pointer ? std::pair{pointer->x, pointer->y} : std::pair{-1.0, -1.0};
            if (at != pointed_ && !waiting_ && !asking_) {
                if (const auto row = rowAt(at)) chosen_ = *row;
            }
            pointed_ = at;
            draw();
        } else if (picture_) {
            rendering_->setPicture(pictureName, nullptr, 0, 0);
            picture_.reset();
        }
    }

    void stop() noexcept override {
        presses_.reset();
        actions_.reset();
        picture_.reset();
        open_ = waiting_ = asking_ = false;
        rendering_ = nullptr;
    }

    void open(bool shown) override {
        if (shown == open_) return;
        open_ = shown;
        waiting_ = asking_ = false;
        chosen_ = first_ = 0;
        message_.clear();
        drawn_.clear();
        input_->onlyPresses(shown);
        const auto pointer = input_->pointer();
        if (pointer) pointed_ = {pointer->x, pointer->y};
    }
    bool isOpen() const override { return open_; }
    void askForKeyboard() override {
        open(true);
        asking_ = true;
    }
    void setMore(std::string title, std::function<void()> chosen) override {
        more_ = std::move(title);
        chooseMore_ = std::move(chosen);
        const std::size_t before = more_.empty() ? 0 : 1;
        moreRow = more_.empty() ? 1000000 : 1;
        quitRow = 1 + before;
        keyboardRow = 2 + before;
        fullRow = 3 + before;
        firstAction = 4 + before;
    }

private:
    // The first rows. Then come the actions, and one row to reset everything.
    static constexpr std::size_t backRow = 0;
    std::size_t moreRow = 1000000, quitRow = 1, keyboardRow = 2, fullRow = 3, firstAction = 4;

    [[nodiscard]] std::vector<GameAction> listed() const {
        std::vector<GameAction> all = input_->actions();
        std::erase_if(all, [](const GameAction& action) { return action.title.empty(); });
        return all;
    }

    void press(const InputPress& press) {
        const std::string& key = press.key;
        if (asking_) {
            // A controller or a keyboard that Windows cannot tell apart goes on without an answer.
            const bool keyboard = std::find(keyboardKeys().begin(), keyboardKeys().end(), key) != keyboardKeys().end();
            if (keyboard || isControllerKey(key)) {
                if (keyboard) (void)input_->setDefaultKeyboard(press.device);
                open(false);
            }
            return;
        }
        if (waiting_) {
            waiting_ = false;
            if (key == "escape") message_ = "Nothing changed";
            else if (chosen_ != keyboardRow) bind(press);
            else if (input_->setDefaultKeyboard(press.device)) message_ = "That is your default keyboard now, KB_1";
            else message_ = "That is not a keyboard that can be told apart";
            return;
        }
        message_ = "You pressed " + titleOfKey(press.exact);
        const std::vector<GameAction> all = listed();
        const std::size_t count = all.size() + firstAction + 1;
        const bool onAction = chosen_ >= firstAction && chosen_ < firstAction + all.size();
        const auto is = [&](std::initializer_list<const char*> keys) { return std::find(keys.begin(), keys.end(), key) != keys.end(); };
        if (is({"up", "pad up", "pad left stick up", "wheel up"})) chosen_ = (chosen_ + count - 1) % count;
        else if (is({"down", "pad down", "pad left stick down", "wheel down"})) chosen_ = (chosen_ + 1) % count;
        else if (is({"escape", "pad b", "pad start"})) open(false);
        else if (is({"backspace", "pad y"}) && onAction) {
            input_->resetKeys(all[chosen_ - firstAction].name);
            message_ = all[chosen_ - firstAction].title + " has its usual keys again";
        } else if (is({"enter", "pad a"})) choose(all);
        else if (key == "mouse left") {
            const auto pointer = input_->pointer();
            const auto row = pointer ? rowAt({pointer->x, pointer->y}) : std::nullopt;
            if (row) {
                chosen_ = *row;
                choose(all);
            }
        }
    }

    void choose(const std::vector<GameAction>& all) {
        if (chosen_ == backRow) open(false);
        else if (chosen_ == moreRow) {
            open(false);
            if (const auto chosen = chooseMore_) chosen();
        }
        else if (chosen_ == quitRow) {
            open(false);
            kernel_->messages().publish(ActionChanged{"quit", true, "", unknownDevice});
            kernel_->messages().publish(ActionChanged{"quit", false, "", unknownDevice});
        } else if (chosen_ == fullRow) {
            platform_->setFullScreen(!platform_->fullScreen());
            message_.clear();
        } else if (chosen_ == keyboardRow) {
            waiting_ = true;
            message_ = "Press any key on the keyboard that should be KB_1";
        } else if (chosen_ < firstAction + all.size()) {
            waiting_ = true;
            message_ = "Press the new key or button for: " + all[chosen_ - firstAction].title;
        } else {
            const auto changed = input_->changes(); // a copy, because it shrinks
            for (const auto& [action, keys] : changed) input_->resetKeys(action);
            message_ = "Every action has its usual keys again";
        }
    }
    // A new key replaces those of the same kind, so an action keeps its controller button when
    // it gets another key of the keyboard. With more than one keyboard, it is for that one only.
    void bind(const InputPress& press) {
        const std::string key = input_->keyboards().size() > 1 ? press.exact : press.key;
        const std::vector<GameAction> every = input_->actions();
        const GameAction wanted = listed().at(chosen_ - firstAction);
        std::string taken;
        for (const auto& other : every) {
            if (other.name == wanted.name || std::find(other.keys.begin(), other.keys.end(), key) == other.keys.end()) continue;
            if (other.name == opens && other.keys.size() == 1) {
                message_ = titleOfKey(key) + " opens this menu, so it cannot do something else";
                return;
            }
            std::vector<std::string> left = other.keys;
            std::erase(left, key);
            input_->setKeys(other.name, left);
            const std::string title = other.title.empty() ? other.name : other.title;
            taken = left.empty() ? ". " + title + " has no key now" : ". It is no longer for: " + title;
        }
        std::vector<std::string> keys = wanted.keys;
        std::erase_if(keys, [&](const std::string& old) { return isControllerKey(old) == isControllerKey(key); });
        keys.insert(isControllerKey(key) ? keys.end() : keys.begin(), key);
        input_->setKeys(wanted.name, keys);
        message_ = wanted.title + " is now " + titleOfKey(key) + taken;
    }

    [[nodiscard]] static std::string titlesOf(const std::vector<std::string>& keys, bool controller) {
        std::string text;
        for (const auto& key : keys) {
            if (isControllerKey(key) == controller) text += (text.empty() ? "" : ", ") + titleOfKey(key);
        }
        return text.empty() ? "-" : text;
    }

    // Fits the menu in the window, with as many rows as there is room for.
    void place(std::size_t count) {
        const WindowSize size = platform_->windowSize();
        const double height = size.height * heightPart;
        text_ = std::clamp(static_cast<int>(height / (static_cast<double>(count) + 3) * 5 / 8), smallestText, biggestText);
        while (text_ > 8 && menuWidth(text_) > size.width) --text_;
        fits_ = std::min(count, static_cast<std::size_t>(std::max(static_cast<int>(height) / menuLine(text_) - 3, 1)));
        chosen_ = std::min(chosen_, count - 1);
        first_ = std::min(first_, count - fits_);
        if (chosen_ < first_) first_ = chosen_;
        if (chosen_ >= first_ + fits_) first_ = chosen_ + 1 - fits_;
        left_ = std::max((size.width - menuWidth(text_)) / 2, 0);
        top_ = std::max((size.height - menuLine(text_) * (static_cast<int>(fits_) + 3)) / 2, 0);
    }

    [[nodiscard]] std::optional<std::size_t> rowAt(std::pair<double, double> at) const {
        const double line = menuLine(text_), y = at.second - top_ - line;
        if (at.first < left_ || at.first > left_ + menuWidth(text_) || y < 0 || y >= line * static_cast<double>(fits_)) return std::nullopt;
        return first_ + static_cast<std::size_t>(y / line);
    }

    void draw() {
        const std::vector<GameAction> all = listed();
        const std::size_t count = asking_ ? 3 : all.size() + firstAction + 1;
        place(count);
        MenuLook look;
        if (asking_) {
            look.title = "Which keyboard is your default?";
            look.columns = false;
            look.rows = {{"There is more than one keyboard on this computer.", "", ""},
                         {"Press any key on the one you want to be your default. It becomes KB_1.", "", ""},
                         {"The other ones can then have keys of their own, such as KB_2-S.", "", ""}};
            look.help = "You can change this later in the settings. Escape opens them.";
        } else {
            look.title = "Settings";
            for (std::size_t i = first_; i < first_ + fits_; ++i) {
                const std::size_t action = i - firstAction; // only used for rows that are one
                const bool waits = waiting_ && i == chosen_;
                if (i == backRow) look.rows.push_back({"Back to the game", "", ""});
                else if (i == moreRow) look.rows.push_back({more_, "", ""});
                else if (i == quitRow) look.rows.push_back({"Quit", "", ""});
                else if (i == keyboardRow) look.rows.push_back({"Default keyboard", input_->keyboards().size() > 1 ? "KB_1 of " + std::to_string(input_->keyboards().size()) : "KB_1", "", waits});
                else if (i == fullRow) look.rows.push_back({"Full screen", platform_->fullScreen() ? "On (F11)" : "Off (F11)", ""});
                else if (action < all.size()) look.rows.push_back({all[action].title, titlesOf(all[action].keys, false), titlesOf(all[action].keys, true), waits});
                else look.rows.push_back({"Reset all keys", "", ""});
            }
            look.chosen = chosen_ - first_;
            look.above = first_ > 0;
            look.below = first_ + fits_ < count;
            look.message = message_;
            look.help = waiting_ ? "Escape: change nothing" : "Enter or A: choose      Backspace or Y: usual keys      Escape or B: back";
        }
        std::string looks = std::to_string(text_) + "|" + std::to_string(look.chosen) + "|" + std::to_string(first_) + "|" + message_ + "|" + look.help;
        for (const auto& row : look.rows) looks += "|" + row.title + "|" + row.keys + "|" + row.pad;
        if (looks != drawn_ || !picture_) {
            picture_ = std::make_shared<const Image>(menuPicture(look, text_));
            drawn_ = std::move(looks);
        }
        rendering_->setPicture(pictureName, picture_, left_, top_);
    }

    Input* input_ = nullptr;
    Platform* platform_ = nullptr;
    Rendering* rendering_ = nullptr;
    Kernel* kernel_ = nullptr;
    bool open_ = false;
    bool waiting_ = false; // for the key that the chosen row asks for
    bool asking_ = false;  // for the default keyboard, before the game starts
    std::size_t chosen_ = 0, first_ = 0, fits_ = 1;
    int text_ = smallestText, left_ = 0, top_ = 0;
    std::pair<double, double> pointed_{-1, -1};
    std::string message_, drawn_, more_;
    std::function<void()> chooseMore_;
    std::shared_ptr<const Image> picture_;
    Subscription presses_, actions_;
};

} // namespace

std::string titleOfKey(const std::string& key) {
    if (const auto [keyboard, plain] = keyboardOf(key); keyboard > 0) return "KB_" + std::to_string(keyboard) + "-" + titleOfKey(plain);
    if (key == "mouse left") return "Left mouse button";
    if (key == "mouse middle") return "Middle mouse button";
    if (key == "mouse right") return "Right mouse button";
    std::string title = key;
    if (title.starts_with("pad ")) {
        title.erase(0, 4);
        if (title == "up" || title == "down" || title == "left" || title == "right") title = "D-pad " + title;
    } else if (title == "up" || title == "down" || title == "left" || title == "right") title += " arrow";
    if (!title.empty() && title[0] >= 'a' && title[0] <= 'z') title[0] = static_cast<char>(title[0] - 'a' + 'A');
    return title;
}

std::unique_ptr<Module> makeControlsMenu() { return std::make_unique<ControlsMenuModule>(); }

} // namespace accursed