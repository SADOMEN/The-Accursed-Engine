# What the engine can handle

These numbers were measured with the program `how_much`, at 60 pictures a second in a window of 1280 x 720, on a laptop with an Intel Core i5-11400H and an NVIDIA RTX 3050. Each line is for a scene with only that in it, so a real game that mixes them can have less of each.

| In one scene | Before | Now |
| --- | --- | --- |
| Crates that fall, bounce and get pushed | 280 | 8,000 |
| Characters that walk around, with animations | 230 | 1,100 |
| Characters that walk around with one soft or painted part | | 25 |
| Characters that walk around with loose arms | | 350 |
| Characters that all hunt the player at once | 180 | 960 |
| Things that stand still | 12,000 | 25,000 |
| Things in a 2D scene | 19,000 | 28,000 |
| Lamps. The nearest 256 are drawn | more than 4,000 | more than 32,000 |
| Land you can see around you, in blocks of one meter | 256 meters | 256 meters, all there after about 4 seconds |

"Before" is from before physics only compared things that are near each other, and before the engine left out what is beside the picture.

To measure your own computer, build the engine as Release and run `how_much`. `how_much characters` only measures the lines with that word in them. The program is `tests/how_much.cpp`.

## Fixed limits

| Limit | Where to change it |
| --- | --- |
| 256 lights at once, 64 on one object, and shadows from the 8 nearest | `engine/rendering/include/accursed/rendering/backend.hpp` |
| Shadows of the daylight up to about 48 meters away | `shadowReach` in `engine/rendering/src/rendering_module.cpp` |
| 2,000 particles at once | `mostBits` in `engine/effects/src/effects_module.cpp` |
| Land up to 256 meters away | `view` in `engine/project/src/game_files.cpp` |
| Things move at 200 meters a second at most | `fastest` in `engine/physics/src/physics_module.cpp` |

## What it cannot do yet

- **Physics:** everything is a box that stays upright and weighs the same. So there are no slopes, round shapes, things that tumble, or heavy and light things.
- **Physics of models:** parts that are soft or loose bend and fall, but only to look at. They go through each other and through other things.
- **Pictures:** nothing can be half clear, such as water or glass. A pixel is there or it is a hole. Hard models do not bend smoothly at their joints.
- **Files:** sounds are `.wav` only, and models from programs such as Blender have to be saved as `.obj` first.
- **Speed:** only saving a game uses a second processor core. Land, physics, animation and drawing share one.
- **Computers:** games run on Windows and Linux. The engine's own window only runs on Windows.
