// Made by AI
#include "accursed/guide/guide.hpp"

#include <algorithm>
#include <functional>
#include <map>
#include <set>
#include <utility>

#include "accursed/commands/commands.hpp"
#include "accursed/interface/interface.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/project/game_part.hpp"
#include "accursed/project/project.hpp"

namespace accursed {

namespace {

// ---- Numbers worth changing ----
constexpr double roundEvery = 1; // seconds in which every goal is looked at once, a few at a time
constexpr const char* menuName = "guide";
constexpr const char* saved = "guide";
constexpr const char* followedKey = "follows/"; // before the name, which no goal can have

std::vector<std::string> parts(const std::string& text, char between) {
    std::vector<std::string> all;
    for (std::size_t from = 0; from <= text.size();) {
        const auto to = std::min(text.find(between, from), text.size());
        if (const std::string one = trimmed(text.substr(from, to - from)); !one.empty()) all.push_back(one);
        from = to + 1;
    }
    return all;
}

// "# Title | usual | + good | - bad | |": each | is a new line, and = is an empty one.
std::vector<MenuDetail> linesOf(const std::string& text) {
    std::vector<MenuDetail> all;
    for (const auto& one : parts(text, '|')) {
        const auto after = [&] { return trimmed(one.substr(1)); };
        if (one == "=") all.push_back({MenuDetail::Look::usual, ""});
        else if (one.starts_with("# ")) all.push_back({MenuDetail::Look::title, after()});
        else if (one.starts_with("+ ")) all.push_back({MenuDetail::Look::good, after()});
        else if (one.starts_with("- ")) all.push_back({MenuDetail::Look::bad, after()});
        else all.push_back({MenuDetail::Look::usual, one});
    }
    return all;
}

struct Chapter {
    std::string name, title;
};
struct GoalKind {
    std::string name, title, when, gives;
    std::size_t chapter = 0;
    std::vector<std::string> after;
    std::vector<MenuDetail> text;
};
struct Page {
    std::string title, tab;
    std::vector<std::string> path;
    std::vector<MenuDetail> text;
};

class GuideModule final : public Module, public Guide, public GamePart {
public:
    ModuleInfo info() const override { return {"AI_accursed-guide", {0, 1}, {{"guide", {1, 0}}}, {{"commands", {1, 0}}, {"interface", {1, 7}}, {"game parts", {1, 2}}}}; }

    void start(Kernel& kernel) override {
        messages_ = &kernel.messages();
        commands_ = &kernel.get<Commands>();
        interface_ = &kernel.get<Interface>();
        parts_ = &kernel.get<GameParts>();
        parts_->add(*this);
        commands_->add({"guide", "guide: opens the book with goals and pages about the game", [this](const std::string&, const Doer&) { open(); }, {}});
        commands_->add({"reach goal", "reach goal <goal>: this [goal] is done", [this](const std::string& rest, const Doer&) { known(rest); reach(rest); }, [this](const std::string& rest) { known(rest); }});
        commands_->add({"follow goal", "follow goal <goal>: shows this [goal] on the screen, or none without a name", [this](const std::string& rest, const Doer&) { if (!rest.empty()) known(rest); follow(rest); }, [this](const std::string& rest) { if (!rest.empty()) known(rest); }});
        commands_->addReader([this](const std::string& name, const Doer&) -> std::optional<std::string> {
            if (goals_.empty()) return std::nullopt;
            if (name == "goal") {
                const GoalKind* goal = find(followed_);
                return goal ? interface_->translate(goal->title) : std::string();
            }
            if (name == "goals done") return std::to_string(done_.size());
            if (name == "goals") return std::to_string(goals_.size());
            if (name.starts_with("reached ") && find(name.substr(8))) return done_.contains(name.substr(8)) ? "yes" : "no";
            return std::nullopt;
        });
        kernel.provide<Guide>(*this);
    }
    void stop() noexcept override {
        parts_->remove(*this);
        chapters_.clear();
        goals_.clear();
        pages_.clear();
        leave();
    }

    // ---- The contract ----

