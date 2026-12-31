// Made by AI
#include "accursed/holding/holding.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <map>
#include <numbers>
#include <optional>
#include <set>
#include <sstream>
#include <utility>
#include <vector>

#include "accursed/animation/animation.hpp"
#include "accursed/blocks/blocks.hpp"
#include "accursed/commands/commands.hpp"
#include "accursed/equipment/equipment.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/magic/magic.hpp"
#include "accursed/platform/platform.hpp"
#include "accursed/project/assets.hpp"
#include "accursed/project/project.hpp"
#include "accursed/rendering/rendering.hpp"
#include "accursed/rigging/rigging.hpp"
#include "accursed/tools/tools.hpp"
#include "accursed/world/geometry.hpp"
#include "accursed/world/world_module.hpp"

namespace accursed {

namespace {

using geometry::combine;
using geometry::plus;
using geometry::Rotation;
using geometry::rotation;
using geometry::times;

// ---- Numbers worth changing ----
constexpr double blockSize = 0.28;       // of a block in a hand, in meters
constexpr Vec3 beforeHand{0, -0.06, -0.16}; // where a block is, compared with other things
constexpr double plainSpell = 0.16;      // of a spell that has no [held]
constexpr double swings = 38, swingsEach = 0.32; // degrees that a tool swings while it digs, and seconds for one time
constexpr double ownEyes = 0.5;          // how large things are in first person, where they are close
constexpr double shoulderAside = 0.4, shoulderDown = -0.42, shoulderBack = -0.12; // of the own arms in first person, compared with the eyes
constexpr Vec3 armFrom{0.3, -0.23, -0.45}; // where such an arm begins when nothing is in the hand, so that the fist is in view
constexpr double armRests = 70, armFollows = 0.5; // degrees an arm is raised when it does nothing there, and how much of a blow things in the hand go along with
constexpr double armReaches = 0.22, armInward = 0.3; // meters, for a blow that is straight ahead, and that goes to the middle
constexpr std::size_t longestHeld = 1000;

std::vector<std::string> namesIn(const std::string& text) {
    std::vector<std::string> all;
    std::istringstream pieces(text);
    for (std::string piece; std::getline(pieces, piece, ',');) {
        if (const std::string name = trimmed(piece); !name.empty()) all.push_back(name);
    }
    return all;
}

// Where something can be. The order is that of the settings below.
enum Spot { mainHand, offHand, mainSpell, offSpell, book, page, spots };
const std::array<std::string, spots> spotNames{"main hand", "off hand", "main spell", "off spell", "book", "page"};
// In first person, compared with the eyes: to the right, up, and back.
const std::array<Vec3, spots> beforeEyes{{{0.44, -0.34, -0.75}, {-0.44, -0.34, -0.75}, {0.33, -0.2, -0.8}, {-0.33, -0.2, -0.8}, {0, -0.36, -0.75}, {0, -0.24, -1}}};

// One [held]: how an item or the spells of a school look.
struct HeldKind {
    std::vector<std::string> items, schools;
    std::vector<LookPart> parts;
    Vec3 place;
    Turn turn;
    double spins = 0, bobs = 0; // degrees a second, and meters
    double light = 0;           // meters
    bool floats = false;        // before the chest instead of in the hand
    bool takesColor = false;    // of the spell
    bool glows = false;
    Color color{1, 1, 1};
};
// The [holding] of a game.
struct HoldingKind {
    bool there = false;
    // Joints. Models name their sides as somebody sees them who stands before them, so the right hand is on the left arm.
    std::string right = "left arm", left = "right arm", chest = "torso";
    std::array<Vec3, spots> places{{{0, -0.6, -0.08}, {0, -0.6, -0.08}, {0, -0.55, -0.38}, {0, -0.55, -0.38}, {0, 0.42, -0.5}, {0, 0.5, -0.9}}};
};

struct Thing {
    ObjectId object = 0;
    std::optional<HeldKind> kind; // or empty for a block
    Look look;
    bool small = false; // as in first person
};
struct Holder {
    std::string text;
    std::map<int, Thing> things;
};

class HoldingModule final : public Module, public Holding, public GamePart {
public:
    ModuleInfo info() const override {
        return {"AI_accursed-holding", {0, 1}, {{"holding", {1, 2}}},
                {{"platform", {1, 0}}, {"world", {1, 0}}, {"rendering", {1, 7}}, {"rigging", {1, 3}}, {"animation", {1, 1}}, {"blocks", {1, 1}}, {"assets", {1, 0}}, {"game parts", {1, 2}}, {"magic", {1, 1}}, {"equipment", {1, 0}}, {"tools", {1, 0}}, {"commands", {1, 0}}}};
    }

