# Lua widgets: the reference

Every function, callback and field a HUD widget has, by topic: what it takes, what it gives back, and where it does something you might not expect.

https://github.com/user-attachments/assets/2dbeddd2-1b19-4d20-9e02-9f3f26ef8b9e

*Escalation with its widgets and the Minimalistic Left Sidebar, in a build with `LUA_WIDGETS_ENABLE 1`. The feature is off in every mod's build for now: a mod turns it on in its `config_*.h`.*

New to this? Start with [the guide and the example widgets](../src/widgets/examples/README.md), then come back to look things up.

| | |
|---|---|
| **A widget is** | one Lua file directly in `widgets\`, in one of the mod's archives or, for single-player games, beside the game's exe |
| **Language** | Lua 5.1, run by LuaJIT |
| **Everything is in** | one table, `TA` |
| **A widget can** | draw, read what the player can already see, and save its own settings |
| **A widget cannot** | give orders by itself, touch the simulation, or reach files, programs or the network |

- [Find something](#find-something)
- [How to read an entry](#how-to-read-an-entry)
- [Describing the widget](#describing-the-widget)
- [What the game calls](#what-the-game-calls)
- [The screen](#the-screen)
- [Drawing](#drawing)
- [Pictures](#pictures)
- [Areas: what the mouse does on a widget](#areas-what-the-mouse-does-on-a-widget)
- [Units](#units)
- [What a unit costs and does](#what-a-unit-costs-and-does)
- [Buttons and the build menu](#buttons-and-the-build-menu)
- [The minimap](#the-minimap)
- [The game's state and time](#the-games-state-and-time)
- [Saving and the log](#saving-and-the-log)
- [Limits and errors](#limits-and-errors)
- [What Lua has](#what-lua-has)
- [For TADR's developers](#for-tadrs-developers)

## Find something

### By what you want to do

| You want to | Use |
|---|---|
| replace one of TA's HUD parts | `replaces` in [`TA.Widget`](#tawidget) |
| fit the widget to any screen | [`TA.ScreenSize`](#tascreensize) and [`widget:Resize`](#widgetresize) |
| make a frame or button of any size from one small picture | [`TA.DrawPanel`](#tadrawpanel) |
| mark a unit on the map: a ring, a health bar, its range | [`TA.UnitArea`](#taunitarea) and [`TA.DrawCircle`](#tadrawcircle) |
| show what a wreck or tree is worth | [`TA.FeatureUnderMouse`](#tafeatureundermouse) |
| stop clicks from going through to the map | [`TA.CoverArea`](#tacoverarea) |
| show everything a builder can make, on one page | [`TA.BuildMenu`](#tabuildmenu) |
| draw a menu for one unit type, which the unit's Lua script answers | [`TA.UnitMenu`](#taunitmenu) and [`TA.UnitMenuPress`](#taunitmenupress) |
| know who plays, and who is you, an ally or an enemy | [`TA.Players`](#taplayers) |
| use the art of the player's own side | `prefix` of [`TA.Me`](#tame) |
| show how the allies' metal and energy are doing | [`TA.Players`](#taplayers) |
| know what a unit costs and does | [`TA.UnitInfo`](#taunitinfo) with a name |
| get all units that fit some criteria | [`TA.UnitInfo`](#taunitinfo) with a [filter](#filters) |
| treat some units differently in the UI | [`TA.UnitInfo`](#taunitinfo) with both, or a table by unique name |
| add a keyboard shortcut | [`widget:KeyDown`](#widgetkeydown) and [`TA.PressButton`](#tapressbutton) |
| remember a choice of the player's | [`TA.Save`](#tasave) |
| find out why a widget stopped | [Limits and errors](#limits-and-errors) |

### Every function

| Function | What it does |
|---|---|
| [`TA.BuildMenu`](#tabuildmenu) | everything the selected builder can make, from all its pages |
| [`TA.ButtonArea`](#tabuttonarea) | a place that acts as one of TA's buttons |
| [`TA.ButtonImage`](#tabuttonimage) | a button as TA has drawn it |
| [`TA.ButtonUnderMouse`](#tabuttonundermouse) | the button the pointer is on |
| [`TA.ClockTime`](#taclocktime) | the time of day |
| [`TA.Color`](#tacolor) | a colour, also a see-through one |
| [`TA.CoverArea`](#tacoverarea) | a place that lets no clicks through |
| [`TA.DrawAnimation`](#tadrawanimation) | a moving sprite of the game, such as an explosion |
| [`TA.DrawBox`](#tadrawbox) | a filled box or an outline |
| [`TA.DrawCameraBox`](#tadrawcamerabox) | the box of what the camera sees, on a minimap |
| [`TA.DrawCircle`](#tadrawcircle) | a ring or a disc |
| [`TA.DrawImage`](#tadrawimage) | a picture |
| [`TA.DrawLine`](#tadrawline) | a line |
| [`TA.DrawPanel`](#tadrawpanel) | a picture cut in nine, for a panel of any size |
| [`TA.DrawText`](#tadrawtext) | a line of text |
| [`TA.FeatureUnderMouse`](#tafeatureundermouse) | the wreck, tree or the like the pointer is on |
| [`TA.FrameRate`](#taframerate) | frames a second |
| [`TA.GameTime`](#tagametime) | how long the game has run |
| [`TA.ImageSize`](#taimagesize) | the size of a picture, and how many frames it has |
| [`TA.Include`](#tainclude) | runs a shared file |
| [`TA.Inside`](#tainside) | whether a point is in a box |
| [`TA.KeepOrders`](#takeeporders) | TA's panel stays on its orders |
| [`TA.Load`](#taload) | reads a saved value |
| [`TA.Log`](#talog) | writes to the game's log |
| [`TA.Me`](#tame) | you, as one of the players |
| [`TA.MegamapImage`](#tamegamapimage) | the map as the megamap draws it, sharp at any size |
| [`TA.MinimapArea`](#taminimaparea) | a place that acts as TA's minimap |
| [`TA.MinimapImage`](#taminimapimage) | TA's minimap as a picture |
| [`TA.MinimapSize`](#taminimapsize) | the size of that picture |
| [`TA.MousePosition`](#tamouseposition) | where the pointer is |
| [`TA.OriginalArea`](#taoriginalarea) | where TA's own HUD part is |
| [`TA.PanelButtons`](#tapanelbuttons) | the buttons of TA's side panel |
| [`TA.PartArea`](#tapartarea) | where a HUD part is, TA's or a widget's |
| [`TA.Paused`](#tapaused) | whether the game is paused |
| [`TA.Player`](#taplayer) | one player |
| [`TA.Players`](#taplayers) | everyone in the game |
| [`TA.PressButton`](#tapressbutton) | presses one of TA's buttons for the player |
| [`TA.Redraw`](#taredraw) | `Draw` runs with the next frame |
| [`TA.Resources`](#taresources) | metal and energy |
| [`TA.Save`](#tasave) | keeps a value for the next game |
| [`TA.Scale`](#tascale) | screen pixels to one unit |
| [`TA.ScreenSize`](#tascreensize) | the size of the screen |
| [`TA.SelectedUnits`](#taselectedunits) | the units the player has selected |
| [`TA.TextSize`](#tatextsize) | how much room a text takes |
| [`TA.Time`](#tatime) | a running clock |
| [`TA.UnitArea`](#taunitarea) | where a unit is on the screen |
| [`TA.UnitImage`](#taunitimage) | a unit's build picture |
| [`TA.UnitInfo`](#taunitinfo) | what a unit costs and does, by name; or all units that fit a filter |
| [`TA.UnitMenu`](#taunitmenu) | the values the selected unit's Lua script has set for its menu |
| [`TA.UnitMenuPress`](#taunitmenupress) | tells that script what the player chose |
| [`TA.UnitUnderMouse`](#taunitundermouse) | the unit the pointer is on |
| [`TA.Widget`](#tawidget) | describes the widget, once in every file |

## How to read an entry

- `[, x]` in a signature: you can leave it out.
- `-->` is what it gives back.
- **"Nothing"** means no value: `nil` in a variable, so `if not r then return end` works. Functions that can give nothing say so.
- **In `Draw` only** means an error anywhere else. The rest can be called at any time, also from `Start` or `KeyDown`.
- A **unit** of size is one pixel up to 1080 rows, and more above that: see [The screen](#the-screen).
- **A unit's unique name** is always in capitals when the game gives it to you, such as `"ARMCOM"`. When you give one, any case works.

## Describing the widget

### TA.Widget

```lua
TA.Widget{ name = ..., ... }  --> widget
```

Every file calls it exactly once. It gives back the same table, and the [callbacks](#what-the-game-calls) are added to that. You can keep anything else in it too.

| Field | Default | Meaning |
|---|---|---|
| `name` | the file's name | Shown in the HUD settings, up to 63 letters. |
| `description` | none | The same, up to 127 letters. |
| `author` | none | Who made it. |
| `replaces` | nothing | The [HUD part](#hud-parts) it stands in for, or a list of them. Leave it out for a widget that only adds something. |
| `enabled` | `true` | `false`: off until the player switches it on. Once the player has chosen, that choice counts, in single-player games. In multiplayer it is always as the file says. |
| `layer` | 0 | Higher numbers are drawn over the others, and get clicks and keys first. |
| `refresh` | 1/30 | Seconds between two calls of `Draw`. `0`: every frame. `false`: only after [`TA.Redraw`](#taredraw). |
| `images` | none | `{ name = "widgets/images/x.png" }`, or [the game's own art](#the-games-own-art). When `Start` runs, `widget.images.name` is the picture to draw. |
| `fonts` | none | `{ name = "widgets/fonts/x.ttf" }`, or one of TA's own such as `"fonts/armfont.fnt"`, at most 8. The name is then a `font` for [`TA.DrawText`](#tadrawtext). |

- **The file itself runs when the game loads the list of widgets, also when the widget is off.** Keep the real work for `Start`. The screen's size is not known before that.
- **Add the callbacks while the file runs.** One added later is never called.
- A missing picture or font stops the widget, with the file's name as the reason.
- Pictures are PNG (8 bits a channel, not interlaced) or PCX (256 colours), up to 4096 pixels a side, or a sprite of a GAF, which can be larger.

### HUD parts

| Name | Part |
|---|---|
| `"minimap"` | the minimap |
| `"sidepanel"` | the build and order panel |
| `"topbar"`, or `"top"` | the resource bar |
| `"bottombar"`, or `"bottom"` | the unit info bar |
| `"left"` | the minimap and the side panel together |

A widget that replaces a part runs only with the **Minimalistic Left Sidebar** on and that part set to **Widget**. A mod turns the sidebar on with `MinimalisticLeftSidebar = TRUE;` in its `.ini`, a player in the HUD settings. Switching such a widget on in the HUD settings sets the part. Until then it waits, and TA's original shows.

If two widgets want the same part, the one with the lower `layer` gets it. The other waits.

### TA.Include

```lua
TA.Include("widgets/common/look.lua")  --> what the file returns
```

Runs another file under `widgets/` in this widget, and gives back the first value it returns. Only files *directly* in `widgets/` are widgets, so a folder under it is the place for shared ones.

It runs the file each time you call it, so call it once at the top and keep the answer. A file that is not there is an error.

## What the game calls

Write the ones you need; all are optional.

```lua
function widget:Draw()
	TA.DrawText("Hello", 8, 40)