    std::vector<Goal> goals() const override {
        std::vector<Goal> all;
        for (const auto& one : goals_) all.push_back({one.name, one.title, chapters_[one.chapter].name, done_.contains(one.name), isOpen(one)});
        return all;
    }
    const std::string& followed() const override { return followed_; }
    void follow(const std::string& goal) override {
        if (!goal.empty() && (!find(goal) || done_.contains(goal))) return;
        followed_ = goal;
    }
    void reach(const std::string& name) override {
        const GoalKind* goal = find(name);
        if (!project_ || !goal || !done_.insert(name).second) return;
        if (quiet_) ++before_;
        else interface_->say(interface_->translate("Goal reached") + ": " + interface_->translate(goal->title));
        if (!goal->gives.empty()) (void)commands_->run(goal->gives, doer());
        if (followed_ == name) followNext(*goal);
        messages_->publish(GoalReached{name});
    }
    void open() override {
        if (!project_ || (goals_.empty() && pages_.empty())) return;
        MenuData menu{.title = title_, .text = "", .choices = {}, .name = menuName};
        menu.searches = true;
        std::vector<std::string> tabs;
        if (!goals_.empty()) tabs.push_back(goalsTab_);
        for (const auto& page : pages_) {
            if (std::find(tabs.begin(), tabs.end(), page.tab) == tabs.end()) tabs.push_back(page.tab);
        }
        for (const auto& one : tabs) menu.tabs.push_back(interface_->translate(one));
        menu.refill = [this, tabs](MenuData& data) {
            const std::string& tab = tabs[std::min(data.tab, tabs.size() - 1)];
            data.choices.clear();
            data.text = goals_.empty() ? "" : std::to_string(done_.size()) + " / " + std::to_string(goals_.size());
            if (tab == goalsTab_) addGoals(data);
            for (const auto& page : pages_) {
                if (page.tab == tab) data.choices.push_back({.text = page.title, .chosen = {}, .closes = false, .path = page.path, .details = [this, &page] { return pageOf(page); }});
            }
        };
        interface_->open(std::move(menu));
    }

    // ---- As a part of the game ----

    std::vector<std::string> sections() const override { return {"guide", "chapter", "goal", "page"}; }

    void load(const GameData& game) override {
        std::string title = "Guide", goalsTab = "Goals", begins;
        std::vector<Chapter> chapters;
        std::vector<GoalKind> goals;
        std::vector<Page> pages;
        const auto wrong = [](const Section& section, const std::string& what) { throw ProjectError(section.file, section.line, what); };
        for (const auto& [scene, section] : game.others) {
            if (section.kind != "chapter") continue;
            if (section.name.empty()) wrong(section, "This needs a name, such as [chapter first days]");
            if (std::any_of(chapters.begin(), chapters.end(), [&section = section](const auto& one) { return one.name == section.name; })) wrong(section, "There is already a [chapter " + section.name + "]");
            Fields fields(section);
            chapters.push_back({section.name, fields.text("title", section.name)});
            fields.finish();
        }
        for (const auto& [scene, section] : game.others) {
            Fields fields(section);
            if (section.kind == "guide") {
                title = fields.text("title", title);
                goalsTab = fields.text("goals", goalsTab);
                begins = fields.text("begins with", "");
                fields.finish();
            } else if (section.kind == "goal") {
                if (section.name.empty() || section.name.find('/') != std::string::npos) wrong(section, "This needs a name without a /, such as [goal first tool]");
                if (std::any_of(goals.begin(), goals.end(), [&section = section](const auto& one) { return one.name == section.name; })) wrong(section, "There is already a [goal " + section.name + "]");
                GoalKind made{.name = section.name, .title = fields.text("title", section.name), .when = fields.text("done when", ""), .gives = fields.text("gives", "")};
                const std::string chapter = fields.text("chapter", "");
                const auto found = std::find_if(chapters.begin(), chapters.end(), [&](const auto& one) { return one.name == chapter; });
                if (found == chapters.end()) wrong(section, chapter.empty() ? "This needs a 'chapter', with the name of a [chapter]" : "There is no [chapter " + chapter + "]");
                made.chapter = static_cast<std::size_t>(found - chapters.begin());
                made.after = parts(fields.text("after", ""), ',');
                made.text = linesOf(fields.text("text", ""));
                fields.finish();
                goals.push_back(std::move(made));
            } else if (section.kind == "page") {
                if (section.name.empty()) wrong(section, "This needs a name, such as [page wolves]");
                Page made{.title = fields.text("title", section.name), .tab = fields.text("tab", "Pages"), .path = parts(fields.text("in", ""), '/'), .text = linesOf(fields.text("text", ""))};
                fields.finish();
                if (made.text.empty()) wrong(section, "This needs a 'text', with a | between its lines");
                pages.push_back(std::move(made));
            }
        }
        const auto knows = [&](const std::string& name) { return std::any_of(goals.begin(), goals.end(), [&](const auto& one) { return one.name == name; }); };
        for (const auto& [scene, section] : game.others) {
            if (section.kind == "guide" && !begins.empty() && !knows(begins)) wrong(section, "There is no [goal " + begins + "]");
            if (section.kind != "goal") continue;
            for (const auto& before : std::find_if(goals.begin(), goals.end(), [&section = section](const auto& one) { return one.name == section.name; })->after) {
                if (!knows(before)) wrong(section, "There is no [goal " + before + "]");
            }
        }
        title_ = title;
        goalsTab_ = goalsTab;
        begins_ = begins;
        chapters_ = std::move(chapters);
        goals_ = std::move(goals);
        pages_ = std::move(pages);
    }

