# The-Accursed-Engine
Using AI to make a custom game engine as a tool for personal use. Highly modifiable. Can replace everything if you want or add new modules.

![The demo's 2D, 2.5D and 3D scenes](docs/images/worlds.png)

## What AI made

This engine is made with AI. The models, blocks, items, animations and structures that AI made have `AI_` in front of their names, and so do the engine's modules in the list that the console command `modules` shows. Code and text files that AI made begin with "Made by AI". What you make yourself has none of this, so you can always tell them apart. In `engine/ai`, "ai" is about something else: how NPCs think.

## Where things are

- `engine/kernel`: the small core that loads modules, starts them in order and carries their messages
- `engine/platform`: the window, clock and key presses, for Windows and Linux
- `engine/world`: the World module, with 2D, 2.5D and 3D environments
- `engine/physics`: falling, landing, pushing and touching
- `engine/rendering`: basic drawing, with swappable cameras and graphics backends (Direct3D 11 on Windows, OpenGL 4.5 on Linux)
- `engine/blocks`: worlds made of blocks or tiles, and the landscapes in them
- `engine/rigging`: joints for models, and which way players and NPCs face
- `engine/animation`: moves the joints, with standing, walking, jumping and falling to start with
- `engine/input`: actions such as jump, with keys, the mouse and controllers, and more than one keyboard told apart
- `engine/controls`: the settings that players open with Escape, to change their keys
- `engine/audio`: sounds that fade with distance, from `.wav` files or silent ones for testing
- `engine/captions`: shows sounds as text, for players who cannot hear well
- `engine/project`: plays a game made of text files, and finds its models, pictures and sounds
- `engine/commands`: short lines such as `add 1 coins`, which every other module can use and add to
- `engine/gameplay`: values, items, recipes, quests, conversations and abilities
- `engine/interface`: texts, bars, buttons, menus, themes and translation
- `engine/mainmenu`: the main menu of a game, and making and choosing worlds
- `engine/effects` and `engine/music`: particles, materials, moving pictures, screen effects and music
- `engine/ai`: how NPCs decide and find their way
- `engine/building`: trees, structures and biomes
- `engine/saves`: saved games
- `engine/network`: playing together
- `engine/log`: a file that tells what happened, also about crashes and freezes
- `engine/modding`: mods, scripts and rules
- `engine/console`: commands, values and times while a game runs
- `engine/work`: jobs on other processor cores
- `engine/game`: the list of all these modules, and packing a game for players
- `engine/launcher`: the program that plays a game
- `engine/editor`: the engine's own window, which opens on a blank scene. It builds scenes and models, shows the code of everything in a game, tries it out, and exports it for players
- `base-models`: the models the editor offers to start from
- `base-stamps`: small pictures to stamp on models
- `games`: three sample games with no code
- `examples`: small demos
- `tests`: automatic checks
- `docs`: the design, starting with the [module map](docs/module-map.md), a guide to [making a game without code](docs/making-a-game.md) and one to its [rules, menus and mods](docs/game-rules.md), a guide to [changing the engine](docs/changing-the-engine.md), and [what it can handle](docs/what-it-can-handle.md)

## Building on Windows

You need Visual Studio 2022 with "Desktop development with C++". Open **Developer PowerShell for VS 2022** in this folder, then run:

```powershell
cmake -S . -B build
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

To play the sample game, which is made only of text files:

```powershell
.\build\engine\launcher\Release\accursed.exe games\first-game
```

Reach the purple door in each scene. For a 3D world of blocks and a 2D world of tiles to walk, dig and build in, open `games\block-worlds` instead. `games\village` has a bit of everything: somebody to talk to, a quest, things to make, wolves, a main menu, and a mod. To make your own, see [making a game without code](docs/making-a-game.md).

To make things, open [the engine's window](docs/model-editor.md). It starts with a blank scene, and the bar at the top goes to your scenes, the model editor, the code of the game, a world to try it all in, and exporting the game:

```powershell
.\build\engine\editor\Release\accursed_engine.exe games\first-game
```

To see the C++ demo:

```powershell
.\build\examples\Release\window_demo.exe
```

## Building on Linux

Games run on Linux. The engine's own window, to make them with, only runs on Windows so far.

GitHub builds and tests the engine on Linux after every change. The newest program that plays games is in the branch [linux-build](https://github.com/SADOMEN/The-Accursed-Engine/tree/linux-build), as `accursed`. To build it yourself on Ubuntu 24.04:

```bash
sudo apt install g++ cmake ninja-build pkg-config libx11-dev libxi-dev libopengl-dev libgl-dev libegl-dev libpango1.0-dev libpng-dev libturbojpeg0-dev libasound2-dev
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
./build/engine/launcher/accursed games/first-game
```

Press 1, 2 or 3 to switch between 2D, 2.5D and 3D, use the arrow keys to move and push the yellow crates, press Space to jump, and press Escape to quit.