    void start(Kernel& kernel) override {
        platform_ = &kernel.get<Platform>();
        world_ = &kernel.get<World>();
        rendering_ = &kernel.get<Rendering>();
        rigging_ = &kernel.get<Rigging>();
        animation_ = &kernel.get<Animation>();
        blocks_ = &kernel.get<Blocks>();
        assets_ = &kernel.get<Assets>();
        magic_ = &kernel.get<Magic>();
        equipment_ = &kernel.get<Equipment>();
        tools_ = &kernel.get<Tools>();
        commands_ = &kernel.get<Commands>();
        messages_ = &kernel.messages();
        parts_ = &kernel.get<GameParts>();
        parts_->add(*this);
        kernel.provide<Holding>(*this);
    }
    void stop() noexcept override {
        parts_->remove(*this);
        holders_.clear();
        swinging_.clear();
        kinds_.clear();
        creatures_.clear();
        held_.clear();
        useMade(nullptr, nullptr);
        project_ = nullptr;
    }

    // ---- The contract ----

    const std::string& held() const override { return held_; }
    void show(ObjectId object, const std::string& held) override {
        if (!kind_.there || object == 0 || held.size() > longestHeld) return;
        Scene* now = scene();
        if (!now || !now->has(object)) return;
        Holder& holder = holders_[object];
        if (holder.text == held) return;
        drop(holder);
        holder.text = held;
        std::istringstream pieces(held);
        for (std::string piece; std::getline(pieces, piece, ';');) {
            const auto is = piece.find('=');
            const auto spot = std::find(spotNames.begin(), spotNames.end(), piece.substr(0, is));
            if (is == std::string::npos || spot == spotNames.end()) continue;
            const int at = static_cast<int>(spot - spotNames.begin());
            if (!holder.things.contains(at)) take(holder, at, piece.substr(is + 1));
        }
        for (auto& [spot, thing] : holder.things) put(object, spot, thing);
    }
    void swing(ObjectId object, bool now) override {
        if (now) swinging_.insert(object);
        else swinging_.erase(object);
    }
    bool armed(ObjectId object) const override {
        const auto found = holders_.find(object);
        return found != holders_.end() && found->second.things.contains(mainHand);
    }
    bool knows(const std::string& held) const override { return kinds_.contains(held); }
    int shown() const override {
        std::size_t all = 0;
        for (const auto& [object, holder] : holders_) all += holder.things.size();
        return static_cast<int>(all);
    }
    void useMade(std::function<std::string(const std::string&)> shapeOf, std::function<std::optional<MadeLook>(const std::string&)> lookOf) override {
        shapeOf_ = std::move(shapeOf);
        madeLook_ = std::move(lookOf);
    }

    // ---- As a part of the game ----

    std::vector<std::string> sections() const override { return {"holding", "held"}; }
    std::vector<std::string> objectSettings() const override {
        std::vector<std::string> all;
        for (const auto& name : spotNames) all.push_back("holds " + name);
        return all;
    }

