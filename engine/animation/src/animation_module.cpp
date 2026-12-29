// Made by AI
#include <cmath>
#include <map>
#include <utility>

#include "accursed/animation/animation.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/rigging/rigging.hpp"
#include "accursed/world/world_module.hpp"

namespace accursed {

namespace {

constexpr double changeSeconds = 0.15; // how long going from one clip to the next takes

struct Playing {
    std::string clip;
    double speed = 1, time = 0;
    double since = 0; // seconds since it took over from the last one
    Pose before; // how it stood when this clip took over
};

class AnimationModule final : public Module, public Animation {
public:
    ModuleInfo info() const override {
        return {"AI_accursed-animation", {0, 1}, {{"animation", {1, 0}}}, {{"world", {1, 0}}, {"rigging", {1, 1}}}};
    }

    void start(Kernel& kernel) override {
        world_ = &kernel.get<World>();
        rigging_ = &kernel.get<Rigging>();
        for (const auto& clip : usualClips()) clips_[clip.name] = clip;
        sceneRemoved_ = kernel.messages().subscribe<SceneRemoved>([this](const SceneRemoved& m) { scenes_.erase(m.scene); });
        kernel.provide<Animation>(*this);
    }

    void update(double seconds) override {
        for (auto& [scene, objects] : scenes_) {
            std::erase_if(objects, [&, &name = scene](const auto& entry) { return !rigging_->rig(name, entry.first) || !world_->findScene(name)->has(entry.first); });
            for (auto& [id, one] : objects) {
                const Clip& clip = clips_.at(one.clip);
                const double before = one.time;
                one.time += seconds * one.speed;
                // A fall or a hit happens again each time.
                if (clip.happening.any() && clip.repeat && std::floor(before / clip.length) < std::floor(one.time / clip.length)) rigging_->happen(scene, id, clip.happening);
                one.since += seconds;
                rigging_->setPose(scene, id, poseOf(one, *rigging_->rig(scene, id)));
            }
        }
    }

    void stop() noexcept override {
        sceneRemoved_.reset();
        scenes_.clear();
        clips_.clear();
        world_ = nullptr;
        rigging_ = nullptr;
    }

    void setClip(Clip clip) override {
        if (const std::string problem = problemOf(clip); !problem.empty()) throw AnimationError(problem);
        const std::string name = clip.name;
        clips_[name] = std::move(clip);
    }

    const Clip* findClip(const std::string& name) const override {
        const auto found = clips_.find(name);
        return found == clips_.end() ? nullptr : &found->second;
    }

    void play(const std::string& scene, ObjectId object, const std::string& clip, double speed) override {
        if (!clips_.contains(clip)) throw AnimationError("There is no animation named '" + clip + "'");
        if (!(speed >= 0) || !std::isfinite(speed)) throw AnimationError("The speed of an animation has to be 0 or more");
        if (!rigging_->rig(scene, object)) throw AnimationError("Object " + std::to_string(object) + " in scene '" + scene + "' has no rig to animate");
        const auto [found, isNew] = scenes_[scene].try_emplace(object);
        Playing& one = found->second;
        one.speed = speed;
        if (one.clip == clip) return;
        one.before = isNew ? Pose{} : poseOf(one, *rigging_->rig(scene, object));
        one.clip = clip;
        one.time = 0;
        one.since = isNew ? changeSeconds : 0; // nothing to go over from yet
        rigging_->happen(scene, object, clips_.at(clip).happening);
    }

    std::string playing(const std::string& scene, ObjectId object) const override {
        const auto objects = scenes_.find(scene);
        if (objects == scenes_.end()) return "";
        const auto found = objects->second.find(object);
        return found == objects->second.end() ? "" : found->second.clip;
    }

private:
    [[nodiscard]] Pose poseOf(const Playing& one, const Rig& rig) const {
        Pose pose = poseAt(clips_.at(one.clip), one.time, rig);
        return one.since < changeSeconds ? mixed(one.before, pose, one.since / changeSeconds) : pose;
    }

    World* world_ = nullptr;
    Rigging* rigging_ = nullptr;
    std::map<std::string, Clip> clips_;
    std::map<std::string, std::map<ObjectId, Playing>> scenes_;
    Subscription sceneRemoved_;
};

} // namespace

std::unique_ptr<Module> makeAnimation() { return std::make_unique<AnimationModule>(); }

} // namespace accursed