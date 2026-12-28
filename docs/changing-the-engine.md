# Changing the engine

Each module has an `include` folder with its contract, which is what other modules may use, and a `src` folder with the code behind it. You can change anything in `src` without touching another module, as long as the contract stays the same.

## Where to go for common changes

| To change | Open |
| --- | --- |
| How close or how high a camera sits, and where the daylight comes from | `addDefaultCameras` in `engine/rendering/src/cameras.cpp` |
| How lights fade, mix and shine on things | `lightAt` in the shader at the top of `engine/rendering/src/direct3d11_backend.cpp` |
| What light comes from glowing paint, and the colors for it in files | `engine/project/src/glow.cpp` |
| How many lights can be drawn | `mostLights` and `mostLightsOnBox` in `engine/rendering/include/accursed/rendering/backend.hpp`, and the same numbers in that shader |
| How far and how sharp shadows are | `shadowReach` in `engine/rendering/src/rendering_module.cpp`, and `lightsWithShadows`, `daylightPixels` and `lightPixels` in `backend.hpp` |
| How daylight fades in the ground of 2D worlds | `BlockGrid::daylightIn` in `engine/blocks/src/block_grid.cpp` |
| How boxes are shaded | the shader at the top of `engine/rendering/src/direct3d11_backend.cpp` |
| What an object can look like | `Look` in `engine/rendering/include/accursed/rendering/rendering.hpp` |
| Gravity, and which directions things move in, for each environment | the `PhysicsModule` constructor in `engine/physics/src/physics_module.cpp` |
| Top speed and how small a bounce still counts | the numbers at the top of the same file |
| What a solid object can do | `Body` in `engine/physics/include/accursed/physics/physics.hpp` |
| How fast the demo's player walks and jumps | `DemoGame::update` in `examples/window_demo.cpp` |
| Which settings a game's text files can use | `engine/project/src/game_files.cpp` |
| What a player can do, and what happens when things are touched | `engine/project/src/project_module.cpp` |
| How skins are laid out, and how many pixels they start with | `engine/project/src/skin.cpp` |
| What inventory pictures look like | `inventoryPicture` in the same file |
| How grids on single faces are stored and drawn | `engine/project/src/face_grids.cpp` |
| The steps players and NPCs turn in, and how far they can look up and down | `facingStep` and `furthestLook` in `engine/rigging/include/accursed/rigging/rig.hpp` |
| How NPCs rest, wander, chase and give up | the numbers at the top of `engine/project/src/project_module.cpp`, and `roam` in the same file |
| How fast an NPC turns | `npcTurnSpeed` in `engine/project/src/project_module.cpp` |
| How joints are made from the names of parts | `engine/project/src/joints.cpp` |
| How standing, walking, jumping and falling look | `engine/animation/src/usual_clips.cpp` |
| When each animation plays | `animate` in `engine/project/src/project_module.cpp` |
| How a sound fades with distance | `loudnessAt` in `engine/audio/src/audio_module.cpp` |
| How sounds are played on the speakers | `engine/audio/src/speakers.cpp`, or add your own way to `Audio::outputs()` and name it in `makeAudio` |
| Which sound files can be read | `engine/audio/src/wav.cpp` |
| How many captions there are and how long they stay | the numbers at the top of `engine/captions/src/captions_module.cpp` |
| What captions look like | `engine/captions/src/caption_picture.cpp` |
| When footsteps and other sounds play | the part named Sounds in `engine/project/src/project_module.cpp` |
| Flat pictures over the game, such as text | `Rendering::setPicture` |
| How blocks turn | `engine/blocks/src/block_turn.cpp` |
| How hills and caves are shaped | `engine/blocks/src/landscapes.cpp` |
| How much of a world is drawn at once, and how fast new land appears | the numbers at the top of `engine/blocks/src/blocks_module.cpp` |
| How far the player can dig and build | `buildReach` in `engine/project/src/project_module.cpp` |
| Which modules the program starts with | `run` in `engine/launcher/main.cpp` |
| Base models, modes and tools in the model editor | see [the model editor](model-editor.md#for-modders) |
| What the Code window lists, which engine file it opens for each thing, and its colors for words | `engine/editor/src/game_code.cpp` |
| What is in the test world | `engine/editor/src/test_world.cpp` |
| How a game runs in the editor, with its modules and camera | `engine/editor/src/test_view.cpp` |
| How the Code window looks | `engine/editor/app/code_window.cpp` |
| What players can do, and the keys for it at first | `usualActions` in `engine/project/src/controls.cpp` |
| What an action does | `act` and `control` in `engine/project/src/project_module.cpp` |
| How keyboards are told apart | `markOf` in `engine/platform/src/windows_platform.cpp`, and `exactly` and `doneWith` in `engine/input/src/input_module.cpp` |
| Which controllers work | `engine/input/src/xinput.cpp`, or add your own reader to `Input::controllers()` |
| The settings that Escape opens | `engine/controls/src/controls_menu.cpp`, and its look in `menu_picture.cpp` next to it |
| Which keys are reported | `namesOfKeys` in `engine/platform/src/windows_platform.cpp` |
| The window's title and size | `WindowSettings`, passed to `makeWindowsPlatform` |
| Tile size, depth limit and defaults for 2D, 2.5D and 3D | `engine/world/src/default_environments.cpp` |
| The demo's levels, colours and controls | `examples/window_demo.cpp` |

## Adding or swapping a sub-module

Cameras, spaces, layouts, regions and lookups each sit on a shelf, by name. Add yours to the shelf, then ask for it by name. Nothing in the engine has to change:

```cpp
class CloseCamera final : public accursed::Camera { /* implement look() */ };

rendering.cameras().add("close-camera", [] { return std::make_unique<CloseCamera>(); });
rendering.show("my scene", "close-camera");
```

A new environment can bring its own physics too. Add its rules with `physics.addRules(name, ...)` and use that name in the environment's `physics` setting.

To play a game with scenes or models that are not in its files, give `makeProject` a function that returns `GameExtras`. In 3D, players walk away from the camera when they press up, so a camera that turns works right away.

A light with `towards` is a beam, and `angle` is how wide it is. Any object can carry lights. Call `rendering.setLights(scene, object, {light, light})` again to change them, for a lamp that flickers for example. `rendering.setDaylight({.color = color, .strength = 0.5})` can turn day into night while playing.

Rigging and Animation are modules of their own. `rigging.setRig(scene, object, rig, look)` gives an object joints, `rigging.turnTo(scene, object, facing)` turns it step by step, and `rigging.setPose(...)` bends it. `animation.setClip(clip)` adds an animation and `animation.play(scene, object, "wave")` starts it.

A new kind of landscape works the same way. Write a class based on `Landscape`, which says what block is where, and add it with `blocks.addShape("islands", ...)` before the game starts. Scenes can then use `shape = islands`. The model editor does not know about shapes from mods yet.

To use another graphics system, write a class based on `GraphicsBackend` and pass a function that makes it to `makeRendering`. It only has to do two things: start on a window and draw a list of boxes and other shapes, with flat pictures over them.

### Actions of your own

`kernel.get<Input>().setAction({"wave", "Wave", {"v", "pad x"}})` adds an action that players find in the settings. Listen to `ActionChanged` for the moment it is pressed, which also says on which keyboard or controller, or ask `held("wave")` while the game runs.

## Swapping a whole module

Write a class based on `Module` that provides the same contract, such as `"rendering"` 1.0, and offers the same interface in `start()`. Then add it to the kernel instead of the old one. If you add both, pick one with `kernel.choose("rendering", "your-module-name")`.

## Directions

`x` is right and `y` is up. `z` depends on the environment:

| Environment | What z means |
| --- | --- |
| 2D | Not used. `Look::layer` decides what is in front |
| 2.5D side view | Depth, from 0 (near) to 16 (far) |
| 2.5D angled view | Height above the ground, from 0 to 16. Here `y` runs along the ground, away from you |
| 3D | Depth, with larger numbers further from the starting camera |

## What is basic on purpose

- Everything is drawn as boxes and other shapes with flat sides, each in one color or with a skin. Only the 8 lights nearest to the player cast shadows, and there are none in 2D.
- Each box or shape is drawn on its own, which is simple but will be slow with many thousands of them. Worlds of blocks avoid this by drawing 16 x 16 x 16 blocks as one shape.
- The 3D camera does not turn or move out of the way, so hills and tunnels can hide the player.
- An object's look is kept by Rendering. It should move into World once objects can be made of parts.
- Every solid object is a box that does not turn, so a player who leans over still takes up the same room, and all moving objects weigh the same.
- Only Xbox controllers and ones that work like them can be used. The game does not pause while the settings are open.
- Only `.wav` files can be played, there is no music yet, and walls do not make sounds quieter.
- Platform, Rendering, Captions and the speakers only run on Windows.
