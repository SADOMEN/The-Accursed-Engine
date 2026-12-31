// Made by AI
#include "accursed/effects/effects.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>
#include <optional>
#include <random>
#include <utility>

#include "accursed/blocks/blocks.hpp"
#include "accursed/commands/commands.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/project/project.hpp"
#include "accursed/world/geometry.hpp"
#include "accursed/world/world_module.hpp"

namespace accursed {

namespace {

// ---- Numbers worth changing ----
constexpr std::size_t mostBits = 2000; // flying around at the same time. New ones wait
constexpr double usualFade = 1;        // seconds
constexpr double usualInFluid = 0.45;  // how much of the color of a fluid one sees with the camera in it
constexpr int roofsUpTo = 40;          // blocks above a bit that is outside where something can be over it
constexpr double roofsFor = 1;         // seconds until roofs are looked for again

struct Bit {
    const EffectKind* kind = nullptr;
    Vec3 position, velocity;
    double age = 0;
};

struct OwnScreen : ScreenLook {
    double inFluid = usualInFluid;
};

// An object that an effect comes out of.
struct Source {
    std::string effect;
    double waiting = 0; // bits that should have appeared, as a part of one
};

class EffectsModule final : public Module, public Effects, public GamePart {
public:
    ModuleInfo info() const override {
        return {"AI_accursed-effects", {0, 1}, {{"effects", {1, 1}}}, {{"world", {1, 0}}, {"rendering", {1, 14}}, {"blocks", {1, 0}}, {"commands", {1, 0}}, {"game parts", {1, 0}}}};
    }

    void start(Kernel& kernel) override {
        world_ = &kernel.get<World>();
        blocks_ = &kernel.get<Blocks>();
        rendering_ = &kernel.get<Rendering>();
        parts_ = &kernel.get<GameParts>();
        parts_->add(*this);
        auto& commands = kernel.get<Commands>();
        commands.add({"effect", "effect <name>: shows an [effect] once, where the command is done", [this](const std::string& rest, const Doer& doer) {
            const Scene* scene = world_->findScene(scene_);
            if (!scene) return;
            if (doer.at) return burst(rest, *doer.at);
            for (const ObjectId id : {doer.object, doer.player}) {
                if (id == 0 || !scene->has(id)) continue;
                burst(rest, scene->placement(id).position);
                return;
            }
        }, [this](const std::string& rest) { (void)kind(rest); }});
        const auto seconds = [](const std::string& rest) {
            if (rest.empty()) return usualFade;
            const auto number = numberIn(rest);
            if (!number || *number < 0) throw CommandError("'" + rest + "' should be a number of seconds");
            return *number;
        };
        const auto check = [seconds](const std::string& rest) { (void)seconds(rest); };
        commands.add({"fade out", "fade out <seconds>: makes the picture slowly black", [this, seconds](const std::string& rest, const Doer&) { fade(1, seconds(rest), {0, 0, 0}); }, check});
        commands.add({"fade in", "fade in <seconds>: shows the picture again", [this, seconds](const std::string& rest, const Doer&) { fade(0, seconds(rest), {0, 0, 0}); }, check});
        commands.add({"flash", "flash <seconds>: a white flash", [this, seconds](const std::string& rest, const Doer&) {
            faded_ = 1;
            fade(0, seconds(rest), {1, 1, 1});
        }, check});
        kernel.provide<Effects>(*this);
    }

    void stop() noexcept override {
        parts_->remove(*this);
        leave();
        kinds_.clear();
        materials_.clear();
        screens_.clear();
    }

    void setKind(EffectKind kind) override {
        const std::string name = kind.name;
        // The bits of the old one point at it.
        std::erase_if(bits_, [&](const Bit& bit) { return bit.kind->name == name; });
        kinds_[name] = std::move(kind);
    }

    void burst(const std::string& effect, Vec3 at) override {
        const EffectKind& kind = this->kind(effect);
        for (int i = 0; i < kind.count; ++i) add(kind, at);
    }

    void attach(ObjectId object, const std::string& effect) override {
        if (effect.empty()) sources_.erase(object);
        else {
            (void)kind(effect);
            sources_[object] = {effect};
        }
    }

    void around(const std::string& effect, Vec3 at, double seconds) override {
        const EffectKind& kind = this->kind(effect);
        double& waiting = waiting_[effect];
        waiting += (kind.each > 0 ? kind.each : kind.count / kind.life) * seconds;
        for (; waiting >= 1; --waiting) add(kind, at);
    }
    void setWind(Vec3 wind) override { wind_ = wind; }

    std::size_t count() const override { return bits_.size(); }