    void load(const GameData& game) override {
        HoldingKind kind;
        std::map<std::string, HeldKind> kinds;
        std::map<std::pair<std::string, std::string>, std::string> creatures;
        for (const auto& [scene, section] : game.others) {
            if (section.kind != "holding" && section.kind != "held") continue;
            const auto wrong = [&section = section](const std::string& problem) { throw ProjectError(section.file, section.line, problem); };
            Fields fields(section);
            if (section.kind == "holding") {
                if (kind.there) wrong("There can only be one [holding]");
                kind.there = true;
                kind.right = fields.text("main hand", kind.right);
                kind.left = fields.text("off hand", kind.left);
                kind.chest = fields.text("chest", kind.chest);
                kind.places[mainHand] = kind.places[offHand] = fields.vector("place in hand", kind.places[mainHand]);
                kind.places[mainSpell] = kind.places[offSpell] = fields.vector("place of spells", kind.places[mainSpell]);
                kind.places[book] = fields.vector("place of book", kind.places[book]);
                kind.places[page] = fields.vector("place of page", kind.places[page]);
            } else {
                if (section.name.empty() || section.name.find_first_of("=;,|/") != std::string::npos) wrong("This needs a name without = ; , | and /, such as [held sword]");
                if (kinds.contains(section.name)) wrong("There are two of these named '" + section.name + "'");
                kinds[section.name] = read(section, fields, game);
            }
            fields.finish();
        }
        if (!kinds.empty()) kind.there = true;
        for (const auto& [name, scene] : game.scenes) {
            for (const auto& object : scene.objects) {
                const Section section = othersOf(object);
                Fields fields(section);
                std::string all;
                for (const auto& spot : spotNames) {
                    const std::string what = fields.text("holds " + spot, "");
                    if (what.empty()) continue;
                    if (!kinds.contains(what)) throw ProjectError(section.file, section.line, "There is no [held " + what + "]");
                    all += (all.empty() ? "" : ";") + spot + "=" + what;
                }
                if (!all.empty()) creatures[{name, object.name}] = all;
            }
        }
        kind_ = std::move(kind);
        kinds_ = std::move(kinds);
        creatures_ = std::move(creatures);
    }

    void enter(Project& project, const RunningScene& scene) override {
        project_ = &project;
        scene_ = scene.name;
        for (const auto& object : scene.objects) added(object);
    }
    void added(const PlacedObject& object) override {
        const auto found = creatures_.find({scene_, object.data->name});
        if (found != creatures_.end()) show(object.id, found->second);
    }
    void leave() override {
        for (auto& [object, holder] : holders_) drop(holder);
        holders_.clear();
        arms_ = {};
        swinging_.clear();
        held_.clear(); // so that everyone hears of it again after this
        project_ = nullptr;
        scene_.clear();
    }

    void update(double seconds) override {
        Scene* now = scene();
        if (!now || !kind_.there) return;
        clock_ += seconds;
        const ObjectId player = project_->player();
        const std::string held = player != 0 && now->has(player) ? ofPlayer() : "";
        if (held != held_) {
            held_ = held;
            messages_->publish(HoldingChanged{});
        }
        if (player != 0) show(player, held_);
        showArms(player != 0 && now->has(player) ? player : 0);
        for (auto one = holders_.begin(); one != holders_.end();) {
            if (now->has(one->first)) {
                for (auto& [spot, thing] : one->second.things) put(one->first, spot, thing);
                ++one;
            } else {
                drop(one->second);
                one = holders_.erase(one);
            }
        }
    }

private:
    [[nodiscard]] Scene* scene() const { return project_ && !scene_.empty() ? world_->findScene(scene_) : nullptr; }

    // ---- Reading ----

