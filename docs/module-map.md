# The Accursed Engine: module map

The engine splits into 16 modules that sit on one small core, called the kernel. Each module does one job and is built from smaller sub-modules. You can replace a whole module, change one sub-module inside it, or add a new one beside it.

The kernel, World, Platform, Rendering, Physics, Audio and Input have a first version in C++. So does the block and tile part of World Building, along with a Project module that plays games made of [text files](making-a-game.md) and a [model editor](model-editor.md), the first part of Tools. The rest is a proposed design. For the plain list of modules and sub-modules, see [module-list.md](module-list.md).

## Every aspect of a game engine

These are the jobs an engine may have to do. No single game needs all of them. The last column names the module that takes the job.

| Aspect | What it does | Module |
| --- | --- | --- |
| Startup and module loading | Finds modules, checks they fit together, starts and stops them | Kernel |
| Main loop | Decides what updates, in what order, every frame | Kernel |
| Messaging | Lets modules tell each other things without being wired together | Kernel |
| Windows and operating system | Opens the window, reads files, keeps time, runs work on several processor cores | Platform |
| Keyboard, mouse, controller, touch | Turns button presses into game actions such as "jump" | Input |
| Objects in the game | Tracks every player, enemy, item and prop, and what each is made of | World |
| Scenes and levels | Loads and unloads the places a game happens in | World |
| Game files | Imports and loads models, images, sounds and data | Assets |
| Saving and loading | Stores progress and reads it back, including saves from older versions | Saves |
| Drawing | Puts 2D and 3D images on screen | Rendering |
| Light, materials and effects | Handles shadows, surfaces, particles and screen effects | Rendering |
| Movement of characters and objects | Plays and blends animations | Animation |
| Collision and forces | Stops things passing through each other, and makes them fall, bounce and push | Physics |
| Sound and music | Plays, mixes and positions audio | Audio |
| Menus and on-screen display | Draws buttons, text, health bars and inventories | Interface |
| Languages and accessibility | Translates text, remaps controls, adds subtitles and readable colours | Interface and Input |
| Computer-controlled characters | Finds paths, senses the player, makes decisions | AI |
| Terrain and generated worlds | Builds landscapes, blocks, dungeons and other generated places | World Building |
| Game rules | Covers health, items, abilities, quests, dialogue and crafting | Gameplay |
| Multiplayer | Connects players and keeps their games in step | Networking |
| Scripts and mods | Runs code and content added by you or by players | Modding |
| Editor and debugging | Gives you tools to build levels, inspect the game and find slowdowns | Tools |
| Packaging and release | Turns a project into something players can install | Tools |

## The modules and their sub-modules

The kernel is the one part every module relies on, so it stays small and changes rarely.

| Layer | Modules |
| --- | --- |
| Making, sharing and playing together | Tools, Modding, Networking |
| The game itself | Gameplay, AI, World Building, Interface |
| What players see, hear and feel | Rendering, Animation, Physics, Audio |
| Foundations | Platform, Input, World, Assets, Saves |
| Core | Kernel |

Each sub-module below can be changed on its own. "Needs" lists the other modules it relies on in this proposal; every module also needs the kernel.

| Module | Sub-modules | Needs | Example of a swap or addition |
| --- | --- | --- | --- |
| Platform | Window, files, clock, background work | None | Add support for another operating system |
| Input | Devices, action mapping, rebinding, touch gestures | Platform | Add motion controls |
| World | Environments ([2D, 2.5D, 3D](world-environments.md)), objects and their parts, scenes, templates, level streaming | None | Swap whole-level loading for streaming |
| Assets | Importers, cache, live reload, content packs | Platform | Add an importer for a new model format |
| Saves | Save format, storage, version upgrades, autosave | World, Platform | Swap local saves for cloud saves |
| Rendering | Graphics backend, 2D, 3D, camera, lighting, materials, particles, screen effects | Platform, World, Assets | Swap realistic lighting for a cartoon look |
| Animation | Clips, blending, skeletons, sprite animation, foot and hand placement | World, Assets | Add ragdolls by connecting to Physics |
| Physics | Collision shapes, movement and forces, character movement, ray tests, triggers | World | Swap 3D physics for a simple 2D version |
| Audio | Playback, mixer, 3D sound, music, effects | Platform, World, Assets | Add music that reacts to danger |
| Interface | Layout, controls, text, themes, translation, in-game display | Input, Rendering, Assets | Swap the theme without touching the menus |
| AI | Pathfinding, senses, decision making, group behaviour | World, Physics | Swap the decision maker, keep the pathfinding |
| World Building | Terrain, blocks, generators, biomes, plants and props | World, Assets | Add a dungeon generator |
| Gameplay | Stats, items, abilities, quests, dialogue, crafting, factions | World | Leave out crafting, add a magic system |
| Networking | Connections, object syncing, lag handling, lobbies, voice | Platform, World | Swap player-hosted games for dedicated servers |
| Modding | Mod loader, script runner, permissions, load order, conflict checks | Assets | Add a second scripting language |
| Tools | Editor, inspector, console, profiler, packaging | World, Assets, Rendering, Interface | Add an editor panel for your quest system |

## How modules are swapped, modified and extended

Every module publishes a contract: a short list of what it can be asked to do and what it announces. Other modules use the contract and never reach inside, which is what makes a replacement possible.

| Change | What you do | Physics example |
| --- | --- | --- |
| Swap | Supply another module that meets the same contract, then name it in the project settings | Replace 3D physics with a 2D version |
| Modify | Replace or adjust one sub-module and leave the rest alone | Change character movement, keep collision |
| Add on | Attach a new sub-module with a contract of its own | Add water and floating objects |

Four rules keep this working as the engine grows:

1. Each module states its name, version, contract and needs in a small file, so the kernel can refuse a bad match with a clear message.
2. Needs never run in a circle. If two modules must react to each other, they use messages.
3. A contract can gain features freely. Removing or changing one requires a new version number.
4. The engine's own modules load the same way yours do, with no private shortcuts.

There are two limits. Replacing the kernel means updating every module, so it is replaceable only in principle. A swapped module must also cover the features your game uses: a 2D physics module cannot run a 3D level.

## Choices still open

The module list holds whichever way these go. They decide what gets built first and how deep each module needs to be.

- **First game:** a block world would put World Building and Rendering first. A story game would put Gameplay and Interface first.
- **Form of mods:** data files are easiest to make and safest to run, scripts allow new behaviour, and full code allows anything but carries the most risk. The suggestion so far is data files plus scripts for players, and full code for engine modules.
- **Programming language:** settled. The engine is written in C++.
