// Made by AI
#include "accursed/names/names.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>
#include <optional>
#include <string>

#include "accursed/commands/commands.hpp"
#include "accursed/controls/controls.hpp"
#include "accursed/input/input.hpp"
#include "accursed/interface/interface.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/network/network.hpp"
#include "accursed/physics/physics.hpp"
#include "accursed/platform/platform.hpp"
#include "accursed/project/project.hpp"
#include "accursed/rendering/letters.hpp"
#include "accursed/rendering/rendering.hpp"
#include "accursed/world/world_module.hpp"

namespace accursed {

namespace {

// ---- Numbers worth changing ----
constexpr double textPart = 1.0 / 38; // of the height of the picture
constexpr int smallestText = 15;      // pixels
constexpr double box = 0.6;           // how dark the box behind it is, from 0 to 1
constexpr double above = 0.25;        // meters over its head
constexpr double looksEvery = 0.1;    // seconds between two looks for what the player can use
constexpr double lingers = 0.35;      // seconds that it stays after the mouse has left, so that it does not flicker
constexpr Color usualColor{0.95f, 0.95f, 0.93f}, angryColor{1.0f, 0.55f, 0.45f}, playerColor{1.0f, 0.84f, 0.43f}, useColor{0.72f, 0.9f, 1.0f};

struct NamesKind {
    double reach = 40; // meters
    bool keys = true;  // above what the player can use
};

// "AI_web_spider 3" is called "Web spider".
std::string readable(std::string name) {
    if (name.starts_with("AI_")) name.erase(0, 3);
    if (const auto space = name.rfind(' '); space != std::string::npos && space + 1 < name.size() && std::all_of(name.begin() + static_cast<std::ptrdiff_t>(space) + 1, name.end(), [](unsigned char c) { return std::isdigit(c); })) name.erase(space);
    std::replace(name.begin(), name.end(), '_', ' ');
    if (!name.empty()) name.front() = static_cast<char>(std::toupper(static_cast<unsigned char>(name.front())));
    return name;
}

Image namePicture(const std::string& text, int height, Color color) {
    const LetterStyle style{.size = height};
    const int edge = height / 2;
    Image image{std::min(measureLetters(text, style).first, 1600) + 2 * edge, height * 3 / 2, {}};
    const auto letters = drawLetters(text, style, {.width = image.width, .height = image.height, .middle = true});
    image.pixels.resize(letters.size() * 4);
    for (std::size_t i = 0; i < letters.size(); ++i) {
        const double ink = letters[i] / 255.0, whole = ink + box * (1 - ink);
        std::uint8_t* pixel = &image.pixels[i * 4];
        for (const float part : {color.red, color.green, color.blue}) *pixel++ = static_cast<std::uint8_t>(std::lround(255 * part * ink / whole));
        *pixel = static_cast<std::uint8_t>(std::lround(255 * whole));
    }
    return image;
}

class NamesModule final : public Module, public Names, public GamePart {
public:
    ModuleInfo info() const override {
        return {"AI_accursed-names", {0, 2}, {{"names", {1, 3}}}, {{"platform", {1, 0}}, {"commands", {1, 0}}, {"world", {1, 0}}, {"physics", {1, 6}}, {"rendering", {1, 13}}, {"input", {1, 0}}, {"interface", {1, 0}}, {"network", {1, 0}}, {"game parts", {1, 2}}}};
    }

    void start(Kernel& kernel) override {
        platform_ = &kernel.get<Platform>();
        world_ = &kernel.get<World>();
        physics_ = &kernel.get<Physics>();
        rendering_ = &kernel.get<Rendering>();
        input_ = &kernel.get<Input>();
        interface_ = &kernel.get<Interface>();
        commands_ = &kernel.get<Commands>();
        network_ = &kernel.get<Network>();
        parts_ = &kernel.get<GameParts>();
        parts_->add(*this);
        kernel.provide<Names>(*this);
    }

    void stop() noexcept override {
        parts_->remove(*this);
        kind_.reset();
        titles_.clear();
        name_ = use_ = {};
        project_ = nullptr;
    }

    const ShownName& shown() const override { return shown_; }
    const std::string& usable() const override { return usable_; }
    void setName(ObjectId object, const std::string& name) override {
        if (name.empty()) own_.erase(object);
        else own_[object] = name;
    }

