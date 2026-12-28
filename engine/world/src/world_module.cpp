// Made by AI
#include "accursed/world/world_module.hpp"

#include <utility>

namespace accursed {

namespace {

// A scene keeps the project's swaps unless it picks a different environment,
// because those swaps were chosen for the project's one.
EnvironmentChoice combine(const EnvironmentChoice& project, const EnvironmentChoice& scene) {
    if (!scene.environment.empty() && scene.environment != project.environment) return scene;
    EnvironmentChoice result = project;
    if (scene.space) result.space = scene.space;
    if (scene.layout) result.layout = scene.layout;
    if (scene.regions) result.regions = scene.regions;
    if (scene.lookup) result.lookup = scene.lookup;
    if (scene.style) result.style = scene.style;
    return result;
}

} // namespace

WorldModule::WorldModule(EnvironmentChoice projectChoice) : projectChoice_(std::move(projectChoice)) {
    addDefaultEnvironments(catalog_);
}

ModuleInfo WorldModule::info() const { return {"AI_accursed-world", {0, 1}, {{"world", {1, 0}}}, {}}; }

void WorldModule::start(Kernel& kernel) {
    kernel_ = &kernel;
    kernel.provide<World>(*this);
}

void WorldModule::stop() noexcept {
    scenes_.clear();
    kernel_ = nullptr;
}

Scene& WorldModule::createScene(const std::string& name, const EnvironmentChoice& choice) {
    if (name.empty()) throw WorldError("A scene needs a name");
    if (scenes_.contains(name)) throw WorldError("There is already a scene named '" + name + "'");
    auto scene = std::make_unique<Scene>(name, catalog_.build(combine(projectChoice_, choice)));
    Scene& created = *scene;
    scenes_.emplace(name, std::move(scene));
    if (kernel_) kernel_->messages().publish(SceneCreated{name, created.environment().names.name});
    return created;
}

void WorldModule::removeScene(const std::string& name) {
    const std::string removed = name; // the caller may have passed the scene's own name
    if (scenes_.erase(removed) == 0) throw WorldError("There is no scene named '" + removed + "'");
    if (kernel_) kernel_->messages().publish(SceneRemoved{removed});
}

Scene* WorldModule::findScene(const std::string& name) {
    const auto found = scenes_.find(name);
    return found == scenes_.end() ? nullptr : found->second.get();
}

} // namespace accursed