end
```

**The order:** the file runs, then `Start`, `Resize`, and from then on `Update` and `Draw` with the frames, until `Stop`.

### widget:Start

It is about to run: a game has finished loading, or the player switched it on. Its pictures and fonts are loaded. It can come again after `Stop`, with the same table, when the widget gets its HUD part back.

### widget:Stop

It will not run for now: the game ended, the player switched it off, or its part of the HUD went back to the original.

### widget:Resize

```lua
function widget:Resize(w, h)
```

Once after `Start`, and whenever the screen's size or the player's Size setting changes. The numbers are those of [`TA.ScreenSize`](#tascreensize).

### widget:Update

```lua
function widget:Update(seconds)
```

Every frame, with the time since the last one (at most 1).

### widget:Draw

The only place where drawing works, and where [areas](#areas-what-the-mouse-does-on-a-widget) are set. What it draws stays on the screen until the next `Draw`, which starts again from nothing.

How often it runs is up to `refresh`. The minimap, the camera's box and TA's buttons stay live in between.

### widget:MouseDown

```lua
function widget:MouseDown(x, y, button)  --> true to take it
```

`button` is `"left"`, `"right"` or `"middle"`. A fast second click is simply another one.

**It is called for a press anywhere on the screen**, so look where it was, with [`TA.Inside`](#tainside). If you return `true`, the moves and the release that follow come to this widget, and the game sees none of it.

It is not called on a `MinimapArea` or `ButtonArea`, on TA's own HUD parts, or while a TA menu is open.

### widget:MouseMove

```lua
function widget:MouseMove(x, y)
```

Only between a press this widget took and its release. To see what the pointer is over at other times, use [`TA.MousePosition`](#tamouseposition) in `Draw`.

### widget:MouseUp

```lua
function widget:MouseUp(x, y, button)
```

The release of a press this widget took.

### widget:MouseWheel

```lua
function widget:MouseWheel(x, y, notches)  --> true to take it
```

`notches` is above 0 when the wheel turns away from the player. Like `MouseDown`, it comes from anywhere on the screen.

### widget:KeyDown

```lua
function widget:KeyDown(key, shift, ctrl, alt)  --> true to take it
```

Return `true` and neither TA nor a widget below gets the key. It comes again while the key is held down. The last three are true or false.

| Keys | Names |
|---|---|
| letters and digits | `"A"` to `"Z"` (**always capitals**), `"0"` to `"9"` |
| function keys | `"F1"` to `"F12"`, but not `"F10"`, which Windows keeps |
| number pad | `"Num0"` to `"Num9"` |
| arrows | `"Left"`, `"Right"`, `"Up"`, `"Down"` |
| others | `"Space"`, `"Tab"`, `"Backspace"`, `"Insert"`, `"Delete"`, `"Home"`, `"End"`, `"PageUp"`, `"PageDown"` |
| signs | what the key types without Shift on the player's keyboard, such as `","`, `"."`, `";"` |

- Any other key, such as Escape or Enter, never reaches a widget.
- Nor does a key pressed with Alt alone. `alt` is true only together with Ctrl.
- Nothing comes while the player types in the chat or on the whiteboard, or while a TA menu is open.

### widget:KeyUp

```lua
function widget:KeyUp(key, shift, ctrl, alt)  --> true to take it
```

The same for the release. It also comes for keys this widget did not take.

## The screen

**Write sizes as they should look at 1080p.** Up to 1080 rows, one unit is one pixel. On a larger screen the game makes everything larger by itself, and the player can change it further with **Size** in the HUD settings. Every place and size in this reference is in those units unless it says *TA's pixels*.

Places are from the top left corner. Yours are rounded to whole units.

### TA.ScreenSize

```lua
TA.ScreenSize()  --> w, h
```

In units, so not always whole numbers. Known from `Start` on.

### TA.Scale

```lua
TA.Scale()  --> number
```

Screen pixels to one unit: 1 at 1080p, 2 at 2160p, unless the player changed the Size. Only needed to choose a larger picture, say.

### TA.MousePosition

```lua
TA.MousePosition()  --> x, y
```

### TA.Inside

```lua
TA.Inside(px, py, x, y, w, h)  --> true or false
```

Whether the point `px, py` is in the box. The box's right and bottom edges no longer belong to it.

### TA.OriginalArea

```lua
TA.OriginalArea(part)  --> x, y, w, h
```

Where TA's own part is on the screen. Nothing while it is hidden or a widget has its place. `part` is a [name](#hud-parts) of a single part, not `"left"`.

### TA.PartArea

```lua
TA.PartArea(part)  --> x, y, w, h
```

Where the part is, whoever shows it: TA's own, or the widget in its place. Nothing while neither shows.

For a widget it is the box around all its [areas](#areas-what-the-mouse-does-on-a-widget), so a widget without any gives nothing.

### TA.Redraw

```lua
TA.Redraw()
```

`Draw` is called with the next frame, whatever `refresh` says.

## Drawing

**In `Draw` only**, apart from [`TA.TextSize`](#tatextsize) and [`TA.Color`](#tacolor). Later things are drawn over earlier ones.

### TA.Color

```lua
TA.Color(r, g, b [, a])  --> colour
```

`r`, `g` and `b` go from 0 to 255, `a` from 0 (cannot be seen) to 1 (solid, the default).

A solid colour can also be written as `0xRRGGBB`. The game shows 256 colours, so yours becomes the nearest of those.

### TA.DrawBox

```lua
TA.DrawBox(x, y, w, h, color [, border])
```

Filled. With `border` it is only an outline, that thick, inside the box.

### TA.DrawLine

```lua
TA.DrawLine(x1, y1, x2, y2, color)
```

### TA.DrawCircle

```lua
TA.DrawCircle(x, y, radius, color [, border])
```

Around the point `x, y`. Filled. With `border` it is only a ring, that thick, inside the circle.

### TA.DrawText

```lua
TA.DrawText(text, x, y [, style])
```

One line of text, its top at `y`. A line break does not start a new line.

| In `style` | Default | Meaning |
|---|---|---|
| `size` | 14, or the letters' own height for one of TA's fonts | The height of the line, 1 to 200. |
| `color` | white | |
| `bold` | `false` | Not for TA's own fonts. |
| `shadow` | `false` | A dark edge, for text on the map. |
| `align` | `"left"` | What `x` is: the `"left"`, `"center"` or `"right"` of the text. |
| `font` | Tahoma | A name from the widget's `fonts`, or a font Windows has. |
| `enlarge`, `shrink` | `"smooth"`, `"average"` | [How the letters are resized](#how-a-picture-is-resized). Only for TA's own fonts: the others are drawn anew at each size. |

- A text over 500 bytes is not drawn at all.
- TA's own fonts are small pictures of letters: crisp at their own height, softer at others. `enlarge = "sharp"` keeps them crisp at any larger size, `"nearest"` at 2, 3 or 4 times their height. The text takes the same room either way. A letter the font lacks is left out.
- Save the file as UTF-8 for letters outside English.
- Make the style table once, outside `Draw`, and use it again.

### TA.TextSize

```lua
TA.TextSize(text [, style])  --> w, h
```

How much room [`TA.DrawText`](#tadrawtext) takes with the same style. Works anywhere.

### TA.DrawImage

```lua
TA.DrawImage(image, x, y [, w, h [, opacity]])
TA.DrawImage(image, x, y, w, h, { opacity = ..., frame = ..., part = ..., enlarge = ..., shrink = ... })
```

| `image` is from | `w` and `h` | `opacity`, `frame`, `part` |
|---|---|---|
| `widget.images`, [`TA.UnitImage`](#taunitimage) | the picture's own size if you leave them out | works |
| [`TA.MinimapImage`](#taminimapimage), [`TA.ButtonImage`](#tabuttonimage) | **needed** | ignored |
| [`TA.MegamapImage`](#tamegamapimage) | the size it was made for if you leave them out | ignored |

| Option | Default | Meaning |
|---|---|---|
| `opacity` | 1 | 0 to 1. |
| `frame` | 1 | Which frame of a sprite. The first is 1. |
| `part` | all of it | `{ left, top, width, height }` in the picture's pixels: only that is drawn, filling `w` by `h`. Its own size if you leave those out. |
| `enlarge`, `shrink` | `"smooth"`, `"average"` | How it is made larger or smaller, see [below](#how-a-picture-is-resized). For the minimap and buttons too. |

```lua
TA.DrawImage(self.images.stop, x, y, nil, nil, { frame = 2 })
TA.DrawImage(self.images.sheet, x, y, 64, 64, { part = { 128, 0, 32, 32 } })
```

A frame the picture lacks, or a part that is not all in it, is an error. `nil` is an error. `TA.UnitImage` and `TA.ButtonImage` can give nothing, so check first.

#### How a picture is resized

`enlarge` counts where the picture gets larger than it is, `shrink` where it gets smaller. Give both and each is used when it fits; width and height are looked at on their own. [`TA.DrawPanel`](#tadrawpanel) and [`TA.DrawAnimation`](#tadrawanimation) take them too, and [`TA.DrawText`](#tadrawtext) for TA's own fonts.

| `enlarge` | What you see | Good for |
|---|---|---|
| `"smooth"` (default) | Blends from one pixel to the next, a little soft. | photos, build pictures, soft art |
| `"nearest"` | Every pixel is one of the picture's, in its own colour. At 2 or 3 times the size it is perfect squares; at 1.5 times some are wider than others. | small sprites at 2, 3 or 4 times |
| `"sharp"` | Squares as well, but all of one width: where an edge falls inside a screen pixel, that pixel is a mix. | small sprites at any size, buttons |

| `shrink` | What you see | Good for |
|---|---|---|
| `"average"` (default) | Each pixel is the average of all it stands for. Nothing is lost, thin lines get paler. | nearly everything |
| `"nearest"` | One pixel of them is taken and the others are dropped. Crisp, in the picture's own colours, but thin lines can vanish. | halving art made of squares |
| `"smooth"` | Blends the two pixels around the middle. Crisper than the average. | a little smaller, down to about half |

```lua
TA.DrawImage(self.images.stop, x, y, w, h, { enlarge = "sharp" })
TA.DrawImage(TA.MinimapImage(), x, y, w, h, { enlarge = "nearest", shrink = "nearest" })
```

- The sizes that count are screen pixels: on a larger screen [the game enlarges](#tascale) a picture you draw at its own size.
- The screen has 256 colours, so each mix is the nearest of those. `"nearest"` is the only one that never changes a colour.
- `"nearest"` is also the quickest, above all for large animations.

### TA.DrawAnimation

```lua
TA.DrawAnimation(image, x, y [, { time = ..., loop = ..., scale = ..., opacity = ..., enlarge = ..., shrink = ... }])  --> playing
```

Plays a sprite of a GAF at the game's own speed. Call it in every `Draw`: it picks the frame for the moment. `x, y` is where the sprite's own point goes, such as the middle of an explosion or the tip of a cursor, so frames of different sizes stay in place.

| Option | Default | Meaning |
|---|---|---|
| `time` | `TA.Time()` | Seconds since it began. Use `TA.GameTime()` for one that stops when the game is paused. |
| `loop` | `true` | `false`: once only. After its end nothing is drawn and you get `false`. |
| `scale` | 1 | 2 is twice as large. |
| `opacity` | 1 | 0 to 1. |
| `enlarge`, `shrink` | `"smooth"`, `"average"` | [How it is resized](#how-a-picture-is-resized). |

```lua
if self.began and not TA.DrawAnimation(self.images.boom, 400, 300, { time = TA.Time() - self.began, loop = false }) then
	self.began = nil