    // ---- As a part of the game ----

    std::vector<std::string> sections() const override { return {"names"}; }
    std::string titleOf(const std::string& object) const override {
        const auto title = titles_.find(scene_ + "/" + object);
        return interface_->translate(title == titles_.end() ? readable(object) : title->second);
    }

    std::vector<std::string> objectSettings() const override { return {"title"}; }

    void load(const GameData& game) override {
        std::optional<NamesKind> kind;
        for (const auto& [scene, section] : game.others) {
            if (section.kind != "names") continue;
            if (kind) throw ProjectError(section.file, section.line, "There can only be one [names]");
            Fields fields(section);
            kind = NamesKind{.reach = fields.number("reach", NamesKind{}.reach), .keys = fields.yes("keys", true)};
            fields.finish();
            if (kind->reach < 1 || kind->reach > 200) throw ProjectError(section.file, section.line, "'reach' should be from 1 to 200 meters");
        }
        std::map<std::string, std::string> titles;
        for (const auto& [name, scene] : game.scenes) {
            for (const auto& object : scene.objects) {
                Section own = othersOf(object);
                Fields fields(own);
                if (std::string title = fields.text("title", ""); !title.empty()) titles[name + "/" + object.name] = std::move(title);
            }
        }
        kind_ = kind;
        titles_ = std::move(titles);
    }

    void enter(Project& project, const RunningScene& scene) override {
        project_ = &project;
        scene_ = scene.name;
        hide();
    }
    void leave() override {
        own_.clear();
        hide();
        project_ = nullptr;
    }

    void tick(double seconds) override {
        if (!kind_ || !project_) return;
        const Scene* scene = world_->findScene(scene_);
        const bool away = !scene || project_->paused() || interface_->menu();
        if (away) return hide();
        lookForUse(seconds);
        if (const ObjectId found = pointedAt(*scene); found != 0) {
            left_ = lingers;
            if (found != shown_.object) shown_ = {found, nameOf(found)};
        } else {
            left_ -= seconds;
        }
        if (shown_.object != 0 && (left_ <= 0 || shown_.text.empty() || !scene->has(shown_.object))) hideName();
        // Both in one line when they are about the same creature.
        const bool same = canUse_ && canUse_->object != 0 && canUse_->object == shown_.object;
        if (shown_.object != 0) {
            Vec3 head = scene->placement(shown_.object).position;
            if (physics_->hasBody(scene_, shown_.object)) head.y += physics_->body(scene_, shown_.object).size.y / 2;
            draw(name_, "AI_names", head, same ? key() + shown_.text : shown_.text, colorOf(shown_.object));
        }
        if (canUse_ && !same) draw(use_, "AI_names_use", canUse_->top, usable_, useColor);
        else take(use_, "AI_names_use");
    }

private:
    struct Label {
        std::shared_ptr<const Image> picture;
        std::string drawn;
    };

    void lookForUse(double seconds) {
        if (!kind_->keys || (looks_ -= seconds) > 0) return;
        looks_ = looksEvery;
        canUse_ = project_->usable();
        usable_.clear();
        if (!canUse_) return;
        std::string title;
        if (canUse_->object != 0) {
            title = nameOf(canUse_->object);
        } else if (!canUse_->title.empty()) {
            title = interface_->translate(canUse_->title);
        } else if (!canUse_->item.empty()) {
            title = commands_->read("title of " + canUse_->item, {scene_, project_->player(), 0}).value_or("");
        }
        usable_ = key() + (title.empty() ? interface_->translate(readable(canUse_->name)) : title);
    }
    // "[X] ", or nothing when no key is set.
    [[nodiscard]] std::string key() const {
        for (const auto& action : input_->actions()) {
            if (action.name == "use" && !action.keys.empty()) return "[" + titleOfKey(action.keys.front()) + "] ";
        }
        return "";
    }

