// Made by AI
#include <algorithm>
#include <cmath>
#include <map>
#include <random>
#include <sstream>

#include "accursed/birthdays/birthdays.hpp"
#include "accursed/commands/commands.hpp"
#include "accursed/families/families.hpp"
#include "accursed/interface/interface.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/network/network.hpp"
#include "accursed/people/people.hpp"
#include "accursed/project/game_part.hpp"
#include "accursed/project/project.hpp"
#include "accursed/project/text_file.hpp"
#include "accursed/world/world_module.hpp"

namespace accursed {

namespace {

// ---- Numbers worth changing ----
constexpr double looksEvery = 1.5;    // seconds between two looks at how old everybody is
constexpr double dayWithout = 1200;   // seconds of a day in games without a [day]
constexpr double here = 90;           // blocks to the middle of the village of the player
constexpr int grownUp = 18;
constexpr const char* wish = "wish birthday";

std::vector<std::string> lines(const std::string& text) {
    std::vector<std::string> all;
    std::istringstream from(text);
    for (std::string one; std::getline(from, one, '|');) {
        if (one = trimmed(one); !one.empty()) all.push_back(one);
    }
    return all;
}

struct BirthdaysKind { // [birthdays]
    bool there = false;
    std::string file;
    int line = 0;
    int year = 10;               // days
    double childYears = 1;       // years each day, until they are grown up
    int oldest = 95;             // years
    double hearts = 8, mood = 25, gift = 15; // for wishing them well, and for a present on that day
    std::vector<std::string> says, thanks, anniversary;
    std::string whenWished;      // commands for the player
};

class BirthdaysModule final : public Module, public Birthdays, public GamePart, public TalkPart {
public:
    ModuleInfo info() const override {
        return {"AI_accursed-birthdays", {0, 1}, {{"birthdays", {1, 0}}},
                {{"world", {1, 0}}, {"commands", {1, 0}}, {"interface", {1, 0}}, {"network", {1, 3}}, {"people", {1, 4}}, {"families", {1, 2}}, {"game parts", {1, 2}}}};
    }

    void start(Kernel& kernel) override {
        world_ = &kernel.get<World>();
        commands_ = &kernel.get<Commands>();
        interface_ = &kernel.get<Interface>();
        network_ = &kernel.get<Network>();
        people_ = &kernel.get<People>();
        families_ = &kernel.get<Families>();
        parts_ = &kernel.get<GameParts>();
        parts_->add(*this);
        people_->addPart(*this);
        // The names of those in the village of the player whose birthday it is, or "none".
        commands_->addReader([this](const std::string& name, const Doer& doer) -> std::optional<std::string> {
            if (!kind_.there) return std::nullopt;
            if (name == "birthday") {
                const auto person = people_->who(doer.object);
                return person && isToday(person->id) ? "yes" : "no";
            }
            if (name != "birthdays") return std::nullopt;
            return names_.empty() ? "none" : names_;
        });
        kernel.provide<Birthdays>(*this);
    }
    void stop() noexcept override {
        people_->removePart(*this);
        parts_->remove(*this);
        kind_ = {};
        project_ = nullptr;
        forget();
    }

    bool isToday(const std::string& person) const override { return kind_.there && today_ > 0 && (today_ + phase(person)) % kind_.year == 0; }

    // ---- As a part of the game ----

    std::vector<std::string> sections() const override { return {"birthdays"}; }

