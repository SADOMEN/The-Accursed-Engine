// Made by AI
// Turns keys, mouse buttons and controllers into actions such as "jump".

#include "accursed/input/input.hpp"

#include <algorithm>
#include <set>
#include <utility>

#include "accursed/kernel/kernel.hpp"

namespace accursed {

namespace {

// ---- Numbers worth changing ----
constexpr double pressedFrom = 0.5;  // how far a stick or trigger has to go to count as pressed
constexpr double pressedUntil = 0.4; // and to come back. A little less, so it does not flicker
constexpr DeviceId perReader = 100;  // the most controllers one reader can have

class InputModule final : public Module, public Input {
public:
    InputModule() { readers_.add("controllers", makeControllerReader); }

    ModuleInfo info() const override { return {"AI_accursed-input", {0, 1}, {{"input", {1, 1}}}, {{"platform", {1, 6}}}}; }

    void start(Kernel& kernel) override {
        kernel_ = &kernel;
        platform_ = &kernel.get<Platform>();
        for (const auto& name : readers_.names()) reading_.push_back(readers_.make(name));
        auto& messages = kernel.messages();
        subscriptions_.push_back(messages.subscribe<KeyChanged>([this](const KeyChanged& change) {
            meet(change.device);
            set({change.key, change.device}, change.down ? 1 : 0);
        }));
        subscriptions_.push_back(messages.subscribe<MouseMoved>([this](const MouseMoved& moved) {
            if (!holds_) pointer_ = Pointer{moved.x + 0.5, moved.y + 0.5};
        }));
        subscriptions_.push_back(messages.subscribe<MouseButtonChanged>([this](const MouseButtonChanged& change) {
            if (!holds_) pointer_ = Pointer{change.x + 0.5, change.y + 0.5};
            set({change.button == MouseButton::left ? "mouse left" : change.button == MouseButton::right ? "mouse right" : "mouse middle", change.device}, change.down ? 1 : 0);
        }));
        subscriptions_.push_back(messages.subscribe<MouseWheelTurned>([this](const MouseWheelTurned& wheel) {
            const Press press{wheel.steps > 0 ? "wheel up" : "wheel down", unknownDevice};
            set(press, 1);
            set(press, 0);
        }));
        kernel.provide<Input>(*this);
    }

    void update(double) override {
        std::map<Press, double> now;
        // Controllers do not belong to a window, so another program must be able to use them.
        if (platform_->focused()) {
            for (std::size_t i = 0; i < reading_.size(); ++i) {
                for (const auto& one : reading_[i]->read()) {
                    const DeviceId device = firstController + static_cast<DeviceId>(i) * perReader + one.number;
                    pads_.insert(device);
                    for (const auto& [key, amount] : one.keys) now[{key, device}] = amount;
                }
            }
        }
        std::vector<Press> gone;
        for (const auto& [press, state] : states_) {
            if (press.second >= firstController && !now.contains(press)) gone.push_back(press);
        }
        for (const auto& press : gone) set(press, 0);
        for (const auto& [press, amount] : now) set(press, amount);
    }

    void stop() noexcept override {
        subscriptions_.clear();
        reading_.clear();
        states_.clear();
        pads_.clear();
        numbers_.clear();
        pointer_.reset();
        onlyPresses_ = holds_ = false;
        kernel_ = nullptr;
    }

    void setAction(GameAction action) override {
        if (action.name.empty()) throw InputError("An action needs a name");
        checkKeys(action.keys);
        const auto same = std::find_if(actions_.begin(), actions_.end(), [&](const GameAction& other) { return other.name == action.name; });
        if (same == actions_.end()) actions_.push_back(std::move(action));
        else *same = std::move(action);
    }

    std::vector<GameAction> actions() const override {
        std::vector<GameAction> all = actions_;
        for (auto& action : all) action.keys = keysOf(action);
        return all;
    }