end
```

### TA.DrawPanel

```lua
TA.DrawPanel(image, x, y, w, h [, { border = ..., tile = ..., scale = ..., opacity = ..., frame = ..., part = ..., enlarge = ..., shrink = ... }])
```

Cuts the picture in nine, three by three. The corners keep their shape, the edges grow along one side only, and the middle fills the rest. So one small PNG makes a frame, a window or a button of any size.

| Option | Default | Meaning |
|---|---|---|
| `border` | a third of the picture | How much of the picture's sides is its frame, in the picture's pixels: one number, or `{ left, top, right, bottom }`. |
| `tile` | `false` | `true`: the edges and the middle repeat, for metal and other textures. Otherwise they stretch. |
| `scale` | 1 | `0.5` draws the frame and the tiles at half size, for a picture with twice the detail. |
| `opacity` | 1 | 0 to 1. |
| `frame`, `part` | the first, all of it | As in [`TA.DrawImage`](#tadrawimage). The borders are then those of the part. |
| `enlarge`, `shrink` | `"smooth"`, `"average"` | [How it is resized](#how-a-picture-is-resized): the corners, edges and middle each on their own. |

```lua
TA.DrawPanel(widget.images.metal, x, y, w, h, { border = 12, tile = true })
```

- It takes the pictures of `widget.images` and `TA.UnitImage`, not the minimap or TA's buttons.
- Borders that leave nothing in the middle of the picture are an error.

## Pictures

Your own pictures are in `widget.images`, see [`TA.Widget`](#tawidget).

### The game's own art

`images` and `fonts` take any file of the game, by its path in the archives. If the mod has its own file of that name, you get that one.

| File | Write | What you get |
|---|---|---|
| `.gaf` | `"anims/commongui.gaf:ARMSTOP"` | One sprite: the file, a colon and the sprite's name, in any case. It can have several frames, and see-through places. |
| `.pcx` | `"bitmaps/armguitoptile.pcx"` | The whole picture, with nothing see-through. Use `part` for a piece of it. |
| `.fnt` | `"fonts/armfont.fnt"` | One of TA's fonts, for `fonts`. |

| Where | What is there |
|---|---|
| `anims/commongui.gaf` | The panel's buttons of both sides (`ARMSTOP`, `CORATTACK` and so on), `SLIDERS`, `CHECKBOX`, `LISTBOX`, `BUTTONS0` |
| `anims/cursors.gaf` | The pointers: `cursormove`, `cursorattack`, `cursorhourglass` |
| `anims/fx.gaf` | Explosions, smoke and fire |
| `bitmaps` | The menus' backgrounds and the panels' metal |
| `bitmaps/glamour` | Large pictures of units |
| `fonts` | TA's letters |

- A name that is not there stops the widget, and the reason lists the names the file has.
- The frames of a button are its states. Of `SLIDERS` or `BUTTONS0` they are different pieces, each with its own size: ask [`TA.ImageSize`](#taimagesize).
- Files can differ between mods. For a widget that must run in all of them, `commongui.gaf` and `cursors.gaf` are the safest.
- A sprite drawn at its own size shows exactly as in the file. Otherwise it is [resized](#how-a-picture-is-resized) like any picture, but one over a million screen pixels large may be drawn as `"nearest"`, unless you say how.
- Some mods have empty files: in Total Mayhem, the art of many build pages, such as `anims/armck1.gaf`. One of those counts as not there, and stops the widget.
- Unit pictures are easier with [`TA.UnitImage`](#taunitimage): some mods keep them in another folder.

#### What a sprite costs

The game keeps the GAF files it has loaded until it closes: those of its effects, pointers, buttons and weapons. A sprite of one of them is drawn from the game's own copy, so **it adds next to nothing to the widget's memory**, however large the explosion.

| The file | Is read from | Counts in the [limits](#limits-and-errors) |
|---|---|---|
| a GAF the game has loaded | the game's own copy | no |
| any other GAF | a copy loaded for the widgets, shared by all that use it | the whole file, not only the sprite |
| a PCX or PNG | a copy of the widget's own | yes |
| a font | a copy loaded for the widgets | no |

The game's log has a line for each GAF: `the game's own copy` or `loaded for the widgets`. You have nothing to do for this, and nothing to wait for: widgets start only when the game has finished loading.