    void load(const GameData& game) override {
        BirthdaysKind kind;
        for (const auto& [scene, section] : game.others) {
            if (section.kind != "birthdays") continue;
            const auto wrong = [&section = section](const std::string& what) { throw ProjectError(section.file, section.line, what); };
            if (kind.there) wrong("There is more than one [birthdays]");
            Fields fields(section);
            const auto number = [&](const std::string& key, double usual, double least, double most) {
                const double value = fields.number(key, usual);
                if (!(value >= least && value <= most)) wrong("'" + key + "' should be from " + textOf(least) + " to " + textOf(most));
                return value;
            };
            kind.there = true;
            kind.file = section.file;
            kind.line = section.line;
            kind.year = static_cast<int>(number("year", kind.year, 1, 100000));
            kind.childYears = number("children grow", kind.childYears, 0, 100);
            kind.oldest = static_cast<int>(number("oldest", kind.oldest, 18, 200));
            kind.hearts = number("hearts", kind.hearts, 0, 100);
            kind.mood = number("mood", kind.mood, 0, 100);
            kind.gift = number("gift hearts", kind.gift, 0, 100);
            kind.says = lines(fields.text("says", ""));
            kind.thanks = lines(fields.text("thanks", ""));
            kind.anniversary = lines(fields.text("anniversary says", ""));
            kind.whenWished = fields.text("when wished", "");
            fields.finish();
            if (kind.thanks.empty()) wrong("Say what they answer when one wishes them well, such as: thanks = You remembered!");
        }
        kind_ = std::move(kind);
    }
    void check(const GameData&) override {
        if (kind_.whenWished.empty()) return;
        try {
            commands_->check(kind_.whenWished);
        } catch (const std::exception& problem) {
            throw ProjectError(kind_.file, kind_.line, problem.what());
        }
    }
    void enter(Project& project, const RunningScene& scene) override {
        project_ = &project;
        scene_ = scene.name;
        forget();
    }
    void leave() override {
        forget();
        project_ = nullptr;
        scene_.clear();
    }

    // Ages are not saved: they follow from the day.
    void save(SaveData& to) const override {
        if (guest() || !kind_.there) return;
        for (const auto& [who, day] : done_) to["birthdays"][who] = std::to_string(day);
        for (const auto& [who, day] : weddings_) to["birthdays"]["wed/" + who] = std::to_string(day);
    }
    void restore(const SaveData& from) override {
        done_.clear();
        weddings_.clear();
        const auto found = from.find("birthdays");
        if (found == from.end()) return;
        for (const auto& [key, value] : found->second) {
            const auto day = static_cast<long long>(std::clamp(numberIn(value).value_or(0), 0.0, 1e12));
            if (key.starts_with("wed/")) weddings_[key.substr(4)] = day;
            else done_[key] = day;
        }
    }

    void tick(double seconds) override {
        if (!kind_.there || !project_ || project_->paused()) return;
        time_ += seconds;
        if ((untilLook_ -= seconds) > 0) return;
        untilLook_ = looksEvery;
        const auto told = commands_->read("day number", {});
        today_ = std::max(static_cast<long long>(told ? numberIn(*told).value_or(0) : time_ / dayWithout), 0LL);
        std::erase_if(done_, [&](const auto& one) { return one.second != today_; });
        for (const auto& id : people_->villages()) {
            const auto village = people_->village(id);
            if (!village) continue;
            for (const auto& person : village->people) {
                if (!families_->raises(person.id)) (void)people_->setAge(person.id, ageOf(person));
                if (!guest()) lookAtWedding(person);
            }
        }
        names_ = namesHere();
    }

    // ---- As a part of talking ----

    std::optional<Answer> given(const Person&, const std::string&, const std::string&) override { return std::nullopt; }
    void took(const Person& person, const std::string& player, const std::string&) override {
        if (!kind_.there || !(isToday(person.id) || isAnniversary(person, player)) || !once("gift/" + person.id + "/" + player)) return;
        people_->addHeartsFor(person.id, player, kind_.gift);
        people_->cheerOne(person.id, kind_.mood);
    }
    std::optional<Answer> asked(const Person& person, const std::string& player, const std::string& what) override {
        if (!kind_.there || what != wish) return std::nullopt;
        if (isToday(person.id) && once("wish/" + person.id + "/" + player)) {
            people_->addHeartsFor(person.id, player, kind_.hearts);
            people_->cheerOne(person.id, kind_.mood);
        }
        return Answer{pick(kind_.thanks)};
    }
    std::vector<std::string> greets(const Person& person, const std::string& player) override {
        if (!kind_.there) return {};
        if (isToday(person.id)) return kind_.says;
        return isAnniversary(person, player) ? kind_.anniversary : std::vector<std::string>{};
    }
    std::vector<Choice> choices(const Person& person) override {
        // On a guest, what was wished today is only known here.
        if (!isToday(person.id) || wished_[person.id] == today_ || done_.contains("wish/" + person.id + "/")) return {};
        Choice made{.title = interface_->translate("Happy birthday!"), .asks = wish};
        made.here = [this, id = person.id] {
            for (const auto& [object, one] : people_->here()) {
                if (one.id != id) continue;
                wished_[id] = today_;
                people_->ask(object, wish);
                if (!kind_.whenWished.empty()) (void)commands_->run(kind_.whenWished, {scene_, project_->player(), object});
                return;
            }
        };
        return {made};
    }
    std::string about(const Person& person) override { return isToday(person.id) ? interface_->translate("It is their birthday today") : ""; }

private:
    [[nodiscard]] bool guest() const { return network_->role() == NetworkRole::guest; }
    void forget() {
        done_.clear();
        weddings_.clear();
        wished_.clear();
        names_.clear();
        today_ = 0;
        time_ = untilLook_ = 0;
    }
    std::string pick(const std::vector<std::string>& all) { return all.empty() ? "" : all[std::uniform_int_distribution<std::size_t>(0, all.size() - 1)(random_)]; }
    // True for the first time today.
    bool once(const std::string& what) { return done_.emplace(what, today_).second; }

