# The model editor

The model editor makes the players, enemies, items, blocks and tiles for a game, with no code. Each model is a set of boxes called parts.

![The model editor](images/model-editor.png)

## Starting

Run `accursed_editor.exe` and choose a game's `game.txt`. Models are saved in that game's `models` folder.

1. Under **Make a**, choose Player, Enemy, Item, Block or Tile.
2. Under **Start from**, double-click a base model. The number at the end of its name is how many parts it has. `Block_Base_Model_6` has a head, a torso, two arms and two legs.
3. Change it, type a name at the top right and press **Save**.

One unit is as long as one block. The front of a model faces you in the **Front** view.

## Tools

| Tool | What it does |
| --- | --- |
| Move | Drag a part to move it |
| Resize | Drag a side of a part to stretch it. Looking straight at a part, drag near an edge |
| Paint | Pick a color, then click parts |

- **Step** sets how far each drag jumps. A step of 1/16 block matches one pixel of a 16 by 16 block.
- **Add**, **Copy**, **Mirror** and **Delete** change which parts there are. Mirror adds the same part on the other side, so you only need to make one arm.
- The boxes on the right take exact numbers. Turn is in degrees.
- Drag the background, or use the right mouse button, to turn the view. The wheel zooms, and the middle button slides.

| Keys | |
| --- | --- |
| Ctrl+S | Save |
| Ctrl+Z, Ctrl+Y | Undo, redo |
| Ctrl+D, Ctrl+M | Copy, mirror |
| Delete | Delete the part |

## Comparing sizes

A model is shown alone at first. **Next to** puts it beside a plain block, a plain tile or any model you have saved, or stands it in one of your scenes where the player starts.

## Using a model in a game

Name it in a scene or a template:

```
[object player]
model = player/hero
controls = player
```

The object's size comes from the model unless you set `size`. That changes only the space it takes up, and does not stretch the model. If the game is open, it updates when you save.

## For modders

- **More base models:** put model files in `base-models`, in the folder for their mode. A game can also have its own `base-models` folder.
- **More modes:** add a line to `modelKinds()` in [model_editor.cpp](../engine/editor/src/model_editor.cpp) and a folder of base models with the same name.
- **Tools:** what the mouse does is in [viewport.cpp](../engine/editor/src/viewport.cpp). The window itself is in [main.cpp](../engine/editor/app/main.cpp).

## Not built yet

- **Skins:** a separate layer for drawing on the sides of each part. For now, each part has one color.
- **Structures:** buildings made from your blocks and tiles, placed into worlds as they are generated.
- **Landscapes:** making 3D block worlds and 2D tile worlds.
- **Animation:** parts do not move on their own.