    double amount(const std::string& name, DeviceId device) const override {
        const GameAction* action = find(name);
        if (!action || onlyPresses_) return 0;
        double most = 0;
        for (const auto& key : keysOf(*action)) {
            const std::string base = keyboardOf(key).second;
            for (auto at = states_.lower_bound({base, 0}); at != states_.end() && at->first.first == base; ++at) {
                if (!at->second.spent && doneWith(key, at->first) && (device == anyDevice || device == at->first.second)) most = std::max(most, at->second.amount);
            }
        }
        return most;
    }

    bool held(const std::string& action, DeviceId device) const override { return amount(action, device) >= pressedFrom; }

    void setKeys(const std::string& action, std::vector<std::string> keys) override {
        if (!find(action)) throw InputError("There is no action named '" + action + "'");
        checkKeys(keys);
        letGo();
        changes_[action] = std::move(keys);
    }
    void resetKeys(const std::string& action) override {
        letGo();
        changes_.erase(action);
    }
    const std::map<std::string, std::vector<std::string>>& changes() const override { return changes_; }

    void setKeyboards(std::vector<std::string> marks) override { keyboards_ = std::move(marks); }
    const std::vector<std::string>& keyboards() const override { return keyboards_; }

    bool setDefaultKeyboard(DeviceId device) override {
        const int number = numberOf(device);
        if (number == 0) return false;
        letGo();
        std::swap(keyboards_.front(), keyboards_[static_cast<std::size_t>(number - 1)]);
        return true;
    }

    void onlyPresses(bool on) override {
        if (on == onlyPresses_) return;
        letGo();
        onlyPresses_ = on;
    }

    bool givesActions() const override { return !onlyPresses_; }

    std::optional<Pointer> pointer() const override { return pointer_; }
    void setPointer(Pointer pointer) override { pointer_ = pointer; }
    void holdPointer(std::optional<Pointer> at) override {
        if (at) pointer_ = at;
        if (at.has_value() == holds_) return;
        holds_ = at.has_value();
        platform_->holdPointer(holds_);
    }

    std::vector<Device> devices() const override {
        std::vector<Device> all = platform_->devices();
        for (auto& device : all) {
            if (const int number = numberOf(device.id); number > 0) device.name = "keyboard " + std::to_string(number);
        }
        int count = 0;
        for (const DeviceId pad : pads_) all.push_back({pad, "controller " + std::to_string(++count), ""});
        return all;
    }
    PartShelf<ControllerReader>& controllers() override { return readers_; }

private:
    using Press = std::pair<std::string, DeviceId>; // a key of one device
    struct State {
        double amount = 0;
        bool down = false;
        bool spent = false; // does nothing until it is let go
    };

    static void checkKeys(const std::vector<std::string>& keys) {
        for (const auto& key : keys) {
            if (!isKey(key)) throw InputError("There is no key named '" + key + "'");
        }
    }

    [[nodiscard]] const GameAction* find(const std::string& name) const {
        const auto found = std::find_if(actions_.begin(), actions_.end(), [&](const GameAction& action) { return action.name == name; });
        return found == actions_.end() ? nullptr : &*found;
    }

    [[nodiscard]] const std::vector<std::string>& keysOf(const GameAction& action) const {
        const auto changed = changes_.find(action.name);
        return changed == changes_.end() ? action.keys : changed->second;
    }

    // Which keyboard it is, or 0 when it is none or not known.
    [[nodiscard]] int numberOf(DeviceId device) const {
        const auto found = numbers_.find(device);
        if (found == numbers_.end()) return 0;
        const auto at = std::find(keyboards_.begin(), keyboards_.end(), found->second);
        return at == keyboards_.end() ? 0 : static_cast<int>(at - keyboards_.begin()) + 1;
    }