    void fade(double amount, double seconds, Color color) override {
        fading_ = color;
        goal_ = std::clamp(amount, 0.0, 1.0);
        if (seconds <= 0) faded_ = goal_;
        rate_ = seconds > 0 ? std::abs(goal_ - faded_) / seconds : 0;
    }

    // ---- As a part of the game ----

    std::vector<std::string> sections() const override { return {"effect", "material", "screen"}; }
    std::vector<std::string> objectSettings() const override { return {"effect", "material"}; }

    void load(const GameData& game) override {
        std::map<std::string, EffectKind> kinds;
        std::map<std::string, Material> materials;
        std::map<std::string, OwnScreen> screens;
        // The one of the whole game first, because the others start from it.
        for (const bool whole : {true, false}) {
            for (const auto& [scene, section] : game.others) {
                if (section.kind == "screen" && scene.empty() == whole) screens[scene] = readScreen(section, screens[""]);
            }
        }
        for (const auto& [scene, section] : game.others) {
            if (section.kind != "effect" && section.kind != "material") continue;
            if (section.name.empty()) throw ProjectError(section.file, section.line, "This needs a name, such as [" + section.kind + " gold]");
            const bool fresh = section.kind == "effect" ? kinds.emplace(section.name, readKind(section)).second : materials.emplace(section.name, readMaterial(section)).second;
            if (!fresh) throw ProjectError(section.file, section.line, "There is already a [" + section.kind + " " + section.name + "]");
        }
        for (const auto& [name, scene] : game.scenes) {
            for (const auto& object : scene.objects) {
                for (const auto& setting : object.others) {
                    if (setting.key == "effect" && !kinds.contains(setting.value)) throw ProjectError(setting.file, setting.line, "There is no [effect " + setting.value + "]");
                    if (setting.key == "material" && !materials.contains(setting.value)) throw ProjectError(setting.file, setting.line, "There is no [material " + setting.value + "]");
                }
            }
        }
        bits_.clear();
        around_ = {};
        kinds_ = std::move(kinds);
        materials_ = std::move(materials);
        screens_ = std::move(screens);
    }

    [[nodiscard]] bool shows() const override { return true; }
    void enter(Project& project, const RunningScene& scene) override {
        project_ = &project;
        scene_ = scene.name;
        const auto& style = world_->findScene(scene_)->environment().style;
        zIsHeight_ = style && style->thirdDirection == "height";
        const auto own = screens_.find(scene_);
        screen_ = own != screens_.end() ? own->second : screens_[""];
        for (const auto& object : scene.objects) added(object);
    }

    void added(const PlacedObject& object) override {
        for (const auto& setting : object.data->others) {
            if (setting.key == "effect") attach(object.id, setting.value);
            if (setting.key == "material") rendering_->setMaterial(scene_, object.id, materials_.at(setting.value));
        }
    }

    void leave() override {
        project_ = nullptr;
        scene_.clear();
        bits_.clear();
        sources_.clear();
        waiting_.clear();
        roofs_.clear();
        wind_ = {};
    }

    void tick(double seconds) override {
        faded_ = faded_ < goal_ ? std::min(faded_ + rate_ * seconds, goal_) : std::max(faded_ - rate_ * seconds, goal_);
        ScreenLook now = screen_;
        now.cover = fading_;
        now.covered = faded_;
        if (const auto fluid = colorAround(); fluid && screen_.inFluid > 0) {
            // Everything has some of the color of the fluid that the camera is in.
            const auto mixed = [&](float usual, float own) { return static_cast<float>(usual * (1 - screen_.inFluid * (1 - own))); };
            now.tint = {mixed(now.tint.red, fluid->red), mixed(now.tint.green, fluid->green), mixed(now.tint.blue, fluid->blue)};
            if (now.covered <= 0) {
                now.cover = *fluid;
                now.covered = screen_.inFluid * 0.4;
            }
        }
        rendering_->setScreen(now);

        if (!project_ || project_->paused()) return;
        if ((roofsLeft_ -= seconds) <= 0) {
            roofs_.clear();
            roofsLeft_ = roofsFor;
        }
        const Scene& scene = *world_->findScene(scene_);
        std::erase_if(sources_, [&](const auto& source) { return !scene.has(source.first); });
        for (auto& [id, source] : sources_) {
            const EffectKind& kind = kinds_.at(source.effect);
            source.waiting += (kind.each > 0 ? kind.each : kind.count / kind.life) * seconds;
            for (; source.waiting >= 1; --source.waiting) add(kind, scene.placement(id).position);
        }
        std::erase_if(bits_, [&](Bit& bit) {
            bit.age += seconds;
            (zIsHeight_ ? bit.velocity.z : bit.velocity.y) -= bit.kind->gravity * seconds;
            bit.position = geometry::plus(bit.position, geometry::times(bit.velocity, seconds));
            return bit.age >= bit.kind->life || (bit.kind->outside && !open(bit.position));
        });
        std::vector<Speck> specks;
        specks.reserve(bits_.size());
        for (const auto& bit : bits_) {
            const double part = bit.age / bit.kind->life;
            const auto blend = [&](float from, float to) { return static_cast<float>(from + (to - from) * part); };
            const Color &a = bit.kind->color, &b = bit.kind->endColor;
            specks.push_back({bit.position, bit.kind->size + (bit.kind->endSize - bit.kind->size) * part, {blend(a.red, b.red), blend(a.green, b.green), blend(a.blue, b.blue)}, bit.kind->tall});
        }
        rendering_->setSpecks(scene_, std::move(specks));
    }

private:
    [[nodiscard]] const EffectKind& kind(const std::string& name) const {
        if (const auto found = kinds_.find(name); found != kinds_.end()) return found->second;
        throw RenderingError("There is no effect named '" + name + "'");
    }