### TA.ImageSize

```lua
TA.ImageSize(image [, frame])  --> w, h, frames, x, y
```

The size of a picture, or of one frame of it, in its own pixels, and how many frames it has (1 for all but a sprite). `x, y` is the sprite's own point, see [`TA.DrawAnimation`](#tadrawanimation). Not for the minimap or TA's buttons. Works anywhere.

### TA.UnitImage

```lua
TA.UnitImage(name)  --> image
```

The unit's build picture from the mod: the one TA's own menu shows for it when the selected unit can build it, else the one in `unitpics`. Nothing if it has none. You can call it in every `Draw`: the picture is read once, so two builders with different pictures of one unit show the first.

### TA.ButtonImage

```lua
TA.ButtonImage(button)  --> image
```

The button as TA has drawn it, text and state included, at `button.w` by `button.h`. An order's state ("FIRE AT WILL") is easiest to show this way.

Ask for it in each `Draw`. It gives nothing for a button of [`TA.BuildMenu`](#tabuildmenu) that is not on the page TA shows; use `TA.UnitImage(button.unit)` there.

## Areas: what the mouse does on a widget

A picture alone lets every click through to the map. **In `Draw` only**, say what a place is. It holds until the next `Draw`.

### TA.CoverArea

```lua
TA.CoverArea(x, y, w, h)
```

Solid: the map under it gets no clicks. Widgets still get them in [`widget:MouseDown`](#widgetmousedown).

### TA.MinimapArea

```lua
TA.MinimapArea(x, y, w, h)
```

It acts as TA's own minimap does, with every click, drag and order.

### TA.ButtonArea

```lua
TA.ButtonArea(button, x, y, w, h)
```

It acts as that button of TA's does, also with the right button and with Shift. This is the way to build a clickable button: no `MouseDown` needed.

## Units

**A widget sees what the player can see in TA, and no more.** In a replay, that is the player being watched.

### TA.UnitUnderMouse

```lua
TA.UnitUnderMouse()  --> unit
```

Nothing if the pointer is on no unit, or on one the player cannot see.

### TA.UnitArea

```lua
TA.UnitArea(unit)  --> x, y, w, h
```

Where the ground under a unit is on the screen now, for a unit from [`TA.UnitUnderMouse`](#taunitundermouse) or [`TA.SelectedUnits`](#taselectedunits). A tall unit reaches above it, and an aircraft has the box where it flies.

- The box can be partly or wholly off the screen.
- Nothing if the unit is gone, if the player no longer sees it, or while the megamap is open.
- Set `refresh = 0` in [`TA.Widget`](#tawidget), or what you draw around a unit trails behind when the map scrolls.
- Ranges and other distances on the map are in map pixels. Divide them by [`TA.Scale`](#tascale) to draw them:

```lua
function widget:Draw()
	local unit = TA.UnitUnderMouse()
	local info = unit and unit.name and TA.UnitInfo(unit.name)
	if not info then return end
	local x, y, w, h = TA.UnitArea(unit)
	if x then TA.DrawCircle(x + w / 2, y + h / 2, info.range / TA.Scale(), 0xFF6040, 1) end
end
```

### TA.SelectedUnits

```lua
TA.SelectedUnits()  --> { unit, unit, ... }
```

At most 500. An empty list if nothing is selected.

### A unit's fields

| Field | There when | Meaning |
|---|---|---|
| `id` | always | A number that stays the same while the unit lives. |
| `title` | always | Its name as TA shows it, such as `"Peewee"`. |
| `owner` | always | The player's name. |
| `player` | always | The player's `id`, for [`TA.Player`](#taplayer). |
| `mine` | always | Whether it is this player's. |
| `name` | yours, or not a commander or the like | Its unique name, for [`TA.UnitInfo`](#taunitinfo). Missing for another player's commander or decoy, which TA does not tell apart either. |
| `health`, `maxHealth` | the same | Hit points. |
| `kills` | yours | |
| `metalMake`, `metalUse`, `energyMake`, `energyUse` | yours | A second. |
| `building` | yours, while it builds | The unique name of what it is building. |
| `buildDone` | the same | How far that is, 0 to 1. |

Check a field before you use it.

### TA.FeatureUnderMouse

```lua
TA.FeatureUnderMouse()  --> feature
```

What stands on the map and is no unit, TA calls a feature: wrecks, trees, rocks, metal patches, steam vents. Nothing if the pointer is on none, on a unit, or on one that TA's own bar does not name.

| Field | There when | Meaning |
|---|---|---|
| `name` | always | Its unique name in the mod's files. |
| `title` | always | Its name as TA shows it, such as `"Tree"`. |
| `reclaimable` | always | Whether it can be reclaimed. |
| `metal`, `energy` | it can be destroyed | What reclaiming it gives. |

## Players

**A widget knows of an enemy what the game shows everyone, and no more.** Of you and your allies it also knows the metal and energy.

### TA.Players

```lua
TA.Players()  --> { player, player, ... }
```

Everyone who plays in this game, always in the same order. Those who are defeated but still in the game stay in the list. One who has left the game is gone from it, as from TA's scoreboard (F4), and the others keep their `id`. Spectators are not in it.

```lua
function widget:Draw()
	local y = 100
	for _, p in ipairs(TA.Players()) do
		if p.relation == "ally" then
			TA.DrawBox(10, y, 100 * p.metal.stored / math.max(1, p.metal.storage), 12, p.color)
			TA.DrawText(p.name, 10, y)
			y = y + 16
		end
	end
end
```

### TA.Player

```lua
TA.Player(id)  --> player
```

The player with that `id`, such as the owner of a unit: `TA.Player(unit.player).color`. Nothing if there is none.

In a replay, the seat you watch from can have a commander of its own. `TA.Player` gives its owner, without a `relation`; `TA.Players` leaves it out, because it did not play in that game.

### TA.Me

```lua
TA.Me()  --> player
```

You. In a replay, or for a spectator, that is the player being watched, and nothing while that is nobody in particular: a widget for a replay must do without it. It is the player whose units are `mine` and whose metal [`TA.Resources`](#taresources) gives.

All three can also be called while the file runs, to choose `images` by side:

```lua
local images = {}
for _, p in ipairs(TA.Players()) do
	images[p.prefix] = "anims/commongui.gaf:" .. p.prefix .. "PAN2"
end
```

### A player's fields

| Field | There when | Meaning |
|---|---|---|
| `id` | always | 1 to 10, the same for the whole game. On another player's computer the same player can have another one. |
| `name` | always | Two players can have the same one. |
| `relation` | there is a [`TA.Me`](#tame), except as [said above](#taplayer) | `"me"`, `"ally"` or `"enemy"`, as seen by that player. |
| `color` | always | The player's colour, ready for the drawing functions. |
| `side` | always | Such as `"ARM"` or `"CORE"`, as in [`TA.UnitInfo`](#taunitinfo). |
| `prefix` | always | The letters that the names of that side's art begin with, such as `"ARM"` or `"COR"`. |
| `ai` | always | Whether the computer plays. |
| `alive` | always | `false` once the player has no units any more. |
| `kills`, `losses` | always | As on TA's scoreboard (F4). Where the game goes by commanders, only those count. |
| `metal`, `energy` | you and your allies | As in [`TA.Resources`](#taresources): `stored`, `storage`, `income`, `use`. |

- **An ally is one who has allied with you, and you with them.** With only one of the two, it is `"enemy"`.
- `income` and `use` are missing while they are not known: the first seconds of a network game, and after a gap in the connection.
- A spectator, and who watches a replay, gets everyone's `metal` and `energy`. So does a player in a network game who is defeated and stays to watch. TADR's own resource bars do the same.

## What a unit costs and does

What the mod's files say of a unit, by its **unique name**, such as `"ARMPW"` for the Peewee. It is the same for every player and for the whole game, so you can ask once, in `Start`, and keep the answer.

For a unit on the map, with its health and its owner, see [Units](#units).

### TA.UnitInfo

```lua
TA.UnitInfo(name)             --> info
TA.UnitInfo(name, filter)     --> info
TA.UnitInfo(filter [, sort])  --> { info, info, ... }
```

| You give | You get |
|---|---|
| a name | That unit's [info](#the-fields-of-info). Nothing if the mod has no such unit. |
| a name and a [filter](#filters) | The same, but also nothing if the unit does not fit the filter. |
| a filter | A list of every unit that fits. `{}` fits all of them. |

```lua
local info = TA.UnitInfo("ARMPW")
TA.DrawText(info.title .. ": " .. info.metal .. " metal", x, y)

-- only for units that fit: mark what can shoot very far
if TA.UnitInfo(button.unit, { range = { min = 3000 } }) then
	TA.DrawBox(x, y, w, h, 0xFF6655, 2)
end

-- long-range ARM buildings that cost little, longest range first
local guns = TA.UnitInfo({
	side = "ARM", mobile = false, range = { min = 1000 }, metal = { max = 2000 },
}, "-range")
```

- **A name gives one info, a filter gives a list.** If nothing fits, the list is empty, and an empty list still counts as true in Lua. So test it with `#guns > 0`.
- `sort` is the name of a field: `"metal"` gives the lowest first, `"-metal"` the highest. Equal ones, and all without `sort`, stay in the game's own order.
- Ask for a list once, in `Start`. All units at once took 11 to 68 milliseconds, depending on the mod and the computer, which is a frame or more.

A table by unique name is the simplest way to treat a few units in your own way:

```lua
local special = { ARMCOM = 0xFFD700, CORCOM = 0xFFD700 }

local function FrameColor(name)
	local info = TA.UnitInfo(name)
	return special[name] or info.flies and 0x66CCFF or info.range > 1000 and 0xFF6655 or 0x3D4A57
end
```

### The fields of info

| Field | Meaning |
|---|---|
| **Names** | |
| `name` | The unique name, in capitals. |
| `title`, `description` | As TA shows them. Missing if the mod gives none. |
| `side` | Such as `"ARM"` or `"CORE"`. Mods have others. |
| **Costs** | |
| `metal`, `energy` | |
| `buildTime` | The mod's number for the work it takes. Seconds depend on the builder. |
| `health` | Hit points when complete. |
| **What it is** (true or false) | |
| `mobile` | `false` for a building. |
| `armed` | It has a weapon. |
| `builds` | The mod's files call it a builder. |
| `flies`, `hovers` | |
| `water` | It needs water to stand or swim in. |
| `cloaks` | |
| `makesMetal` | It turns energy into metal. |
| **Economy** | |
| `metalMake`, `energyMake` | What it always makes. A solar collector's is in `energyMake`. |
| `extractsMetal` | Above 0 for an extractor. |
| `windPower`, `tidalPower` | Above 0 for wind and tidal generators. |
| `metalStorage`, `energyStorage` | |
| **Reach**, in map pixels | |
| `range` | Of the weapon that reaches farthest. 0 without one. |
| `sight`, `radar`, `sonar`, `jammer` | 0 without one. |
| **Body** | |
| `speed` | Map pixels a second, at normal game speed. 0 for a building. |
| `footX`, `footY` | Map squares it stands on. One is 16 map pixels. |
| **Menu** | |
| `makes` | How many units its build menu has. In some mods a reactor has one, its own upgrade, though `builds` is `false`. |

### Filters

**A unit fits when every criterion in the table does.** The names are the [fields of info](#the-fields-of-info), and a few more:

| Criterion | Fits |
|---|---|
| `flies = true` | a true-or-false field with that value |
| `side = "ARM"` | a text, in any case |
| `side = { "ARM", "CORE" }` | any of these |
| `metal = 53` | exactly that number |
| `metal = { 53, 121 }` | any of these |
| `range = { min = 1000, max = 3000 }` | from one to the other, both included. One of the two is enough. |
| `builtBy = "ARMCK"` | what this unit's build menu has. A list: any of these units. |
| `canBuild = "ARMLAB"` | the units whose build menu has this one. A list: any of these. |
| `any = { filter, filter }` | at least one of these filters fits |
| `none = { filter, filter }` | none of these filters fits |
| `test = function(t) ... end` | your own code says so, given the unit's info. It comes last, only for units that fit the rest. |

```lua
-- what the construction kbot can make for the economy, cheapest first, but no metal makers
local economy = TA.UnitInfo({
	builtBy = "ARMCK",
	any = { { extractsMetal = { min = 0.0001 } }, { energyMake = { min = 20 } } },
	none = { { makesMetal = true } },
}, "metal")
```

- **A mistake is an error**, also when no unit gets as far as that criterion: a field there is not (`rnage`), a wrong kind of value (`flies = 1`), or `any = { flies = true }` without the inner table.
- A unit the mod does not have, in `builtBy` or `canBuild`, is no mistake. It just fits nothing, so one widget can name units of several mods.

## Buttons and the build menu

### TA.PanelButtons

```lua
TA.PanelButtons()  --> { button, button, ... }, panel
```

The buttons of TA's side panel, on the page it shows now. `panel` is that page's name. For a unit's own page it starts with the unit's name and the page's number, such as `ARMLAB1`.

Some mods fill empty places with buttons whose names have `PATCH` or `EMPTY` in them.

### TA.BuildMenu

```lua
TA.BuildMenu()  --> { button, button, ... }, whole
```

One button for everything the selected builder can make, from **all** its pages, in their order. An empty list if it builds nothing.

`whole` is `false` if another page of TA's has something that is not a unit, such as a missile to stockpile. Then show the `"page"` buttons of [`TA.PanelButtons`](#tapanelbuttons) too, so that the player can get there.

These buttons work everywhere the panel's do.

### A button's fields

| Field | `PanelButtons` | `BuildMenu` | Meaning |
|---|---|---|---|
| `id`, `name` | yes | yes | What TA calls it. |
| `kind` | yes | `"build"` | `"build"`, `"order"`, or `"page"` for the arrows and tabs. |
| `unit` | build buttons | yes | The unique name of the unit it makes, for [`TA.UnitInfo`](#taunitinfo). |
| `queued` | yes | yes | How many are in a factory's queue. |
| `held` | yes | yes | It is pressed in. In the build menu: the building now on the pointer. |
| `disabled` | yes | `false` | Greyed out, as TA shows a button this unit cannot use. Pressing it does nothing. |
| `text`, `help` | if it has one | no | Its text, and the line TA shows for it. |
| `key` | if it has one | if it has one | The letter the mod gave it. TA itself only listens to those of the page its panel is on. Pages use the same letters again. |
| `page` | no | yes | The page it has in TA's own menu. |
| `x`, `y`, `w`, `h` | yes | yes | Its place and size in TA's panel, or on that page of the menu, in *TA's pixels*. |

Ask for the list again in each `Draw`: it changes with the selection.

### TA.ButtonUnderMouse

```lua
TA.ButtonUnderMouse()  --> button
```

The button the pointer is on, in TA's panel or through the [`TA.ButtonArea`](#tabuttonarea) of any widget. Nothing if there is none.

### TA.PressButton

```lua
TA.PressButton(button [, right])
```

Does what a click on that button does, with `right` a right click. Shift counts if the player holds it.

**Only in `KeyDown` and `MouseDown`, and once for each key or click.** Anything else is an error: widgets cannot give orders by themselves.

```lua
function widget:KeyDown(key)
	local button = key == "Q" and TA.BuildMenu()[1]
	if button then
		TA.PressButton(button)
		return true
	end
end
```

### TA.KeepOrders

```lua
TA.KeepOrders()  --> true or false
```

**In `Draw` only.** TA's panel stays on its orders page while your widget shows the builds, so `TA.PanelButtons` has the orders. `false` if this unit's panel has no such choice; then nothing changes. Call it in every `Draw` that needs it.

### TA.UnitMenu

```lua
TA.UnitMenu()  --> { name = value, ... }
```

The menu of the selected unit, as its [Lua unit script](lua-unit-scripts.md#a-menu-for-the-unit) has set it with `self:SetMenu`: `true`, `false`, numbers and texts by name. TA draws none of it; your widget does. **Nothing** when the unit's script has set no value, for a unit without a Lua script, for another player's unit, when more than one unit is selected or none, and in a build without Lua unit scripts.

### TA.UnitMenuPress

```lua
TA.UnitMenuPress(name, value)  --> true or false
```

Tells the selected unit's script that the player chose `value`, which is `true`, `false`, a number or a text of up to 32 bytes. Its `script:Menu(name, value)` runs at the unit's next tick and decides what comes of it. `false` when there is no such unit to tell.

- **Only in `KeyDown`, `MouseDown` and `MouseUp`, and once for each key or click.** Anything else is an error: widgets cannot give orders by themselves.
- `MouseUp` is for a slider: draw it where the pointer is while it is dragged, and send the number when it is let go.
- **Show what the script answers.** Draw the value `TA.UnitMenu` gives, not the one you sent: the script can refuse it or change it.

```lua
function widget:Draw()
	local menu = TA.UnitMenu()
	self.rebuild = menu and menu.rebuild
	if self.rebuild == nil then return end
	TA.DrawBox(8, 300, 112, 20, 0x202020)
	TA.DrawText(self.rebuild and "REBUILD: ON" or "REBUILD: OFF", 14, 303)
end

function widget:MouseDown(x, y, button)
	if self.rebuild ~= nil and TA.Inside(x, y, 8, 300, 112, 20) then
		TA.UnitMenuPress("rebuild", not self.rebuild)
		return true
	end
end
```

## The minimap

### TA.MinimapImage

```lua
TA.MinimapImage()  --> image
```

TA's minimap with its dots, fog and radar. [`TA.DrawImage`](#tadrawimage) needs a size for it.

### TA.MegamapImage

```lua
TA.MegamapImage(w, h)  --> image
```

The map as the megamap draws it (Tab): its detailed ground, the fog, the units' icons and the shots. It is made for a room of `w` by `h` on the screen, at as many screen pixels, so drawn at that size it is as sharp as the screen is. The map keeps its proportions inside that room; [`TA.ImageSize`](#taimagesize) gives the size it has.

Nothing while there is no megamap, as when the player has it switched off; then use [`TA.MinimapImage`](#taminimapimage). It has the minimap's proportions, so [`TA.DrawCameraBox`](#tadrawcamerabox) and [`TA.MinimapArea`](#taminimaparea) work on it as they do there.

- The ground is made once for each map and size; the rest at most as often as the megamap's own (`MegamapFpsLimit`).
- One size for each widget: the last one asked for in that `Draw`.

```lua
local image = TA.MegamapImage(240, 240) or TA.MinimapImage()
```

### TA.MinimapSize

```lua
TA.MinimapSize()  --> w, h
```

The size of that picture in *TA's pixels*, to keep the map's proportions. Nothing while there is no minimap.

### TA.DrawCameraBox

```lua
TA.DrawCameraBox(x, y, w, h [, color])
```

**In `Draw` only.** The box of what the camera sees, for a minimap drawn at that place. White if you give no colour.

```lua
function widget:Draw()
	local w, h = TA.MinimapSize()
	if not w then return end
	TA.DrawImage(TA.MinimapImage(), 8, 8, w * 2, h * 2)
	TA.DrawCameraBox(8, 8, w * 2, h * 2)
	TA.MinimapArea(8, 8, w * 2, h * 2)
end
```

## The game's state and time

### TA.Resources

```lua
TA.Resources()  --> { metal = { ... }, energy = { ... } }
```

Each has `stored`, `storage` (how much fits), `income` and `use` (both a second). Nothing when there are none to show. For a spectator who watches a player in a network game, `income` and `use` are 0 for the first seconds, until they are known.

### TA.GameTime

```lua
TA.GameTime()  --> seconds
```

How long the game has been played. It stands still in a pause and follows the game's speed.

### TA.Paused

```lua
TA.Paused()  --> true or false
```

### TA.Time

```lua
TA.Time()  --> seconds
```

A clock that always runs, also in a pause. Only differences mean something. It is the same for the whole frame.

### TA.ClockTime

```lua
TA.ClockTime()  --> hour, minute, second
```

The time of day on this computer.

### TA.FrameRate

```lua
TA.FrameRate()  --> number
```

Frames a second, worked out once a second.

## Saving and the log

### TA.Save

```lua
TA.Save(name, value)
```

Keeps a number, `true` or `false`, or a text of one line and up to 1000 bytes, for this widget and all later games. `nil` forgets it.

- `name` is 1 to 60 letters, digits, spaces, dots, `-` and `_`. `enabled` is taken: the HUD settings use it.
- It goes to `hud.ini` beside the exe at once. So save in `MouseUp`, not in every `MouseMove`.

### TA.Load

```lua
TA.Load(name [, default])  --> value
```

What was saved, as the kind it was saved as. Otherwise `default`, or nothing.

### TA.Log

```lua
TA.Log(...)
```

Writes a line to the game's log, `tdrawlog.txt`, with the widget's name. `print` does the same.

## Limits and errors

**An error stops the widget, not the game.** TA's original is back in the same frame, the other widgets go on, and the HUD settings show the reason. The whole list of calls is in the log. The widget stays off until it is switched on again, the files are read again (`+hud reload`), or the next game begins.

| What | Limit | Past it |
|---|---|---|
| one call from the game | 1 second | the widget is stopped |
| functions that call one another through `string.gsub`, `table.sort` or coroutines | 128 kB of the game's own stack | the widget is stopped |
| lines written with `print` or `TA.Log` in one call | 200 | an error |
| one text, or one table | 8 MB: a text of 8 million bytes, a table of 524,288 values in a row or 262,144 keys | an error, "not enough memory" |
| memory | 64 MB for Lua, and another 64 MB for pictures | stopped; `TA.UnitImage` gives nothing. Sprites from [the game's own copy](#what-a-sprite-costs) do not count |
| things drawn in one `Draw`, areas included | 4096 | an error |
| text in one `Draw` | 1 MB | an error |
| pictures | 512 a widget, build pictures included | the same as for memory |
| widgets | 64 | the rest are not loaded |
| areas | 256, of all widgets together | the rest do nothing |
| buttons in a list | 256 | the rest are missing |
| fonts | 48 different ones, of all widgets together; each size, and bold, counts as one | the wrong font is used |

Catch an error yourself with `pcall`, as in any Lua. A widget that is being stopped cannot: once a call has passed its second or its depth, every further step of it is the same error again.

The second runs inside `string.find`, `string.match`, `string.gmatch`, `string.gsub` and `table.sort` too: a pattern that backtracks without end, or a sort of a huge table, is stopped like a loop that never ends. Anything else Lua's own functions do to a text or a table is kept short by the 8 MB, so a widget that tries to hold the game is still stopped: of sixteen ways tried, the slowest took 1.3 seconds.

**In a multiplayer game**, and in a replay of it, only the widgets in TA's archives run, as their own files set them. Files beside the exe are not read, and there are no HUD settings: a widget that stops with an error stays off for that game, and the log says why. See [the guide](../src/widgets/examples/README.md#single-player-and-multiplayer). `TA.Save` and `TA.Load` work as always.

TA's archives are every one it loads from the game's folder, not only the mod's: a player who adds an archive of their own runs its widgets in a multiplayer game too, and each player's copy of the mod's `.ini` decides the Minimalistic Left Sidebar. What keeps that fair is what a widget can do at all: it sees only what the player's own HUD shows, and it cannot act by itself. Under one real click or key of the player it can press one of TA's buttons, or one entry of the selected unit's build menu, also on a page TA is not showing.

**No widget runs** in a game whose host has switched TADR's extra features off, other than in a replay of it.

## What Lua has

| | |
|---|---|
| **Libraries** | `string`, `table`, `math`, `bit`, `coroutine` |
| **Functions** | `assert`, `error`, `getfenv`, `getmetatable`, `ipairs`, `next`, `pairs`, `pcall`, `print`, `rawequal`, `rawget`, `rawset`, `select`, `setfenv`, `setmetatable`, `tonumber`, `tostring`, `type`, `unpack`, `xpcall` |
| **Not there** | `io`, `os`, `debug`, `ffi`, `jit`, `package`, `require`, `load`, `loadstring`, `dofile`, `loadfile`, `string.dump`, `collectgarbage` |

Each widget has its own Lua: a global of one is not seen by another.

Two things differ from plain Lua:

- `xpcall` calls its handler after the error is caught, not at the place it was raised. With no `debug` library a widget cannot tell the difference.
- Nothing is compiled: LuaJIT runs the widgets in its interpreter, where every limit above can be checked.

## For TADR's developers

The guards on what a script may do (memory, time, depth, lines, the libraries it gets) are not the widgets' own: they are in [`src/lua/core.c`](../src/lua/core.c), which the [units' scripts](lua-unit-scripts.md) run on too, so that a guard added for one is there for the other. It is in the build when either `LUA_WIDGETS_ENABLE` or `LUA_UNIT_SCRIPTS_ENABLE` is 1.

`src/widgets` runs the widgets and knows nothing of the game. Everything it learns comes through the functions of `WgGame` in [host.h](../src/widgets/host.h), which [HudWidgets.cpp](../src/DDraw/HudWidgets.cpp) fills in.

| In Lua | Through `WgGame` | From the game |
|---|---|---|
| `TA.Resources` | `resources` | `PlayerStruct::PlayerRes` of the viewed player |
| `TA.Players`, `TA.Player`, `TA.Me` | `players` | `TAdynmemStruct::Players`, and for an ally in a network game the rates from [EconomyPanels.cpp](../src/DDraw/EconomyPanels.cpp). See below |
| `TA.UnitUnderMouse` | `unitUnderMouse` | `TAdynmemStruct::MouseOverUnit`, under the rules of TA's unit bar (`0x46A860`) |
| `TA.UnitArea` | `unitArea` | `UnitStruct::XPos`, `YPos`, `ZPos`, `SizeFootX`, `SizeFootZ`, less `EyeBallMapXPos`, `EyeBallMapYPos` |
| `TA.FeatureUnderMouse` | `featureUnderMouse` | `TAdynmemStruct::MouseOverFeature`, under the rules of TA's bar (`0x46B78C`) |
| `TA.SelectedUnits` | `selectedUnits` | `UnitStruct::UnitSelected` of the viewed player's units |
| `TA.UnitInfo` | `unitInfo`, `infoCount`, `infoAt` | `TAdynmemStruct::UnitDef` |
| `makes`, `builtBy`, `canBuild` | `builds` | the units' `.GUI` pages and the download menus, read once by [HudBuildMenu.cpp](../src/DDraw/HudBuildMenu.cpp) |
| `TA.BuildMenu` | `buildMenu` | the same, with the queue from `0x439D80` |
| `TA.PanelButtons`, `TA.ButtonUnderMouse` | `buttons`, `hoveredButton` | the gadgets of TA's side panel |
| `TA.ButtonImage` | `buttonPixels` | the panel's own surface |
| `TA.PressButton`, `TA.ButtonArea` | `pressButton`, `pressMenu` | a click on TA's button; for the build menu what that does (`0x41AA00`) |
| `TA.UnitMenu`, `TA.UnitMenuPress` | `unitMenu`, `unitMenuPress` | the unit's script, by `LuaUnits::HostOf` and `LuaUnits::MenuPress` in [LuaUnits.cpp](../src/DDraw/LuaUnits.cpp). A press waits there for the unit's next tick |
| `TA.KeepOrders` | `hasOrders`, `keepOrders` | bit 22 of `UnitStruct::UnitSelected`, the page TA shows |
| sprites of a `.gaf` | `loadedGaf` | the list of banks at `0x147AB` (`0x429700`), `commongui_GAF`, `textures\logos.GAF` at `0x148D7`. See below |
| `TA.UnitImage` | `unitPicture` | the `.PCX` in the folder named at `0x505FE4` |
| `TA.MinimapImage`, `TA.MinimapSize` | `minimapPixels` | `TAdynmemStruct::RadarFinal` |
| `TA.MegamapImage` | `megamapPixels` | a second set of the megamap's layers at that size, by [fullscreenminimap.cpp](../src/DDraw/fullscreenminimap.cpp) |
| `TA.DrawCameraBox` | `cameraBox` | `EyeBallMapXPos`, `EyeBallMapYPos` |
| `TA.GameTime`, `TA.Paused` | `gameTime`, `paused` | `GameTime`, `IsGamePaused` |
| `TA.OriginalArea` | `originalArea` | [FloatingHud.cpp](../src/DDraw/FloatingHud.cpp) |
| `TA.Save`, `TA.Load` | `save`, `load` | `hud.ini`, by [HudIni.cpp](../src/DDraw/HudIni.cpp) |

### Single player and multiplayer

`HudSettings::Allowed` is the one rule: true in a skirmish or a campaign mission (`GameingState::State`), false in a network game and its replay. The panel, the widget size, the layout, whether a widget is on, and the loose files all ask it. What a widget saves itself (`TA.Save`) is kept in every game. It does not tell the mod's archives from others a player has added (see *Limits and errors*, above). To read a file from the archives only, [HudWidgets.cpp](../src/DDraw/HudWidgets.cpp) opens it with an empty mode: TA (`0x4BB2E0`) uses the mode for loose files alone, and nothing opens with an empty one.

### What a widget may know of a player

`Players` in [HudWidgets.cpp](../src/DDraw/HudWidgets.cpp) decides, not `host.c` and not a widget: TA has the metal and energy of every player in memory, also an enemy's. Only for `seesEconomy` are they copied at all. The rules are those of the ally resource bars (`EconomyPanels::Sample`) and of the scoreboard (`0x494CE6`), so a widget gives nobody an advantage over the original HUD.

### Reading the game's own sprites

`loadedGaf` lends the widgets a block that belongs to the game, so:

- **Never before it is ready.** No widget runs while `LoadFlags` is set, and the list of banks is read only on the thread that draws. TA counts a new bank only once its pointers are made (`0x429817`).
- **Never kept.** Where the block is gets asked again before each drawing. While it is gone, only what was already resized is drawn.
- **Never past its end.** [gaf.c](../src/widgets/gaf.c) turns each pointer back into an offset and checks it against the file's size.
- **Never loaded by TA for us.** `0x429700` ends the game when a file is missing. A file TA has not loaded is read for the widgets.

TA's loader (`0x4B8C60`) adds the block's address twice to a frame that two sprites share, which spoils it. The check finds that, and the file is read for the widgets instead. None of the seven mods has such a file.

### Keeping this page up to date

A change to what widgets can do changes this page in the same commit. The host's test looks for what is missing:

```sh
python3 src/widgets/test/host_test.py
```

It fails when a function, callback or field in `host.c` is not on this page, when the page has a function the code does not, and when a link inside the page leads nowhere. It cannot tell whether the words are still right.
