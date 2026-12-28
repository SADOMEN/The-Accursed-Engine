// Made by AI
// Objects that are a flat picture instead of a model, which can move by showing one frame after another.

#include "accursed/effects/sprites.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>
#include <utility>
#include <vector>

#include "accursed/commands/commands.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/project/project.hpp"
#include "accursed/world/geometry.hpp"
#include "accursed/world/world_module.hpp"

namespace accursed {

namespace {

constexpr double slowestWalk = 0.3; // meters per second. Slower than this is standing still

struct Frames {
    int first = 0, last = 0;
};

struct Sprite {
    std::string picture;
    int across = 1, down = 1;
    double each = 8; // frames in a second
    Frames stand, walk, jump;
    bool toCamera = true;
};

struct Shown {
    Sprite sprite;
    Look look;
    double age = 0;
    int frame = -1;
    bool left = false;
    std::map<std::pair<int, bool>, std::shared_ptr<const Mesh>> meshes; // one for each frame that was used
};

class SpritesModule final : public Module, public GamePart {
public:
    ModuleInfo info() const override {
        return {"AI_accursed-sprites", {0, 1}, {{"sprites", {1, 0}}}, {{"world", {1, 0}}, {"physics", {1, 0}}, {"rendering", {1, 9}}, {"assets", {1, 0}}, {"game parts", {1, 0}}}};
    }

    void start(Kernel& kernel) override {
        world_ = &kernel.get<World>();
        physics_ = &kernel.get<Physics>();
        rendering_ = &kernel.get<Rendering>();
        assets_ = &kernel.get<Assets>();
        parts_ = &kernel.get<GameParts>();
        parts_->add(*this);
    }
    void stop() noexcept override {
        parts_->remove(*this);
        leave();
    }

    std::vector<std::string> objectSettings() const override { return {"picture", "frames", "frames per second", "stand frames", "walk frames", "jump frames", "faces camera"}; }

    void load(const GameData& game) override {
        for (const auto& [name, scene] : game.scenes) {
            for (const auto& object : scene.objects) (void)read(object);
        }
    }

    [[nodiscard]] bool shows() const override { return true; }
    void enter(Project& project, const RunningScene& scene) override {
        project_ = &project;
        scene_ = scene.name;
        const Environment& environment = world_->findScene(scene_)->environment();
        zIsHeight_ = environment.style && environment.style->thirdDirection == "height";
        deep_ = !environment.style && environment.space->limit(Vec3{0, 0, 1}).z == 1;
        for (const auto& object : scene.objects) added(object);
    }

    void added(const PlacedObject& object) override {
        const Sprite sprite = read(*object.data);
        if (sprite.picture.empty()) return;
        Shown shown;
        shown.sprite = sprite;
        const Look given = object.data->look.value_or(Look{});
        shown.look.layer = given.layer;
        shown.look.glow = given.glow;
        shown.look.parts = {LookPart{.size = given.size, .skin = assets_->picture(sprite.picture), .cutout = true}};
        if (zIsHeight_) {
            // Stands up along z.
            shown.look.parts.front().turn = {90, 0, 0};
            shown.look.parts.front().size = geometry::swapUp(given.size);
        }
        shown_[object.id] = std::move(shown);
        show(object.id, 0, false);
    }

    void leave() override {
        project_ = nullptr;
        shown_.clear();
    }

    void tick(double seconds) override {
        if (!project_ || project_->paused() || shown_.empty()) return;
        Scene& scene = *world_->findScene(scene_);
        std::erase_if(shown_, [&](const auto& entry) { return !scene.has(entry.first); });
        const Vec3 ahead = deep_ ? rendering_->sightAt(0, 0).direction : Vec3{0, 0, 1};
        for (auto& [id, one] : shown_) {
            const Sprite& sprite = one.sprite;
            Frames frames = sprite.stand;
            bool left = one.left;
            if (sprite.walk.last != 0 || sprite.jump.last != 0) {
                try {
                    const Vec3 speed = physics_->body(scene_, id).velocity;
                    const double walking = std::hypot(speed.x, zIsHeight_ ? speed.y : speed.z);
                    if (sprite.jump.last != 0 && !physics_->onGround(scene_, id)) frames = sprite.jump;
                    else if (sprite.walk.last != 0 && walking > slowestWalk) frames = sprite.walk;
                    if (std::abs(speed.x) > slowestWalk) left = speed.x < 0;
                } catch (const PhysicsError&) {
                    // Without a body it only stands there.
                }
            }
            one.age += seconds;
            const int count = frames.last - frames.first + 1;
            show(id, frames.first - 1 + static_cast<int>(one.age * sprite.each) % count, left);
            if (!deep_ || !sprite.toCamera) continue;
            Placement at = scene.placement(id);
            const double turn = std::atan2(ahead.x, ahead.z) * 180 / std::numbers::pi;
            if (std::abs(at.turn.y - turn) < 0.1) continue;
            at.turn = {0, turn, 0};
            scene.place(id, at);
        }
    }

private:
    void show(ObjectId id, int frame, bool left) {
        Shown& one = shown_.at(id);
        if (one.frame == frame && one.left == left) return;
        one.frame = frame;
        one.left = left;
        auto& mesh = one.meshes[{frame, left}];
        if (!mesh) mesh = flat(one.sprite, frame, left);
        one.look.parts.front().mesh = mesh;
        rendering_->setLook(scene_, id, one.look);
    }