    HeldKind read(const Section& section, Fields& fields, const GameData& game) {
        const auto wrong = [&](const std::string& problem) { throw ProjectError(section.file, section.line, problem); };
        const auto number = [&](const std::string& key, double usual, double low, double high) {
            const double value = fields.number(key, usual);
            if (value < low || value > high) wrong("'" + key + "' is out of range");
            return value;
        };
        HeldKind made;
        made.items = namesIn(fields.text("items", ""));
        made.schools = namesIn(fields.text("schools", ""));
        for (const auto& item : made.items) {
            if (std::none_of(game.others.begin(), game.others.end(), [&](const auto& one) { return one.section.kind == "item" && one.section.name == item; })) wrong("There is no [item " + item + "]");
        }
        made.place = fields.vector("place", {});
        const Vec3 turn = fields.vector("turn", {});
        made.turn = {turn.x, turn.y, turn.z};
        made.spins = number("spins", 0, -3600, 3600);
        made.bobs = number("bobs", 0, 0, 1);
        made.light = number("light", 0, 0, 30);
        made.floats = fields.yes("floats", false);
        made.takesColor = fields.yes("takes color", false);
        made.glows = fields.yes("glows", false);
        const double size = number("size", 1, 0.01, 20);
        std::optional<Color> replaces;
        if (fields.find("replaces")) replaces = fields.color("replaces", {});
        made.color = fields.color("color", made.color);
        const std::string model = fields.text("model", "");
        if (model.empty()) wrong("This needs a 'model'");
        std::shared_ptr<const Model> found;
        try {
            found = assets_->model(model);
        } catch (const std::exception& error) {
            wrong(error.what());
        }
        made.parts = lookOf(*found, {}).parts;
        for (auto& part : made.parts) {
            part.position = times(part.position, size);
            part.size = times(part.size, size);
            if (replaces && colorText(part.color) == colorText(*replaces)) part.color = made.color;
        }
        return made;
    }

    // ---- What the player holds ----

    static std::string colorText(const Color& color) {
        const auto whole = [](float part) { return static_cast<int>(std::lround(std::clamp(part, 0.0f, 1.0f) * 255)); };
        char text[16];
        std::snprintf(text, sizeof text, "#%02X%02X%02X", whole(color.red), whole(color.green), whole(color.blue));
        return text;
    }
    static std::optional<Color> colorOf(const std::string& text) {
        if (text.size() != 7 || text[0] != '#' || text.find_first_not_of("0123456789ABCDEFabcdef", 1) != std::string::npos) return std::nullopt;
        const auto part = [&](std::size_t at) { return static_cast<float>(std::stoi(text.substr(at, 2), nullptr, 16)) / 255; };
        return Color{part(1), part(3), part(5)};
    }

    [[nodiscard]] std::string nameFor(const std::string& whole) const {
        const std::string item = itemBase(whole);
        if (const std::string shape = item != whole && shapeOf_ ? shapeOf_(whole) : ""; !shape.empty()) return "/made," + shape;
        for (const auto& [name, kind] : kinds_) {
            if (std::find(kind.items.begin(), kind.items.end(), item) != kind.items.end()) return name;
        }
        return "";
    }
    [[nodiscard]] std::string spell(const std::string& name) const {
        if (name.empty()) return "";
        const SpellLook look = magic_->lookOf(name);
        for (const auto& [kindName, kind] : kinds_) {
            if (std::find(kind.schools.begin(), kind.schools.end(), look.school) != kind.schools.end()) return kindName + "," + colorText(look.color);
        }
        return "/spell," + colorText(look.color);
    }
    [[nodiscard]] std::string ofPlayer() const {
        std::array<std::string, spots> all;
        // What is worn goes into the hand that hits with it.
        for (const auto& slot : equipment_->slots()) {
            if (slot.attack.empty()) continue;
            const std::string worn = equipment_->worn(slot.name), name = worn.empty() ? "" : nameFor(worn);
            if (!name.empty()) all[kinds_.contains(name) && kinds_.at(name).floats ? book : slot.attack == "left" ? mainHand : offHand] = name;
        }
        // The rod stays in the hand for as long as its line is in the water.
        const std::string rod = commands_->read("fishing rod", {}).value_or("");
        if (const std::string line = rod.empty() ? "" : nameFor(rod); !line.empty()) all[mainHand] = line;
        else if (const std::string digs = project_->diggingUp(); !digs.empty()) {
            if (const ToolKind* tool = tools_->toolFor(digs)) {
                if (const std::string name = nameFor(tool->item); !name.empty()) all[mainHand] = name;
            }
        } else if (const std::string block = project_->chosenBlock(); !block.empty() && !equipment_->fighting()) all[mainHand] = "/block," + block;
        const std::string open = magic_->onPage(), main = magic_->inHand(true), off = magic_->inHand(false);
        all[page] = spell(open);
        all[mainSpell] = spell(main);
        all[offSpell] = spell(off);
        std::string text;
        for (int spot = 0; spot < spots; ++spot) {
            const std::string& what = all[static_cast<std::size_t>(spot)];
            if (!what.empty() && what.find_first_of(";|=") == std::string::npos) text += (text.empty() ? "" : ";") + spotNames[static_cast<std::size_t>(spot)] + "=" + what;
        }
        return text;
    }

