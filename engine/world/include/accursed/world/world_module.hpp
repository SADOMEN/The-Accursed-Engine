// Made by AI
#pragma once

#include <map>
#include <memory>
#include <string>

#include "accursed/kernel/kernel.hpp"
#include "accursed/world/scene.hpp"

namespace accursed {

struct SceneCreated {
    std::string scene;
    std::string environment;
};

struct SceneRemoved {
    std::string scene;
};

// The "world" contract. Other modules use this and never the module behind it,
// so a different World module can take its place.
class World {
public:
    virtual ~World() = default;

    // Mods add their own environments and sub-modules here.
    [[nodiscard]] virtual EnvironmentCatalog& environments() = 0;

    // With no choice, the scene uses the project's environment.
    virtual Scene& createScene(const std::string& name, const EnvironmentChoice& choice = {}) = 0;
    virtual void removeScene(const std::string& name) = 0;
    [[nodiscard]] virtual Scene* findScene(const std::string& name) = 0;
};

// The World module that comes with the engine.
class WorldModule final : public Module, public World {
public:
    explicit WorldModule(EnvironmentChoice projectChoice);

    [[nodiscard]] ModuleInfo info() const override;
    void start(Kernel& kernel) override;
    void stop() noexcept override;

    [[nodiscard]] EnvironmentCatalog& environments() override { return catalog_; }
    Scene& createScene(const std::string& name, const EnvironmentChoice& choice = {}) override;
    void removeScene(const std::string& name) override;
    [[nodiscard]] Scene* findScene(const std::string& name) override;

private:
    EnvironmentChoice projectChoice_;
    EnvironmentCatalog catalog_;
    std::map<std::string, std::unique_ptr<Scene>> scenes_;
    Kernel* kernel_ = nullptr;
};

} // namespace accursed
