# The model editor

The model editor makes the players, enemies, items, blocks and tiles for a game, with no code. Each model is a set of parts. A part starts as a box or another simple shape, and can be edited into any shape. The tools and their keys work like Blender's.

![The model editor](images/model-editor.png)

## Starting

Run `accursed_editor.exe` and choose a game's `game.txt`. Models are saved in that game's `models` folder.

1. Under **Make a**, choose Player, Enemy, Item, Block or Tile.
2. Under **Start from**, double-click a base model. The number at the end of its name is how many parts it has. `Block_Base_Model_6` has a head, a torso, two arms and two legs.
3. Change it, type a name at the top right and press **Save**.

One unit is one meter, which is one block or tile. The full block is 1 x 1 x 1 meters, the full tile is 1 x 1 meters, and every base player is 2 meters tall. The front of a model faces you in the **Front** view.

## Tools

| Tool | What it does |
| --- | --- |
| Move | Drag a part to move it, or drag a colored handle to move it in one direction |
| Rotate | Drag a part to turn it, or drag a colored ring to turn it around one direction |
| Resize | Drag a side of a part to stretch it. Looking straight at a part, drag near an edge |
| Paint | Pick a color, then click parts |

- **Step** sets how far each drag jumps. A step of 1/16 block matches one pixel of a 16 by 16 block. **Free** turns the jumps off.
- **Add** adds the shape chosen next to it: a box, cylinder, cone, ball or wedge.
- **Copy**, **Mirror** and **Delete** work on every selected part. Mirror adds the same part on the other side, so you only need to make one arm.
- Hold Shift and click to select several parts. The boxes on the right show the last one.
- The boxes on the right take exact numbers. Turn is in degrees.
- Drag the background, or use the middle or right mouse button, to turn the view. Hold Shift to slide it instead. The wheel zooms.
- **Grid** shows the floor. One square is one block. Red is left and right, blue is front and back, and green is up and down.

## Keys, as in Blender

Press a key, move the mouse, then click to finish. A right click or Esc puts everything back.

| Key | |
| --- | --- |
| G, R, S | Move, rotate, scale what is selected |
| then X, Y or Z | Only in that direction. With Shift, in every direction but that one. Unlike in Blender, **Y is up** |
| then a number | An exact amount, such as `G` `X` `1.5` `Enter` |
| Shift+D | Copy the parts and move the copies |
| A, Alt+A | Select everything, or nothing |
| B | Drag a box around what to select |
| X or Delete | Delete |
| Tab | Start or stop editing the part's shape |
| 1, 3, 7 on the number pad | Look from the front, the side or the top. With Ctrl, from the opposite side |
| 5 on the number pad | Turn perspective on or off |
| . and Home | Look at what is selected, or at everything |
| Ctrl+S, Ctrl+Z, Ctrl+Y | Save, undo, redo |
| Ctrl+D, Ctrl+M | Copy next to it, mirror |

## Editing a shape

Select a part and press **Edit shape** or Tab. Then choose **Points**, **Edges** or **Faces** (keys 1, 2 and 3), click some, and use the tools above on them. These work only here:

| Tool | Key | What it does |
| --- | --- | --- |
| Extrude | E | Pulls new sides out of the selected faces or edges |
| Inset | I | Makes a smaller face inside each selected face |
| Loop cut | Ctrl+R | Cuts all the way around. Point at an edge, and turn the wheel for more cuts |
| Subdivide | | Cuts each selected face into smaller ones |

For example, to put a spike on a box: select its top face, press I and click, press E and click, then press S and make it small.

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
- **More shapes to add:** add a line to `shapeKinds()` in [mesh_tools.cpp](../engine/editor/src/mesh_tools.cpp). The tools that change shapes are in the same file.
- **Shapes in model files:** a part can have `points` and `faces`. Points go from -0.5 to 0.5 and are stretched to the part's size. Each face lists its points by number, starting at 0.
- **Tools:** what the mouse and the keys do is in [viewport.cpp](../engine/editor/src/viewport.cpp). The window itself is in [main.cpp](../engine/editor/app/main.cpp).

## Not built yet

- **More of Blender:** bevel, knife, merging points, joining parts, parts that follow another part, choosing the point a part turns around, modifiers, smooth shading and sculpting.

- **Skins:** a separate layer for drawing on the sides of each part. For now, each part has one color.
- **Structures:** buildings made from your blocks and tiles, placed into worlds as they are generated.
- **Landscapes:** a mode for shaping the [block and tile worlds](making-a-game.md#worlds-of-blocks-and-tiles) here instead of in a text file.
- **Animation:** parts do not move on their own.