    // ---- Showing it ----

    void drop(Holder& holder) {
        Scene* now = scene();
        for (const auto& [spot, thing] : holder.things) {
            if (now && now->has(thing.object)) now->remove(thing.object);
        }
        holder.things.clear();
    }

    void take(Holder& holder, int spot, const std::string& what) {
        const auto comma = what.find(',');
        const std::string name = what.substr(0, comma), rest = comma == std::string::npos ? "" : what.substr(comma + 1);
        const std::optional<Color> color = colorOf(rest);
        Thing thing;
        Look look{.size = {}};
        double light = 0;
        Color lightColor = color.value_or(Color{1, 1, 1});
        if (name == "/block") {
            const BlockGrid* grid = blocks_->find(scene_);
            const auto id = grid ? grid->kinds().find(rest) : std::nullopt;
            if (!id) return;
            look.parts = grid->kinds().kind(*id).parts;
            for (auto& part : look.parts) {
                part.position = times(part.position, blockSize);
                part.size = times(part.size, blockSize);
            }
        } else if (name == "/spell") {
            HeldKind plain{.spins = 90, .bobs = 0.03, .light = 4};
            plain.parts.push_back({.size = {plainSpell, plainSpell, plainSpell}, .color = lightColor});
            look.parts = plain.parts;
            look.glow = true;
            light = plain.light;
            thing.kind = std::move(plain);
        } else if (name == "/made") {
            const auto made = madeLook_ ? madeLook_(rest) : std::nullopt;
            if (!made) return;
            look.parts = made->parts;
            thing.kind = HeldKind{.parts = made->parts, .turn = made->turn};
        } else {
            const auto found = kinds_.find(name);
            if (found == kinds_.end()) return;
            thing.kind = found->second;
            look.parts = found->second.parts;
            look.glow = found->second.glows;
            light = found->second.light;
            if (!found->second.takesColor || !color) lightColor = found->second.color;
            if (found->second.takesColor) {
                for (auto& part : look.parts) part.color = {part.color.red * lightColor.red, part.color.green * lightColor.green, part.color.blue * lightColor.blue};
            }
        }
        thing.object = scene()->add({});
        rendering_->setLook(scene_, thing.object, look);
        thing.look = std::move(look);
        if (light > 0) rendering_->setLights(scene_, thing.object, {{.color = lightColor, .reach = light, .strength = 0.7}});
        holder.things.emplace(spot, std::move(thing));
    }