    [[nodiscard]] std::shared_ptr<const Mesh> flat(const Sprite& sprite, int frame, bool left) const {
        const float wide = 1.0f / static_cast<float>(sprite.across), high = 1.0f / static_cast<float>(sprite.down);
        float from = static_cast<float>(frame % sprite.across) * wide, to = from + wide;
        const float top = static_cast<float>(frame / sprite.across) * high, bottom = top + high;
        if (left) std::swap(from, to);
        Mesh mesh;
        mesh.points = {{-0.5, -0.5, 0}, {-0.5, 0.5, 0}, {0.5, 0.5, 0}, {0.5, -0.5, 0}};
        mesh.faces = {{0, 1, 2, 3}, {3, 2, 1, 0}}; // from both sides
        mesh.facePicture = {{{from, bottom}, {from, top}, {to, top}, {to, bottom}}, {{to, bottom}, {to, top}, {from, top}, {from, bottom}}};
        return std::make_shared<const Mesh>(std::move(mesh));
    }

    Sprite read(const ObjectData& object) const {
        const Section section = othersOf(object);
        Fields fields(section);
        Sprite sprite;
        sprite.picture = fields.text("picture", "");
        const auto wrong = [&](const char* key, const std::string& what) {
            const Setting* setting = fields.find(key);
            throw ProjectError(setting ? setting->file : object.file, setting ? setting->line : object.line, what);
        };
        if (sprite.picture.empty()) {
            for (const auto& key : objectSettings()) {
                if (fields.find(key)) wrong(key.c_str(), "'" + key + "' needs a 'picture' as well");
            }
            return sprite;
        }
        try {
            (void)assets_->picture(sprite.picture);
        } catch (const ProjectError& error) {
            wrong("picture", error.what());
        }
        // "4" is a row of 4 frames, and "4, 2" is two of those rows.
        if (const Setting* setting = fields.find("frames")) {
            const Vec3 grid = setting->value.find(',') == std::string::npos ? Vec3{fields.number("frames", 1), 1, 0} : fields.vector("frames", {});
            if (grid.x < 1 || grid.y < 1 || grid.x > 256 || grid.y > 256) wrong("frames", "'frames' should be how many frames the picture has, such as 4, or 4, 2 for two rows of 4");
            sprite.across = static_cast<int>(grid.x);
            sprite.down = static_cast<int>(grid.y);
        }
        const int all = sprite.across * sprite.down;
        sprite.each = fields.number("frames per second", sprite.each);
        if (sprite.each < 0 || sprite.each > 240) wrong("frames per second", "'frames per second' should be from 0 to 240");
        const auto range = [&](const char* key, Frames otherwise) {
            const Setting* setting = fields.find(key);
            if (!setting) return otherwise;
            const auto dash = setting->value.find('-');
            const auto first = numberIn(trimmed(setting->value.substr(0, dash)));
            const auto last = dash == std::string::npos ? first : numberIn(trimmed(setting->value.substr(dash + 1)));
            if (!first || !last || *first < 1 || *last < *first || *last > all) wrong(key, "'" + std::string(key) + "' should be frames of the picture, from 1 to " + std::to_string(all) + ", such as 2 - 4");
            return Frames{static_cast<int>(*first), static_cast<int>(*last)};
        };
        sprite.stand = range("stand frames", fields.find("walk frames") ? Frames{1, 1} : Frames{1, all});
        sprite.walk = range("walk frames", {});
        sprite.jump = range("jump frames", {});
        sprite.toCamera = fields.yes("faces camera", true);
        return sprite;
    }

    std::map<ObjectId, Shown> shown_;
    std::string scene_;
    bool zIsHeight_ = false, deep_ = false;
    World* world_ = nullptr;
    Physics* physics_ = nullptr;
    Rendering* rendering_ = nullptr;
    Assets* assets_ = nullptr;
    GameParts* parts_ = nullptr;
    Project* project_ = nullptr;
};

} // namespace

std::unique_ptr<Module> makeSprites() { return std::make_unique<SpritesModule>(); }

} // namespace accursed