    [[nodiscard]] ObjectId pointedAt(const Scene& scene) const {
        const auto pointer = input_->pointer();
        const ObjectId player = project_->player();
        if (!pointer || player == 0 || !scene.has(player)) return 0;
        const Sight sight = rendering_->sightAt(pointer->x, pointer->y);
        ObjectId found = 0;
        if (scene.environment().space->limit(Vec3{0, 0, 1}).z == 0) {
            for (const ObjectId id : physics_->bodiesIn(scene_, {sight.from.x, sight.from.y, -0.1}, {sight.from.x, sight.from.y, 0.1})) {
                if (id != player && !nameOf(id).empty()) found = id;
            }
        } else if (const auto first = physics_->firstHit(scene_, sight.from, sight.direction, 200, player)) found = first->object;
        if (found == 0 || !scene.has(found)) return 0;
        const Vec3 a = scene.placement(found).position, b = scene.placement(player).position;
        return std::hypot(a.x - b.x, a.y - b.y, a.z - b.z) <= kind_->reach && !nameOf(found).empty() ? found : 0;
    }

    // Creatures and other players have one. Other things only with a title of their own.
    [[nodiscard]] std::string nameOf(ObjectId object) const {
        for (const auto& one : network_->players()) {
            if (network_->figure(one.number) == object) return one.name;
        }
        if (const auto own = own_.find(object); own != own_.end()) return own->second;
        const PlacedObject* placed = placedAt(object);
        if (!placed) return "";
        if (const auto title = titles_.find(scene_ + "/" + placed->data->name); title != titles_.end()) return interface_->translate(title->second);
        return placed->data->npc ? interface_->translate(readable(placed->data->name)) : "";
    }
    [[nodiscard]] const PlacedObject* placedAt(ObjectId object) const {
        const auto& all = project_->objects();
        const auto found = std::find_if(all.begin(), all.end(), [&](const PlacedObject& one) { return one.id == object; });
        return found == all.end() ? nullptr : &*found;
    }
    [[nodiscard]] Color colorOf(ObjectId object) const {
        const PlacedObject* placed = placedAt(object);
        return !placed || !placed->data->npc ? playerColor : placed->data->chases > 0 ? angryColor : usualColor;
    }

    void draw(Label& label, const std::string& layer, Vec3 top, const std::string& text, Color color) {
        const WindowSize size = platform_->windowSize();
        top.y += above;
        const auto pixel = rendering_->pixelOf(top);
        if (!pixel || size.height <= 0) return take(label, layer);
        const int height = std::max(smallestText, static_cast<int>(size.height * textPart));
        if (const std::string looks = std::to_string(height) + text + std::to_string(color.green); !label.picture || looks != label.drawn) label = {std::make_shared<const Image>(namePicture(text, height, color)), looks};
        const Image& picture = *label.picture;
        const int left = static_cast<int>(std::lround(pixel->first)) - picture.width / 2, high = static_cast<int>(std::lround(pixel->second)) - picture.height;
        rendering_->setPicture(layer, label.picture, std::clamp(left, 0, std::max(size.width - picture.width, 0)), std::clamp(high, 0, std::max(size.height - picture.height, 0)));
    }
    void take(Label& label, const std::string& layer) {
        if (label.picture) rendering_->setPicture(layer, nullptr, 0, 0);
        label = {};
    }
    void hideName() {
        take(name_, "AI_names");
        shown_ = {};
        left_ = 0;
    }
    void hide() {
        hideName();
        take(use_, "AI_names_use");
        canUse_.reset();
        usable_.clear();
        looks_ = 0;
    }

    std::map<ObjectId, std::string> own_; // names that were given to one object
    Platform* platform_ = nullptr;
    World* world_ = nullptr;
    Physics* physics_ = nullptr;
    Rendering* rendering_ = nullptr;
    Input* input_ = nullptr;
    Interface* interface_ = nullptr;
    Commands* commands_ = nullptr;
    Network* network_ = nullptr;
    GameParts* parts_ = nullptr;
    Project* project_ = nullptr;
    std::string scene_;
    std::optional<NamesKind> kind_;
    std::map<std::string, std::string> titles_; // by scene/object
    ShownName shown_;
    double left_ = 0; // seconds that it still stays
    std::optional<Usable> canUse_;
    std::string usable_;
    double looks_ = 0; // seconds until it looks again
    Label name_, use_;
};

} // namespace

std::unique_ptr<Module> makeNames() { return std::make_unique<NamesModule>(); }

} // namespace accursed
