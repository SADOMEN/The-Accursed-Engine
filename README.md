# The-Accursed-Engine
Using AI to make a custom game engine as a tool for personal use. Highly modifiable. Can replace everything if you want or add new modules.

## Where things are

- `engine/kernel`: the small core that loads modules, starts them in order and carries their messages
- `engine/world`: the World module, with 2D, 2.5D and 3D environments
- `examples`: a small text demo of the environments
- `tests`: automatic checks
- `docs`: the design, starting with the [module map](docs/module-map.md)

There are no graphics yet.

## Building on Windows

You need Visual Studio 2022 with "Desktop development with C++". Open **Developer PowerShell for VS 2022** in this folder, then run:

```powershell
cmake -S . -B build
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

To see the demo:

```powershell
.\build\examples\Release\environments_demo.exe
```