    void check(const GameData& game) override {
        for (const auto& [scene, section] : game.others) {
            const GoalKind* goal = section.kind == "goal" ? find(section.name) : nullptr;
            if (!goal || goal->gives.empty()) continue;
            try {
                commands_->check(goal->gives);
            } catch (const CommandError& error) {
                throw ProjectError(section.file, section.line, error.what());
            }
        }
    }

    void enter(Project& project, const RunningScene& scene) override {
        project_ = &project;
        scene_ = scene.name;
        if (!began_) {
            began_ = true;
            followed_ = begins_;
            beginQuietly();
        }
    }
    void leave() override {
        project_ = nullptr;
        scene_.clear();
    }
    void save(SaveData& to) const override {
        if (goals_.empty()) return;
        auto& group = to[saved];
        for (const auto& name : done_) group[name] = "1";
        group[followedKey] = followed_;
    }
    void restore(const SaveData& from) override {
        done_.clear();
        failed_.clear();
        followed_ = begins_;
        began_ = true;
        if (const auto group = from.find(saved); group != from.end()) {
            for (const auto& [name, text] : group->second) {
                if (name == followedKey) followed_ = text;
                else if (find(name)) done_.insert(name);
            }
        }
        if (!find(followed_) || done_.contains(followed_)) followed_.clear();
        beginQuietly();
    }

    void tick(double seconds) override {
        if (!project_ || goals_.empty() || project_->paused() || project_->player() == 0) return;
        // A few at a time, so that many goals cost no more than one.
        looks_ += static_cast<double>(goals_.size()) * seconds / roundEvery;
        for (std::size_t many = 0; looks_ >= 1 && many < goals_.size(); ++many) {
            looks_ -= 1;
            const GoalKind& goal = goals_[next_];
            if (!goal.when.empty() && !done_.contains(goal.name) && isSo(goal)) reach(goal.name);
            if (++next_ < goals_.size()) continue;
            next_ = 0;
            if (!std::exchange(quiet_, false) || before_ == 0) continue;
            interface_->say(std::to_string(before_) + " " + interface_->translate("goals in your guide are done already"));
        }
        looks_ = std::min(looks_, 1.0);
    }

private:
    [[nodiscard]] Doer doer() const { return {scene_, project_ ? project_->player() : 0, 0}; }
    [[nodiscard]] const GoalKind* find(const std::string& name) const {
        const auto found = std::find_if(goals_.begin(), goals_.end(), [&](const auto& one) { return one.name == name; });
        return found == goals_.end() ? nullptr : &*found;
    }
    void known(const std::string& name) const {
        if (!find(name)) throw CommandError("There is no [goal " + name + "]");
    }
    [[nodiscard]] bool isOpen(const GoalKind& goal) const {
        return std::all_of(goal.after.begin(), goal.after.end(), [this](const auto& one) { return done_.contains(one); });
    }
    // What was done before somebody opened this world gets one line together.
    void beginQuietly() {
        quiet_ = true;
        before_ = 0;
        next_ = 0;
        looks_ = 0;
    }
    [[nodiscard]] bool isSo(const GoalKind& goal) {
        if (failed_.contains(goal.name)) return false;
        try {
            return commands_->isSo(goal.when, doer());
        } catch (const std::exception& error) {
            failed_.insert(goal.name);
            messages_->publish(CommandFailed{goal.when, "[goal " + goal.name + "]: " + error.what()});
            return false;
        }
    }
    // One that comes after it, or the next in its chapter, or nothing.
    void followNext(const GoalKind& last) {
        const auto pick = [&](const std::function<bool(const GoalKind&)>& fits) {
            const auto found = std::find_if(goals_.begin(), goals_.end(), [&](const GoalKind& one) { return !done_.contains(one.name) && isOpen(one) && fits(one); });
            return found == goals_.end() ? std::string() : found->name;
        };
        followed_ = pick([&](const GoalKind& one) { return one.chapter == last.chapter && std::find(one.after.begin(), one.after.end(), last.name) != one.after.end(); });
        if (followed_.empty()) followed_ = pick([&](const GoalKind& one) { return one.chapter == last.chapter; });
        if (followed_.empty()) followed_ = pick([&](const GoalKind& one) { return one.chapter > last.chapter; });
    }

