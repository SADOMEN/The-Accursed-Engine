# The-Accursed-Engine
Using AI to make a custom game engine as a tool for personal use. Highly modifiable. Can replace everything if you want or add new modules.

![The demo's 2D, 2.5D and 3D scenes](docs/images/worlds.png)

## Where things are

- `engine/kernel`: the small core that loads modules, starts them in order and carries their messages
- `engine/platform`: the window, clock and key presses (Windows only)
- `engine/world`: the World module, with 2D, 2.5D and 3D environments
- `engine/physics`: falling, landing, pushing and touching
- `engine/rendering`: basic drawing, with swappable cameras and graphics backend (Direct3D 11)
- `examples`: small demos
- `tests`: automatic checks
- `docs`: the design, starting with the [module map](docs/module-map.md), and a guide to [changing the engine](docs/changing-the-engine.md)

## Building on Windows

You need Visual Studio 2022 with "Desktop development with C++". Open **Developer PowerShell for VS 2022** in this folder, then run:

```powershell
cmake -S . -B build
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

To see the demo:

```powershell
.\build\examples\Release\window_demo.exe
```

Press 1, 2 or 3 to switch between 2D, 2.5D and 3D, use the arrow keys to move and push the yellow crates, press Space to jump, and press Escape to quit.
