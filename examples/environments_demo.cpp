// Made by AI
// Puts the same object in each environment and prints what each one does with it.

#include <exception>
#include <iostream>
#include <memory>

#include "accursed/world/world_module.hpp"

using namespace accursed;

int main() {
    try {
        Kernel kernel;
        kernel.add(std::make_unique<WorldModule>(EnvironmentChoice{.environment = "2.5D"}));
        const auto listening = kernel.messages().subscribe<SceneCreated>([](const SceneCreated& message) {
            std::cout << "\nScene '" << message.scene << "' uses " << message.environment << "\n";
        });
        kernel.start();
        auto& world = kernel.get<World>();

        const Placement asked{{3.2, 7.8, 40}, {10, 20, 30}};
        for (const char* name : {"2D", "2.5D", "3D"}) {
            Scene& scene = world.createScene(std::string(name) + " test", {.environment = name});
            const auto id = scene.add(asked);
            const auto& got = scene.placement(id);
            const auto& parts = scene.environment().names;
            std::cout << "  sub-modules: space=" << parts.space << ", layout=" << parts.layout
                      << ", regions=" << parts.regions << ", lookup=" << parts.lookup;
            if (scene.environment().style) std::cout << ", style=" << scene.environment().style->name;
            std::cout << "\n  position " << got.position.x << ", " << got.position.y << ", " << got.position.z
                      << "   turn " << got.turn.x << ", " << got.turn.y << ", " << got.turn.z << "\n";
        }
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Error: " << error.what() << "\n";
        return 1;
    }
}