    void addGoals(MenuData& data) {
        for (const auto& goal : goals_) {
            const auto all = std::count_if(goals_.begin(), goals_.end(), [&](const auto& one) { return one.chapter == goal.chapter; });
            const auto done = std::count_if(goals_.begin(), goals_.end(), [&](const auto& one) { return one.chapter == goal.chapter && done_.contains(one.name); });
            const bool is = done_.contains(goal.name);
            MenuChoice choice{.text = goal.title, .chosen = [this, name = goal.name] { follow(followed_ == name ? "" : name); }, .closes = false};
            choice.path = {interface_->translate(chapters_[goal.chapter].title) + "  " + std::to_string(done) + "/" + std::to_string(all)};
            choice.value = [this, name = goal.name, is] { return is ? interface_->translate("Done") : followed_ == name ? interface_->translate("Followed") : std::string(); };
            choice.dim = !is && !isOpen(goal);
            choice.details = [this, &goal] { return about(goal); };
            data.choices.push_back(std::move(choice));
        }
    }
    [[nodiscard]] std::vector<MenuDetail> translated(std::vector<MenuDetail> lines) const {
        for (auto& one : lines) one.text = interface_->translate(one.text);
        return lines;
    }
    [[nodiscard]] std::vector<MenuDetail> about(const GoalKind& goal) const {
        std::vector<MenuDetail> all{{MenuDetail::Look::title, interface_->translate(goal.title)}};
        for (auto& one : translated(goal.text)) all.push_back(std::move(one));
        all.push_back({MenuDetail::Look::usual, ""});
        if (done_.contains(goal.name)) all.push_back({MenuDetail::Look::good, interface_->translate("Done")});
        else if (followed_ == goal.name) all.push_back({MenuDetail::Look::good, interface_->translate("You follow this. Choose it again to stop")});
        else if (isOpen(goal)) all.push_back({MenuDetail::Look::usual, interface_->translate("Choose it to keep it on your screen")});
        for (const auto& before : goal.after) {
            if (!done_.contains(before)) all.push_back({MenuDetail::Look::bad, interface_->translate("First") + ": " + interface_->translate(find(before)->title)});
        }
        return all;
    }
    [[nodiscard]] std::vector<MenuDetail> pageOf(const Page& page) const {
        std::vector<MenuDetail> all{{MenuDetail::Look::title, interface_->translate(page.title)}};
        for (auto& one : translated(page.text)) all.push_back(std::move(one));
        return all;
    }

    MessageBus* messages_ = nullptr;
    Commands* commands_ = nullptr;
    Interface* interface_ = nullptr;
    GameParts* parts_ = nullptr;
    Project* project_ = nullptr;
    std::string scene_;

    std::string title_, goalsTab_, begins_;
    std::vector<Chapter> chapters_;
    std::vector<GoalKind> goals_;
    std::vector<Page> pages_;

    std::set<std::string> done_, failed_;
    std::string followed_;
    bool began_ = false, quiet_ = false;
    int before_ = 0;       // goals that were done when the world was opened
    double looks_ = 0;     // goals to look at now
    std::size_t next_ = 0; // the next one of them
};

} // namespace

std::unique_ptr<Module> makeGuide() { return std::make_unique<GuideModule>(); }

} // namespace accursed