    // The day of the year on which somebody was born, counted back from its end.
    [[nodiscard]] long long phase(const std::string& person) const {
        std::uint32_t seed = 97;
        for (const char c : person) seed = seed * 31 + static_cast<unsigned char>(c);
        return static_cast<long long>((seed ^ (seed >> 13)) % static_cast<std::uint32_t>(kind_.year));
    }
    // One year more on each birthday. Children grow faster than that.
    [[nodiscard]] int ageOf(const Person& person) const {
        const auto birthdays = [&](long long day) { return static_cast<int>((day + phase(person.id)) / kind_.year); };
        const int first = person.startAge;
        if (first >= grownUp) return std::max(first, std::min(first + birthdays(today_), kind_.oldest));
        const double young = grownUp - first, years = static_cast<double>(today_) * kind_.childYears;
        if (years < young) return first + static_cast<int>(years);
        const auto since = static_cast<long long>(std::ceil(young / kind_.childYears));
        return std::min(grownUp + birthdays(today_) - birthdays(since), kind_.oldest);
    }

    void lookAtWedding(const Person& person) {
        const Relatives own = families_->of(person.id);
        if (own.bond != "married" || !own.partner.starts_with("@")) return (void)weddings_.erase(person.id);
        weddings_.try_emplace(person.id, today_);
    }
    [[nodiscard]] bool isAnniversary(const Person& person, const std::string& player) const {
        const auto found = weddings_.find(person.id);
        return found != weddings_.end() && today_ > found->second && (today_ - found->second) % kind_.year == 0 && families_->of(person.id).partner == "@" + player;
    }
    [[nodiscard]] std::string namesHere() {
        const Scene* scene = world_->findScene(scene_);
        const ObjectId player = project_->player();
        if (!scene || player == 0 || !scene->has(player)) return "";
        const auto village = people_->villageAt(scene->placement(player).position, here);
        std::string all;
        for (const auto& person : village ? village->people : std::vector<Person>{}) {
            if (isToday(person.id)) all += (all.empty() ? "" : ", ") + person.first;
        }
        return all;
    }

    World* world_ = nullptr;
    Commands* commands_ = nullptr;
    Interface* interface_ = nullptr;
    Network* network_ = nullptr;
    People* people_ = nullptr;
    Families* families_ = nullptr;
    GameParts* parts_ = nullptr;
    Project* project_ = nullptr;

    BirthdaysKind kind_;
    std::string scene_, names_;
    long long today_ = 0;
    double time_ = 0, untilLook_ = 0;
    std::map<std::string, long long> done_;     // "wish" or "gift", the person and the player, and the day
    std::map<std::string, long long> weddings_; // of those who are married to a player
    std::map<std::string, long long> wished_;   // by the player of this computer
    std::mt19937 random_{std::random_device{}()};
};

} // namespace

std::unique_ptr<Module> makeBirthdays() { return std::make_unique<BirthdaysModule>(); }

} // namespace accursed