    double chance(double from, double to) { return std::uniform_real_distribution<double>(from, to)(random_); }

    void add(const EffectKind& kind, const Vec3& at) {
        if (bits_.size() >= mostBits) return;
        // Somewhere in a cone around the direction, just as likely everywhere in it.
        const double edge = std::cos(std::min(kind.spread, 360.0) * std::numbers::pi / 360);
        const double along = chance(edge, 1), round = chance(0, 2 * std::numbers::pi), out = std::sqrt(std::max(0.0, 1 - along * along));
        const Vec3 ahead = geometry::unit(kind.direction);
        const Vec3 side = geometry::unit(geometry::cross(std::abs(ahead.y) > 0.9 ? Vec3{1, 0, 0} : Vec3{0, 1, 0}, ahead)), other = geometry::cross(ahead, side);
        const auto upright = [&](const Vec3& v) { return zIsHeight_ ? geometry::swapUp(v) : v; };
        const Vec3 way = geometry::plus(geometry::times(ahead, along), geometry::plus(geometry::times(side, out * std::cos(round)), geometry::times(other, out * std::sin(round))));
        const Vec3 off{chance(-0.5, 0.5) * kind.area.x, chance(-0.5, 0.5) * kind.area.y, chance(-0.5, 0.5) * kind.area.z};
        Vec3 from = geometry::plus(at, upright(off)), velocity = geometry::times(upright(way), kind.speed * chance(0.6, 1));
        if (kind.outside) {
            if (!open(from)) return;
            velocity = geometry::plus(velocity, wind_);
        }
        bits_.push_back({&kind, from, velocity, 0});
    }

    // Whether no block is at a place or above it. Without blocks everything is outside.
    [[nodiscard]] bool open(const Vec3& at) {
        const BlockGrid* grid = blocks_->find(scene_);
        if (!grid) return true;
        const BlockPlace place = blockAt(at);
        const auto [found, fresh] = roofs_.try_emplace({place.x, place.z}, 0);
        if (fresh) {
            const int ground = grid->landscape().top(place.x, place.z), top = std::max(place.y, ground) + roofsUpTo;
            int y = top;
            while (y > ground - roofsUpTo && grid->at({place.x, y, place.z}) == air) --y;
            found->second = y + 1;
        }
        return at.y >= found->second;
    }

    static void demand(const Section& section, bool fine, const std::string& what) {
        if (!fine) throw ProjectError(section.file, section.line, what);
    }

