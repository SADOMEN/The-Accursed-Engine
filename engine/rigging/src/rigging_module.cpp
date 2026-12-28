// Made by AI
#include <cmath>
#include <map>
#include <utility>

#include "accursed/kernel/kernel.hpp"
#include "accursed/rigging/rigging.hpp"
#include "accursed/world/world_module.hpp"

namespace accursed {

namespace {

struct Rigged {
    Rig rig;
    Look look;
    Pose pose;
    Facing facing, wanted;
    double speed = 0;  // degrees per second
    double spare = 0;  // degrees it may still turn, less than one step
    bool stale = true; // has to be drawn again
};

class RiggingModule final : public Module, public Rigging {
public:
    ModuleInfo info() const override {
        return {"AI_accursed-rigging", {0, 1}, {{"rigging", {1, 0}}}, {{"world", {1, 0}}, {"rendering", {1, 7}}}};
    }

    void start(Kernel& kernel) override {
        world_ = &kernel.get<World>();
        rendering_ = &kernel.get<Rendering>();
        sceneRemoved_ = kernel.messages().subscribe<SceneRemoved>([this](const SceneRemoved& m) { scenes_.erase(m.scene); });
        kernel.provide<Rigging>(*this);
    }

    void update(double seconds) override {
        for (auto& [name, objects] : scenes_) {
            const Scene* scene = world_->findScene(name);
            if (!scene) continue;
            std::erase_if(objects, [&](const auto& entry) { return !scene->has(entry.first); });
            for (auto& [id, one] : objects) {
                turn(one, seconds);
                if (one.stale) draw(name, id, one);
            }
        }
    }

    void stop() noexcept override {
        sceneRemoved_.reset();
        scenes_.clear();
        world_ = nullptr;
        rendering_ = nullptr;
    }

    void setRig(const std::string& scene, ObjectId object, Rig rig, const Look& look) override {
        const Scene* found = world_->findScene(scene);
        if (!found || !found->has(object)) throw RiggingError("Scene '" + scene + "' has no object " + std::to_string(object));
        if (const std::string problem = problemOf(rig); !problem.empty()) throw RiggingError(problem);
        Rigged made{.rig = std::move(rig), .look = look};
        made.look.size = {}; // nothing but the pieces
        draw(scene, object, made);
        scenes_[scene][object] = std::move(made);
    }

    const Rig* rig(const std::string& scene, ObjectId object) const override {
        const auto objects = scenes_.find(scene);
        if (objects == scenes_.end()) return nullptr;
        const auto found = objects->second.find(object);
        return found == objects->second.end() ? nullptr : &found->second.rig;
    }

    void setPose(const std::string& scene, ObjectId object, Pose pose) override {
        Rigged& one = get(scene, object);
        one.pose = std::move(pose);
        one.stale = true;
    }

    void face(const std::string& scene, ObjectId object, const Facing& facing) override {
        Rigged& one = get(scene, object);
        one.facing = one.wanted = allowed(checked(facing));
        one.spare = 0;
        one.stale = true;
    }

    void turnTo(const std::string& scene, ObjectId object, const Facing& facing, double degreesPerSecond) override {
        if (!(degreesPerSecond > 0) || !std::isfinite(degreesPerSecond)) throw RiggingError("The speed of turning has to be more than 0");
        Rigged& one = get(scene, object);
        one.wanted = allowed(checked(facing));
        one.speed = degreesPerSecond;
    }

    Facing facing(const std::string& scene, ObjectId object) const override { return const_cast<RiggingModule*>(this)->get(scene, object).facing; }

private:
    static const Facing& checked(const Facing& facing) {
        if (!std::isfinite(facing.across) || !std::isfinite(facing.up) || !std::isfinite(facing.lean)) throw RiggingError("A direction to face is not a number");
        return facing;
    }

    Rigged& get(const std::string& scene, ObjectId object) {
        if (const auto objects = scenes_.find(scene); objects != scenes_.end()) {
            if (const auto found = objects->second.find(object); found != objects->second.end()) return found->second;
        }
        throw RiggingError("Object " + std::to_string(object) + " in scene '" + scene + "' has no rig");
    }

    static void turn(Rigged& one, double seconds) {
        if (one.facing == one.wanted) {
            one.spare = 0;
            return;
        }
        one.spare += one.speed * seconds;
        const double steps = std::floor(one.spare / facingStep + 1e-9);
        if (steps < 1) return;
        one.spare -= steps * facingStep;
        one.facing = closer(one.facing, one.wanted, steps * facingStep);
        one.stale = true;
    }

    void draw(const std::string& scene, ObjectId object, Rigged& one) {
        Posed now = posed(one.rig, one.pose, one.facing);
        one.look.parts = std::move(now.parts);
        rendering_->setLook(scene, object, one.look);
        if (!one.rig.lights.empty()) rendering_->setLights(scene, object, std::move(now.lights));
        one.stale = false;
    }

    World* world_ = nullptr;
    Rendering* rendering_ = nullptr;
    std::map<std::string, std::map<ObjectId, Rigged>> scenes_;
    Subscription sceneRemoved_;
};

} // namespace

std::unique_ptr<Module> makeRigging() { return std::make_unique<RiggingModule>(); }

} // namespace accursed