# World module: environments

The World module gets a new sub-module called Environment, which decides what kind of space a game happens in. It comes with three choices: 2D, 2.5D and 3D. Picking one loads a working set of default sub-modules, and each of those can be swapped on its own.

A first version exists in C++, in the repository's [engine/world](../engine/world) folder. A basic Rendering module draws all three. The Physics module it names does not exist yet.

## Default sub-modules for each environment

| Sub-module | What it decides | 2D | 2.5D | 3D |
| --- | --- | --- | --- | --- |
| Space | Where things are and how they turn | Two directions, one turning angle | Two main directions plus a limited third (height or depth), one turning angle | Three directions, turning any way |
| Layout | How a level is put together | Flat tile grid, free placement, front-to-back layers | Tile grid with height or depth levels, free placement | Free placement, objects attached to other objects |
| Regions | How a level is cut into pieces for loading | Rectangles | Rectangles with levels | Cubes |
| Lookup | How the game finds what is nearby | Flat grid | Flat grid for each level | Tree that splits space into smaller boxes |

Objects and their parts, scenes, templates and level streaming are shared by all three, so they are built once.

## The three styles of 2.5D

"2.5D" is used for several kinds of game, so its look is a sub-module too, called Style.

| Style | How it looks and plays |
| --- | --- |
| Angled view | Flat art seen from above at an angle, with raised ground |
| Side view with depth | 3D art, but the player moves along a flat path |
| Flat characters in a 3D place | Drawn characters standing in a 3D scene |

Side view with depth is the default. A project or scene can pick either of the other two.

## What other modules load to match

Each environment also names a matching default in Rendering and Physics. World only names them and never relies on them, so it still works without either module.

| Module | 2D | 2.5D | 3D |
| --- | --- | --- | --- |
| Rendering | Flat camera, drawn in layer order | Camera set by the style, drawn in depth order | Perspective camera |
| Physics | Flat shapes | Flat shapes with a height or depth check | Solid shapes |

## How an environment is chosen

1. The project picks a default environment.
2. Any scene can pick a different one, so a 3D game can contain a 2D minigame.
3. Each scene has exactly one environment at a time.
4. A project or scene can replace a single default, such as keeping 2D but using a six-sided tile grid.

## Rules that keep it open to new environments

- **One contract:** every environment supplies Space, Layout, Regions and Lookup. Anything that does is a valid environment, so a mod could add a round planet.
- **One shared position:** every environment can turn its positions into 3D ones. Sound, multiplayer and saves can then work with all of them.
- **No assumptions:** other modules ask the environment about space and never assume 2D or 3D.

There is one limit. Changing the environment of a finished level means converting it, because a flat level has no height information to fill in.
