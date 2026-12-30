// Made by AI
#include "accursed/attributes/attributes.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

#include "accursed/commands/commands.hpp"
#include "accursed/gameplay/gameplay.hpp"
#include "accursed/interface/interface.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/project/project.hpp"

namespace accursed {

namespace {

// ---- Numbers worth changing ----
constexpr double slowest = 0.1, fastest = 10; // times the usual speed or jump, whatever the attributes say

// One [movement]: values with percent that players walk faster, or jump off the ground faster.
struct MovementKind {
    std::string faster, jumps;
};

class AttributesModule final : public Module, public Attributes, public GamePart {
public:
    ModuleInfo info() const override {
        return {"AI_accursed-attributes", {0, 1}, {{"attributes", {1, 0}}},
                {{"commands", {1, 0}}, {"game parts", {1, 0}}, {"interface", {1, 2}}, {"gameplay", {1, 4}}}};
    }

    void start(Kernel& kernel) override {
        interface_ = &kernel.get<Interface>();
        commands_ = &kernel.get<Commands>();
        gameplay_ = &kernel.get<Gameplay>();
        parts_ = &kernel.get<GameParts>();
        parts_->add(*this);
        commands_->add({"attributes", "attributes: shows what the player can do, in numbers", [this](const std::string&, const Doer&) { open(); }, [](const std::string& rest) {
            if (!rest.empty()) throw CommandError("This stands alone");
        }});
        kernel.provide<Attributes>(*this);
    }
    void stop() noexcept override {
        parts_->remove(*this);
        project_ = nullptr;
        all_.clear();
        movement_ = {};
    }

    // ---- The contract ----

    const std::vector<AttributeKind>& all() const override { return all_; }
    std::string shown(const AttributeKind& kind) const override {
        if (!kind.shows.empty()) return commands_->fill(kind.shows, doer());
        const double number = std::round(gameplay_->value(kind.name) * 100) / 100;
        return (kind.adds && number >= 0 ? "+" : "") + textOf(number) + interface_->translate(kind.unit);
    }

    void open() override {
        if (all_.empty()) throw CommandError("This game has no [attribute]");
        MenuData menu{.title = interface_->translate("Attributes")};
        for (const auto& kind : all_) {
            MenuChoice line{interface_->translate(kind.title), {}, false};
            line.path = {interface_->translate(kind.group)};
            line.value = [this, kind] { return shown(kind); };
            line.details = [this, kind] {
                std::vector<MenuDetail> lines{{MenuDetail::Look::title, interface_->translate(kind.title)}, {MenuDetail::Look::good, shown(kind)}};
                if (!kind.text.empty()) lines.push_back({MenuDetail::Look::usual, interface_->translate(kind.text)});
                return lines;
            };
            menu.choices.push_back(std::move(line));
        }
        interface_->open(std::move(menu));
    }

    // ---- As a part of the game ----

    std::vector<std::string> sections() const override { return {"attribute", "movement"}; }

    void load(const GameData& game) override {
        std::vector<AttributeKind> all;
        std::optional<MovementKind> movement;
        const auto& values = gameplay_->values();
        for (const auto& [scene, section] : game.others) {
            if (section.kind != "attribute" && section.kind != "movement") continue;
            const auto wrong = [&section = section](const std::string& problem) { throw ProjectError(section.file, section.line, problem); };
            Fields fields(section);
            if (section.kind == "movement") {
                if (movement) wrong("There can only be one [movement]");
                movement = MovementKind{.faster = fields.text("faster", ""), .jumps = fields.text("jumps", "")};
                for (const auto& name : {movement->faster, movement->jumps}) {
                    if (!name.empty() && !values.contains(name)) wrong("There is no [value " + name + "]");
                }
            } else {
                if (section.name.empty()) wrong("This needs the name of a value, such as [attribute strength]");
                AttributeKind made{.name = section.name, .title = fields.text("title", section.name), .text = fields.text("text", ""), .group = fields.text("group", "Other"),
                                   .unit = fields.text("unit", ""), .shows = fields.text("shows", "")};
                if (made.shows.empty()) {
                    if (!values.contains(made.name)) wrong("There is no [value " + made.name + "]. Add one, or say what it 'shows', such as: shows = {most health}");
                    made.adds = values.at(made.name).start == 0;
                }
                if (std::any_of(all.begin(), all.end(), [&](const AttributeKind& one) { return one.name == made.name; })) wrong("There are two of these named '" + made.name + "'");
                all.push_back(std::move(made));
            }
            fields.finish();
        }
        all_ = std::move(all);
        movement_ = movement.value_or(MovementKind{});
    }
    void check(const GameData&) override {}

    void enter(Project& project, const RunningScene&) override { project_ = &project; }
    void leave() override {
        if (project_) project_->setStride(1, 1);
        project_ = nullptr;
    }
    void tick(double) override {
        if (!project_) return;
        const auto times = [this](const std::string& name) { return name.empty() ? 1.0 : std::clamp(1 + gameplay_->value(name) / 100, slowest, fastest); };
        project_->setStride(times(movement_.faster), times(movement_.jumps));
    }

private:
    [[nodiscard]] Doer doer() const { return {project_ ? project_->currentScene() : "", project_ ? project_->player() : 0, 0}; }

    Interface* interface_ = nullptr;
    Commands* commands_ = nullptr;
    Gameplay* gameplay_ = nullptr;
    GameParts* parts_ = nullptr;
    Project* project_ = nullptr;
    std::vector<AttributeKind> all_;
    MovementKind movement_;
};

} // namespace

std::unique_ptr<Module> makeAttributes() { return std::make_unique<AttributesModule>(); }

} // namespace accursed