    void put(ObjectId object, int spot, Thing& thing) {
        const HeldKind* kind = thing.kind ? &*thing.kind : nullptr;
        const auto at = static_cast<std::size_t>(spot);
        Turn turn = kind ? kind->turn : Turn{0, 35, 0};
        if (kind) turn.y += std::fmod(kind->spins * clock_, 360.0);
        Vec3 aside = kind ? kind->place : beforeHand;
        if (kind && kind->bobs > 0) aside.y += kind->bobs * std::sin(clock_ * 2.2 + spot);
        Scene& now = *scene();
        const ObjectId player = project_->player();
        const bool digs = spot == mainHand && (swinging_.contains(object) || (object == player && !project_->diggingUp().empty()));
        const Rotation swing = rotation({digs ? -swings * (0.5 + 0.5 * std::sin(clock_ / swingsEach * 6.2832)) : 0.0, 0, 0});
        const bool eyes = object == player && project_->firstPerson();
        if (eyes != thing.small) {
            thing.small = eyes;
            Look look = thing.look;
            for (auto& part : look.parts) {
                part.position = times(part.position, eyes ? ownEyes : 1);
                part.size = times(part.size, eyes ? ownEyes : 1);
            }
            rendering_->setLook(scene_, thing.object, look);
        }
        if (eyes) {
            const WindowSize window = platform_->windowSize();
            const Sight sight = rendering_->sightAt(window.width / 2.0, window.height / 2.0);
            Vec3 right = geometry::cross({0, 1, 0}, sight.direction); // z goes away from the camera
            if (geometry::dot(right, right) < 1e-6) return;
            right = geometry::unit(right);
            const Vec3 back = times(sight.direction, -1);
            const Vec3 up = geometry::cross(sight.direction, right);
            Vec3 offset = beforeEyes[at];
            Rotation blow = rotation({});
            if (const auto hand = armPose(object, spot == mainHand || spot == mainSpell); hand && spot != book && spot != page) {
                const double side = spot == mainHand || spot == mainSpell ? 1 : -1;
                const Vec3 shoulder{side * shoulderAside, shoulderDown, shoulderBack};
                const double raised = (hand->turn.x - armRests) * armFollows * hand->share;
                blow = rotation({raised, 0, 0});
                offset = plus(shoulder, apply(blow, geometry::minus(offset, shoulder)));
                offset.z -= armReaches * hand->share * std::max(std::sin(hand->turn.x * std::numbers::pi / 180), 0.0);
                offset.x -= side * armInward * hand->share * std::sin(hand->inward * std::numbers::pi / 180);
            }
            offset = plus(offset, times(aside, ownEyes));
            const Vec3 place = plus(plus(sight.from, times(right, offset.x)), plus(times(up, offset.y), times(back, offset.z)));
            now.place(thing.object, {place, geometry::turnOf(combine(combine(combine({times(right, -1), up, back}, blow), swing), rotation(turn)))});
            return;
        }
        const Rig* rig = rigging_->rig(scene_, object);
        const Vec3 from = now.placement(object).position;
        const std::string& joint = spot == mainHand || spot == mainSpell ? kind_.right : spot == offHand || spot == offSpell ? kind_.left : kind_.chest;
        const Vec3 offset = plus(kind_.places[at], aside);
        Vec3 place = offset;
        Rotation held = rotation(turn);
        const auto found = rig ? rigging_->jointPlace(scene_, object, joint) : std::nullopt;
        if (found) {
            const auto number = rig->find(joint);
            const Vec3 middle = rig->joints[*number].place;
            // Something that floats stays upright, whatever the arm does.
            const bool floats = spot >= mainSpell;
            place = found->of(rig->zIsHeight ? geometry::swapUp(plus(geometry::swapUp(middle), offset)) : plus(middle, offset));
            if (floats) {
                const double across = rigging_->facing(scene_, object).across;
                held = combine(rotation({0, across, 0}), held);
            } else held = combine(combine(found->turn, swing), held);
        }
        now.place(thing.object, {plus(from, place), geometry::turnOf(held)});
    }

    // How far an arm is from hanging down, in a movement that is made once.
    struct ArmPose {
        Turn turn;
        double inward = 0; // degrees to the middle
        double share = 0;
    };
    [[nodiscard]] std::optional<ArmPose> armPose(ObjectId object, bool main) const {
        const Act* act = animation_->acting(scene_, object);
        const std::string& joint = main ? kind_.right : kind_.left;
        if (!act || !act->pose.contains(joint)) return std::nullopt;
        const Turn turn = act->pose.at(joint).turn;
        // Models name their sides as somebody sees them who stands before them.
        return ArmPose{turn, joint.find("left") != std::string::npos ? -turn.y : turn.y, act->share};
    }