    // Gives a keyboard its number the first time it is used.
    void meet(DeviceId device) {
        if (device == unknownDevice) return;
        if (!numbers_.contains(device)) {
            for (const auto& one : platform_->devices()) {
                if (one.id == device) numbers_[device] = one.mark.empty() ? one.name : one.mark;
            }
        }
        const auto mark = numbers_.find(device);
        if (mark != numbers_.end() && std::find(keyboards_.begin(), keyboards_.end(), mark->second) == keyboards_.end()) keyboards_.push_back(mark->second);
    }

    [[nodiscard]] std::string exactly(const Press& press) const {
        const int number = numberOf(press.second);
        return number > 0 ? "kb_" + std::to_string(number) + "-" + press.first : press.first;
    }

    // Whether a press is of this key. The exact key wins over the one that is for any keyboard.
    [[nodiscard]] bool doneWith(const std::string& key, const Press& press) const {
        const std::string exact = exactly(press);
        if (key == exact) return true;
        return key == press.first && std::none_of(actions_.begin(), actions_.end(), [&](const GameAction& action) {
            const auto& keys = keysOf(action);
            return std::find(keys.begin(), keys.end(), exact) != keys.end();
        });
    }
    [[nodiscard]] bool doneWith(const GameAction& action, const Press& press) const {
        const auto& keys = keysOf(action);
        return std::any_of(keys.begin(), keys.end(), [&](const std::string& key) { return doneWith(key, press); });
    }

    // Whether another key of the same device already does the action.
    [[nodiscard]] bool doneBy(const GameAction& action, const Press& except) const {
        return std::any_of(states_.begin(), states_.end(), [&](const auto& entry) {
            const auto& [press, state] = entry;
            return press.second == except.second && press.first != except.first && state.down && !state.spent && doneWith(action, press);
        });
    }

    [[nodiscard]] std::vector<std::string> actionsOf(const Press& press) const {
        std::vector<std::string> names;
        for (const auto& action : actions_) {
            if (doneWith(action, press) && !doneBy(action, press)) names.push_back(action.name);
        }
        return names;
    }

    // Listeners may change keys or open a menu, so everything is worked out before they are told.
    void set(const Press& press, double amount) {
        State& state = states_[press];
        const bool was = state.down, spent = state.spent;
        state.amount = amount;
        state.down = amount >= (was ? pressedUntil : pressedFrom);
        const bool down = state.down;
        if (!down) state.spent = false;
        if (amount == 0) states_.erase(press);
        if (down == was) return;
        const bool acts = !spent && !onlyPresses_;
        const std::vector<std::string> names = acts ? actionsOf(press) : std::vector<std::string>{};
        const std::string exact = exactly(press);
        kernel_->messages().publish(InputPress{press.first, exact, down, press.second});
        for (const auto& name : names) kernel_->messages().publish(ActionChanged{name, down, exact, press.second});
    }

    // Ends every action now. What is still held has to be pressed again.
    void letGo() {
        std::vector<ActionChanged> ended;
        for (auto& [press, state] : states_) {
            if (state.spent) continue;
            if (state.down && !onlyPresses_) {
                for (const auto& name : actionsOf(press)) ended.push_back({name, false, exactly(press), press.second});
            }
            state.spent = true;
        }
        for (const auto& one : ended) kernel_->messages().publish(one);
    }

    Kernel* kernel_ = nullptr;
    Platform* platform_ = nullptr;
    PartShelf<ControllerReader> readers_{"controller reader"};
    std::vector<std::unique_ptr<ControllerReader>> reading_;
    std::vector<GameAction> actions_;
    std::map<std::string, std::vector<std::string>> changes_;
    std::map<Press, State> states_;
    std::vector<std::string> keyboards_;       // the mark of each, in the order of their numbers
    std::map<DeviceId, std::string> numbers_;  // the mark of each keyboard that was used
    std::set<DeviceId> pads_;
    std::optional<Pointer> pointer_;
    bool onlyPresses_ = false, holds_ = false;
    std::vector<Subscription> subscriptions_;
};

} // namespace

std::unique_ptr<Module> makeInput() { return std::make_unique<InputModule>(); }

} // namespace accursed