    static EffectKind readKind(const Section& section) {
        EffectKind kind;
        Fields fields(section);
        kind.name = section.name;
        const double count = fields.number("count", kind.count);
        kind.each = fields.number("each second", kind.each);
        kind.life = fields.number("life", kind.life);
        kind.speed = fields.number("speed", kind.speed);
        kind.direction = fields.vector("direction", kind.direction);
        kind.spread = fields.number("spread", kind.spread);
        kind.gravity = fields.number("gravity", kind.gravity);
        kind.size = fields.number("size", kind.size);
        kind.endSize = fields.number("end size", kind.endSize);
        kind.color = fields.color("color", kind.color);
        kind.endColor = fields.color("end color", kind.color);
        kind.area = fields.vector("area", kind.area);
        kind.tall = fields.number("tall", kind.tall);
        kind.outside = fields.yes("outside", kind.outside);
        fields.finish();
        demand(section, count >= 1 && count <= static_cast<double>(mostBits), "'count' should be from 1 to " + std::to_string(mostBits));
        demand(section, kind.each >= 0 && kind.each <= static_cast<double>(mostBits), "'each second' should be from 0 to " + std::to_string(mostBits));
        demand(section, kind.life >= 0.05 && kind.life <= 60, "'life' should be from 0.05 to 60 seconds");
        demand(section, kind.speed >= 0 && kind.speed <= 1000, "'speed' should be from 0 to 1000");
        demand(section, kind.spread >= 0 && kind.spread <= 360, "'spread' should be from 0 to 360 degrees");
        demand(section, kind.size >= 0 && kind.endSize >= 0 && kind.size <= 100 && kind.endSize <= 100, "'size' and 'end size' should be from 0 to 100 meters");
        demand(section, kind.tall > 0 && kind.tall <= 100, "'tall' should be more than 0 and up to 100");
        demand(section, geometry::dot(kind.direction, kind.direction) > 1e-12, "'direction' cannot be 0, 0, 0");
        kind.count = static_cast<int>(count);
        return kind;
    }

    static Material readMaterial(const Section& section) {
        Material made;
        Fields fields(section);
        made.tint = fields.color("color", made.tint);
        made.shine = fields.number("shine", made.shine);
        made.glow = fields.yes("glow", made.glow);
        fields.finish();
        demand(section, made.shine >= 0 && made.shine <= 1, "'shine' should be from 0 to 1");
        return made;
    }

    // The color of the fluid that the camera is in, if it is in any.
    [[nodiscard]] std::optional<Color> colorAround() {
        if (!project_ || !rendering_->orbit()) return std::nullopt;
        const BlockGrid* grid = blocks_->find(scene_);
        if (!grid || grid->flat()) return std::nullopt;
        const Vec3 eye = rendering_->sightAt(0, 0).from;
        const BlockPlace place = aboveWeeds(*grid, blockAt(eye));
        const BlockId id = grid->at(place);
        if (id == air) return std::nullopt;
        const BlockKind& kind = grid->kinds().kind(id);
        if (kind.fluid.empty() || eye.y >= place.y + static_cast<double>(kind.amount) / mostFluid) return std::nullopt;
        if (id != around_.first) around_ = {id, colorFromAbove(grid->kinds(), id)};
        return around_.second;
    }

    static OwnScreen readScreen(const Section& section, OwnScreen made) {
        Fields fields(section);
        made.brightness = fields.number("brightness", made.brightness);
        made.contrast = fields.number("contrast", made.contrast);
        made.colorful = fields.number("colorful", made.colorful);
        made.darkEdges = fields.number("dark edges", made.darkEdges);
        made.tint = fields.color("tint", made.tint);
        made.inFluid = fields.number("in fluids", made.inFluid);
        fields.finish();
        demand(section, made.inFluid >= 0 && made.inFluid <= 1, "'in fluids' should be from 0 to 1");
        demand(section, made.brightness >= 0 && made.brightness <= 10 && made.contrast >= 0 && made.contrast <= 10 && made.colorful >= 0 && made.colorful <= 10, "'brightness', 'contrast' and 'colorful' should be from 0 to 10, and 1 is normal");
        demand(section, made.darkEdges >= 0 && made.darkEdges <= 1, "'dark edges' should be from 0 to 1");
        return made;
    }

    std::map<std::string, EffectKind> kinds_;
    std::map<std::string, Material> materials_;
    std::map<std::string, OwnScreen> screens_; // by scene. Without a name is for the whole game
    OwnScreen screen_;
    std::pair<BlockId, Color> around_{}; // the fluid that the camera was in last
    std::vector<Bit> bits_;
    std::map<ObjectId, Source> sources_;
    std::map<std::string, double> waiting_;         // the same as Source::waiting, for effects around a place
    std::map<std::pair<int, int>, int> roofs_;      // the lowest free height above everything, for a moment
    double roofsLeft_ = 0;
    Vec3 wind_;
    std::string scene_;
    bool zIsHeight_ = false;
    double faded_ = 0, goal_ = 0, rate_ = 0; // rate is for each second
    Color fading_{0, 0, 0};
    std::minstd_rand random_{11}; // the same every time, so a game can be tested
    World* world_ = nullptr;
    Blocks* blocks_ = nullptr;
    Rendering* rendering_ = nullptr;
    GameParts* parts_ = nullptr;
    Project* project_ = nullptr;
};

} // namespace

std::unique_ptr<Module> makeEffects() { return std::make_unique<EffectsModule>(); }

} // namespace accursed