    // In first person one does not see the own body, but an empty hand that hits something should be seen.
    void showArms(ObjectId player) {
        for (const bool main : {true, false}) {
            auto& arm = arms_[main ? 0 : 1];
            const auto holder = holders_.find(player);
            const bool full = holder != holders_.end() && holder->second.things.contains(main ? mainHand : offHand);
            const auto pose = player != 0 && project_->firstPerson() && !full ? armPose(player, main) : std::nullopt;
            const Rig* rig = pose ? rigging_->rig(scene_, player) : nullptr;
            const auto joint = rig ? rig->find(main ? kind_.right : kind_.left) : std::nullopt;
            Scene& now = *scene();
            if (!joint) {
                if (arm != 0 && now.has(arm)) now.remove(arm);
                arm = 0;
                continue;
            }
            const WindowSize window = platform_->windowSize();
            const Sight sight = rendering_->sightAt(window.width / 2.0, window.height / 2.0);
            Vec3 right = geometry::cross({0, 1, 0}, sight.direction);
            if (geometry::dot(right, right) < 1e-6) continue;
            right = geometry::unit(right);
            const Vec3 back = times(sight.direction, -1), up = geometry::cross(sight.direction, right);
            // It comes up from below, and goes down again.
            const Vec3 offset{(main ? 1 : -1) * armFrom.x, armFrom.y - (1 - pose->share) * 0.4, armFrom.z};
            const Vec3 place = plus(plus(sight.from, times(right, offset.x)), plus(times(up, offset.y), times(back, offset.z)));
            const Placement at{place, geometry::turnOf(combine({times(right, -1), up, back}, rotation(pose->turn)))};
            if (arm != 0 && now.has(arm)) {
                now.place(arm, at);
                continue;
            }
            arm = now.add(at);
            Look look{.size = {}};
            const Vec3 shoulder = rig->joints[*joint].place;
            for (const auto& piece : rig->pieces) {
                if (piece.joint != static_cast<int>(*joint) && rig->joints[static_cast<std::size_t>(piece.joint)].parent != static_cast<int>(*joint)) continue;
                look.parts.push_back(piece.look);
                look.parts.back().position = times(geometry::minus(piece.look.position, shoulder), ownEyes);
                look.parts.back().size = times(piece.look.size, ownEyes);
            }
            rendering_->setLook(scene_, arm, look);
        }
    }

    std::function<std::string(const std::string&)> shapeOf_; // see useMade
    std::function<std::optional<MadeLook>(const std::string&)> madeLook_;
    std::array<ObjectId, 2> arms_{}; // see showArms
    HoldingKind kind_;
    std::map<std::string, HeldKind> kinds_;
    std::map<std::pair<std::string, std::string>, std::string> creatures_; // by scene and object
    std::map<ObjectId, Holder> holders_;
    std::set<ObjectId> swinging_; // see swing
    std::string held_, scene_;
    double clock_ = 0;
    Platform* platform_ = nullptr;
    World* world_ = nullptr;
    Rendering* rendering_ = nullptr;
    Rigging* rigging_ = nullptr;
    Animation* animation_ = nullptr;
    Blocks* blocks_ = nullptr;
    Assets* assets_ = nullptr;
    Magic* magic_ = nullptr;
    Equipment* equipment_ = nullptr;
    Tools* tools_ = nullptr;
    Commands* commands_ = nullptr;
    MessageBus* messages_ = nullptr;
    GameParts* parts_ = nullptr;
    Project* project_ = nullptr;
};

} // namespace

std::unique_ptr<Module> makeHolding() { return std::make_unique<HoldingModule>(); }

} // namespace accursed
