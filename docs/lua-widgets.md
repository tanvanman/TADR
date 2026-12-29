# Lua widgets: the reference

Every function, callback and field a HUD widget has, by topic: what it takes, what it gives back, and where it does something you might not expect.

https://github.com/user-attachments/assets/2dbeddd2-1b19-4d20-9e02-9f3f26ef8b9e

*Escalation with its widgets and the Minimalistic Left Sidebar, in a build with `LUA_ENABLE 1`. It is off in every mod for now; a mod turns it on in its `config_*.h`.*

New to this? Start with [the guide and the example widgets](../src/widgets/examples/README.md), then come back to look things up. A unit's own script has [a reference of its own](lua-unit-scripts.md), and shares its names with this one: units, players, filters and facts are the same in both.

| | |
|---|---|
| **A widget is** | one Lua file directly in `widgets\`, in one of the mod's archives or, for single-player games, beside the game's exe |
| **Language** | Lua 5.1, run by LuaJIT |
| **Everything is in** | one table, `Game`, and the widget itself, `self` |
| **A widget can** | draw, read what the player can already see, and save its own settings |
| **A widget cannot** | give orders by itself, touch the simulation, or reach files, programs or the network |

- [Six rules](#six-rules)
- [Find something](#find-something)
- [How to read an entry](#how-to-read-an-entry)
- [Describing the widget](#describing-the-widget)
- [What the game calls](#what-the-game-calls)
- [The screen and the pointer](#the-screen-and-the-pointer)
- [Drawing](#drawing)
- [Pictures](#pictures)
- [Areas: what the mouse does on a widget](#areas-what-the-mouse-does-on-a-widget)
- [Units](#units)
- [Players](#players)
- [What a unit costs and does](#what-a-unit-costs-and-does)
- [Buttons and the build menu](#buttons-and-the-build-menu)
- [The minimap](#the-minimap)
- [The game's state and time](#the-games-state-and-time)
- [Saving and the log](#saving-and-the-log)
- [Limits and errors](#limits-and-errors)
- [What Lua has](#what-lua-has)
- [For TADR's developers](#for-tadrs-developers)

## Six rules

Learn these and you can guess most names on this page.

1. **`Game` is the game, `self` is the widget.** `Game` finds things and tells the state of the game. Everything the widget does, drawing included, is on `self`.
2. **Reading is a field, doing is a function.** `Game.time` reads, `self:Save(name, value)` changes. A field needs no brackets and is always the latest. Writing to one of the game's fields is an error that says so.
3. **One fact, one name, one scale.** `health` is in points everywhere, `progress` always goes from 0 to 1, and times are seconds.
4. **One filter finds everything.** [`Game.Units`](#gameunits) lists the selected units, the enemies in sight and a ship's drones alike.
5. **Who, what, where, how.** Arguments come in that order: `self:DrawImage(image, x, y, w, h, { opacity = 0.5 })`.
6. **A callback's form says what it is.** A command: `Draw`, `Activate`. News, in the past: `Resized`. What the player does has its usual name: `MouseDown`, `KeyUp`.

## Find something



### By what you want to do

| You want to | Use |
|---|---|
| replace one of TA's HUD parts | `replaces` in [`Game.Widget`](#gamewidget) |
| fit the widget to any screen | [`Game.screen`](#the-screens-fields) and [`widget:Resized`](#widgetresized) |
| make a frame or button of any size from one small picture | [`self:DrawPanel`](#selfdrawpanel) |
| know what the pointer is on | [`Game.mouse`](#the-pointers-fields) |
| mark a unit on the map: a ring, a health bar, its range | [`unit:ScreenArea`](#unitscreenarea) and [`self:DrawCircle`](#selfdrawcircle) |
| show what a wreck or tree is worth | [`Game.mouse.feature`](#a-features-fields) |
| stop clicks from going through to the map | [`self:Cover`](#selfcover) |
| list the selected units, the enemies in sight or a ship's drones | [`Game.Units`](#gameunits) |
| show what a unit does: its order, queue, weapons | [a unit's fields](#a-units-fields) |
| show everything a builder can make, on one page | [`Game.BuildButtons`](#gamebuildbuttons) |
| draw a menu for one kind of unit, which the unit's Lua script answers | [`unit.menu`](#a-units-menu) and [`self:Send`](#selfsend) |
| know who plays, and who is you, an ally or an enemy | [`Game.Players`](#gameplayers) |
| use the art of the player's own side | `prefix` of [`Game.me`](#gameme) |
| show how the allies' metal and energy are doing | [`Game.Players`](#gameplayers) |
| know what a unit or a weapon costs and does | [`Game.UnitInfo`](#gameunitinfo) with a name, [`Game.WeaponInfo`](#gameweaponinfo) |
| get everything the mod has that fits some criteria | [`Game.UnitInfo`](#gameunitinfo) with a [filter](#filters) |
| treat some units differently in the UI | [`Game.UnitInfo`](#gameunitinfo) with both, or a table by unique name |
| add a keyboard shortcut | [`widget:KeyDown`](#widgetkeydown) and [`button:Press`](#buttonpress) |
| remember a choice of the player's | [`self:Save`](#selfsave) |
| find out why a widget stopped | [Limits and errors](#limits-and-errors) |

### Every function

| Function | What it does |
|---|---|
| [`Game.BuildButtons`](#gamebuildbuttons) | everything the selected builder can make, from all its pages |
| [`Game.Color`](#gamecolor) | a colour, also a see-through one |
| [`Game.Include`](#gameinclude) | runs a shared file |
| [`Game.Inside`](#gameinside) | whether a point is in a box |
| [`Game.Log`](#gamelog) | writes to the game's log |
| [`Game.MapImage`](#gamemapimage) | TA's minimap as a picture, or the megamap's, sharp at any size |
| [`Game.PanelButtons`](#gamepanelbuttons) | the buttons of TA's side panel |
| [`Game.Part`](#gamepart) | where a HUD part is, TA's or a widget's |
| [`Game.Player`](#gameplayer) | one player |
| [`Game.Players`](#gameplayers) | everyone in the game |
| [`Game.TextSize`](#gametextsize) | how much room a text takes |
| [`Game.Unit`](#gameunit) | the unit of a number |
| [`Game.UnitInfo`](#gameunitinfo) | what a unit costs and does, by name; or all that fit a filter |
| [`Game.Units`](#gameunits) | the units that fit a filter |
| [`Game.WeaponInfo`](#gameweaponinfo) | what a weapon does, by name |
| [`Game.Widget`](#gamewidget) | describes the widget, once in every file |
| [`self:Cover`](#selfcover) | a place that lets no clicks through |
| [`self:DrawAnimation`](#selfdrawanimation) | a moving sprite of the game, such as an explosion |
| [`self:DrawBox`](#selfdrawbox) | a filled box or an outline |
| [`self:DrawCameraBox`](#selfdrawcamerabox) | the box of what the camera sees, on a minimap |
| [`self:DrawCircle`](#selfdrawcircle) | a ring or a disc |
| [`self:DrawImage`](#selfdrawimage) | a picture |
| [`self:DrawLine`](#selfdrawline) | a line |
| [`self:DrawPanel`](#selfdrawpanel) | a picture cut in nine, for a panel of any size |
| [`self:DrawText`](#selfdrawtext) | a line of text |
| [`self:KeepOrders`](#selfkeeporders) | TA's panel stays on its orders |
| [`self:PlaceButton`](#selfplacebutton) | a place that acts as one of TA's buttons |
| [`self:PlaceMinimap`](#selfplaceminimap) | a place that acts as TA's minimap |
| [`self:Redraw`](#selfredraw) | `Draw` runs with the next frame |
| [`self:Save`](#selfsave) | keeps a value for the next game |
| [`self:Send`](#selfsend) | tells a unit's Lua script what the player chose |
| [`unit:AngleTo`](#unitangleto) | the compass angle from a unit to somewhere |
| [`unit:DistanceTo`](#unitdistanceto) | how far that is |
| [`unit:ScreenArea`](#unitscreenarea) | where a unit is on the screen |
| [`button:Press`](#buttonpress) | presses one of TA's buttons for the player |
| [`image:Frame`](#imageframe) | one frame of a sprite |

### Every field

| Of | Fields |
|---|---|
| `Game` | `time`, `paused`, `waterLevel` ([the game's state](#the-games-state-and-time)), [`me`](#gameme), [`screen`](#the-screens-fields), [`mouse`](#the-pointers-fields) |
| `self` | [`saved`](#selfsaved), `images` ([`Game.Widget`](#gamewidget)) |
| a unit, a weapon | [a unit's fields](#a-units-fields), [its weapons](#its-weapons) |
| a player | [a player's fields](#a-players-fields) |
| what the mod's files say, `unit.info` | [the fields of info](#the-fields-of-info) |
| a button | [a button's fields](#a-buttons-fields) |
| a picture | [a picture's fields](#a-pictures-fields) |

## How to read an entry

- `[, x]` in a signature: you can leave it out.
- `-->` is what it gives back.
- **"Nothing"** means no value: `nil` in a variable, so `if not r then return end` works. Functions that can give nothing say so.
- **In `Draw` only** means an error anywhere else. The rest can be called at any time, also from `Activate` or `KeyDown`.
- **`widget` and `self` are the same table.** `widget` is the file's own name for it; inside `function widget:Draw()` it is also `self`. A function of `self` works on the widget alone.
- **Sizes** are in pixels up to 1080 rows, and grow above that: see [The screen](#the-screen-and-the-pointer).
- **A unit's unique name** is always in capitals when the game gives it to you, such as `"ARMCOM"`. When you give one, any case works.
- **Units, players, weapons, pictures and buttons are things, not copies.** Keep one as long as you like: its fields are read when you ask. `a == b` is true for two of the same unit or player.

## Describing the widget



### Game.Widget

```lua
Game.Widget{ name = ..., ... }  --> widget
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
| `refresh` | 1/30 | Seconds between two calls of `Draw`. `0`: every frame. `false`: only after [`self:Redraw`](#selfredraw). |
| `images` | none | `{ name = "widgets/images/x.png" }`, or [the game's own art](#the-games-own-art). When `Activate` runs, `widget.images.name` is the picture to draw. |
| `fonts` | none | `{ name = "widgets/fonts/x.ttf" }`, or one of TA's own such as `"fonts/armfont.fnt"`, at most 8. The name is then a `font` for [`self:DrawText`](#selfdrawtext). |

- **The file itself runs when the game loads the list of widgets, also when the widget is off.** Keep the real work for `Activate`. The screen's size is not known before that.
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

### Game.Include

```lua
Game.Include("widgets/common/look.lua")  --> what the file returns
```

Runs another file under `widgets/` in this widget, and gives back the first value it returns. Only files *directly* in `widgets/` are widgets, so a folder under it is the place for shared ones.

It runs the file each time you call it, so call it once at the top and keep the answer. A file that is not there is an error.

## What the game calls

Write the ones you need; all are optional.

```lua
function widget:Draw()
	self:DrawText("Hello", 8, 40)
end
```

**The order:** the file runs, then `Activate`, `Resized`, and from then on `Update` and `Draw` with the frames, until `Deactivate`.

### widget:Activate

It is about to run: a game has finished loading, or the player switched it on. Its pictures and fonts are loaded. It can come again after `Deactivate`, with the same table, when the widget gets its HUD part back.

### widget:Deactivate

It will not run for now: the game ended, the player switched it off, or its part of the HUD went back to the original.

### widget:Resized

```lua
function widget:Resized(w, h)
```

Once after `Activate`, and whenever the screen's size or the player's Size setting changes. The numbers are [`Game.screen.w` and `Game.screen.h`](#the-screens-fields).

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

**It is called for a press anywhere on the screen**, so look where it was, with [`Game.Inside`](#gameinside). If you return `true`, the moves and the release that follow come to this widget, and the game sees none of it.

It is not called where a widget put a [minimap](#selfplaceminimap) or a [button](#selfplacebutton), on TA's own HUD parts, or while a TA menu is open.

### widget:MouseMove

```lua
function widget:MouseMove(x, y)
```

Only between a press this widget took and its release. To see what the pointer is over at other times, read [`Game.mouse`](#the-pointers-fields) in `Draw`.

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

## The screen and the pointer

**Write sizes as they should look at 1080p.** Up to 1080 rows, one unit is one pixel. On a larger screen the game makes everything larger by itself, and the player can change it further with **Size** in the HUD settings. Every place and size in this reference is in those units unless it says *TA's pixels*.

Places are from the top left corner. Yours are rounded to whole units.

### The screen's fields

| `Game.screen.` | Meaning |
|---|---|
| `w`, `h` | The screen's size, in units, so not always whole numbers. Known from `Activate` on. |
| `scale` | Screen pixels to one unit: 1 at 1080p, 2 at 2160p, unless the player changed the Size. Needed to choose a larger picture, or to draw a distance on the map. |
| `time` | Seconds of a clock that always runs, also in a pause. Only differences mean something. It is the same for the whole frame. |
| `clock` | The time of day on this computer: `{ hour = , minute = , second = }`. |
| `frameRate` | Frames a second, worked out once a second. |

### The pointer's fields

| `Game.mouse.` | Meaning |
|---|---|
| `x`, `y` | Where the pointer is. |
| `unit` | The [unit](#a-units-fields) it is on. Nothing if it is on none, or on one the player cannot see. |
| `feature` | The wreck, tree or the like it is on: see [a feature's fields](#a-features-fields). |
| `button` | The [button](#a-buttons-fields) it is on, in TA's panel or through the [`self:PlaceButton`](#selfplacebutton) of any widget. |

### Game.Inside

```lua
Game.Inside(px, py, x, y, w, h)  --> true or false
```

Whether the point `px, py` is in the box. The box's right and bottom edges no longer belong to it.

### Game.Part

```lua
Game.Part(part)  --> { x = , y = , w = , h = , original = }
```

Where the part is, whoever shows it: TA's own, or the widget in its place. Nothing while neither shows. `part` is a [name](#hud-parts).

- `original` is the same of TA's own part, `{ x = , y = , w = , h = }`. It is there only while that one shows.
- For a widget it is the box around all its [areas](#areas-what-the-mouse-does-on-a-widget), so a widget without any gives nothing.

```lua
local bar = Game.Part("bottombar")
if bar then self:DrawText("above the unit info", bar.x, bar.y - 20) end
```

### self:Redraw

```lua
self:Redraw()
```

`Draw` is called with the next frame, whatever `refresh` says.

## Drawing

**On `self`, and in `Draw` only**, apart from [`Game.TextSize`](#gametextsize) and [`Game.Color`](#gamecolor). A shared file that draws takes the widget as an argument: `look.Panel(widget, x, y, w, h)`. Later things are drawn over earlier ones.

### Game.Color

```lua
Game.Color(r, g, b [, a])  --> colour
```

`r`, `g` and `b` go from 0 to 255, `a` from 0 (cannot be seen) to 1 (solid, the default).

A solid colour can also be written as `0xRRGGBB`. The game shows 256 colours, so yours becomes the nearest of those.

### self:DrawBox

```lua
self:DrawBox(x, y, w, h, color [, border])
```

Filled. With `border` it is only an outline, that thick, inside the box.

### self:DrawLine

```lua
self:DrawLine(x1, y1, x2, y2, color)
```

### self:DrawCircle

```lua
self:DrawCircle(x, y, radius, color [, border])
```

Around the point `x, y`. Filled. With `border` it is only a ring, that thick, inside the circle.

### self:DrawText

```lua
self:DrawText(text, x, y [, style])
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

### Game.TextSize

```lua
Game.TextSize(text [, style])  --> w, h
```

How much room [`self:DrawText`](#selfdrawtext) takes with the same style. Works anywhere.

### self:DrawImage

```lua
self:DrawImage(image, x, y [, w, h [, opacity]])
self:DrawImage(image, x, y, w, h, { opacity = ..., frame = ..., part = ..., enlarge = ..., shrink = ... })
```

| `image` | `w` and `h` | `opacity`, `frame`, `part` |
|---|---|---|
| of `self.images`, [`info.image`](#the-fields-of-info) | the picture's own size if you leave them out | works |
| [`Game.MapImage()`](#gamemapimage), [`button.image`](#a-buttons-fields) | **needed** | ignored |
| [`Game.MapImage(w, h)`](#gamemapimage) | the size it was made for if you leave them out | ignored |

| Option | Default | Meaning |
|---|---|---|
| `opacity` | 1 | 0 to 1. |
| `frame` | 1 | Which frame of a sprite. The first is 1. [`image:Frame(2)`](#imageframe) does the same. |
| `part` | all of it | `{ left, top, width, height }` in the picture's pixels: only that is drawn, filling `w` by `h`. Its own size if you leave those out. |
| `enlarge`, `shrink` | `"smooth"`, `"average"` | How it is made larger or smaller, see [below](#how-a-picture-is-resized). For the minimap and buttons too. |

```lua
self:DrawImage(self.images.stop:Frame(2), x, y)
self:DrawImage(self.images.sheet, x, y, 64, 64, { part = { 128, 0, 32, 32 } })
```

A frame the picture lacks, or a part that is not all in it, is an error. `nil` is an error. `info.image` and `button.image` can be nothing, so check first.

#### How a picture is resized

`enlarge` counts where the picture gets larger than it is, `shrink` where it gets smaller. Give both and each is used when it fits; width and height are looked at on their own. [`self:DrawPanel`](#selfdrawpanel) and [`self:DrawAnimation`](#selfdrawanimation) take them too, and [`self:DrawText`](#selfdrawtext) for TA's own fonts.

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
self:DrawImage(self.images.stop, x, y, w, h, { enlarge = "sharp" })
self:DrawImage(Game.MapImage(), x, y, w, h, { enlarge = "nearest", shrink = "nearest" })
```

- The sizes that count are screen pixels: on a larger screen [the game enlarges](#the-screen-and-the-pointer) a picture you draw at its own size.
- The screen has 256 colours, so each mix is the nearest of those. `"nearest"` is the only one that never changes a colour.
- `"nearest"` is also the quickest, above all for large animations.

### self:DrawAnimation

```lua
self:DrawAnimation(image, x, y [, { time = ..., loop = ..., scale = ..., opacity = ..., enlarge = ..., shrink = ... }])  --> playing
```

Plays a sprite of a GAF at the game's own speed. Call it in every `Draw`: it picks the frame for the moment. `x, y` is where the sprite's own point goes, such as the middle of an explosion or the tip of a cursor, so frames of different sizes stay in place.

| Option | Default | Meaning |
|---|---|---|
| `time` | `Game.screen.time` | Seconds since it began. Use `Game.time` for one that stops when the game is paused. |
| `loop` | `true` | `false`: once only. After its end nothing is drawn and you get `false`. |
| `scale` | 1 | 2 is twice as large. |
| `opacity` | 1 | 0 to 1. |
| `enlarge`, `shrink` | `"smooth"`, `"average"` | [How it is resized](#how-a-picture-is-resized). |

```lua
if self.began and not self:DrawAnimation(self.images.boom, 400, 300, { time = Game.screen.time - self.began, loop = false }) then
	self.began = nil
end
```

### self:DrawPanel

```lua
self:DrawPanel(image, x, y, w, h [, { border = ..., tile = ..., scale = ..., opacity = ..., frame = ..., part = ..., enlarge = ..., shrink = ... }])
```

Cuts the picture in nine, three by three. The corners keep their shape, the edges grow along one side only, and the middle fills the rest. So one small PNG makes a frame, a window or a button of any size.

| Option | Default | Meaning |
|---|---|---|
| `border` | a third of the picture | How much of the picture's sides is its frame, in the picture's pixels: one number, or `{ left, top, right, bottom }`. |
| `tile` | `false` | `true`: the edges and the middle repeat, for metal and other textures. Otherwise they stretch. |
| `scale` | 1 | `0.5` draws the frame and the tiles at half size, for a picture with twice the detail. |
| `opacity` | 1 | 0 to 1. |
| `frame`, `part` | the first, all of it | As in [`self:DrawImage`](#selfdrawimage). The borders are then those of the part. |
| `enlarge`, `shrink` | `"smooth"`, `"average"` | [How it is resized](#how-a-picture-is-resized): the corners, edges and middle each on their own. |

```lua
self:DrawPanel(widget.images.metal, x, y, w, h, { border = 12, tile = true })
```

- It takes the pictures of `self.images` and `info.image`, not the map or TA's buttons.
- Borders that leave nothing in the middle of the picture are an error.

## Pictures

A picture is a value you hand to the drawing functions. Your own are in `self.images`, see [`Game.Widget`](#gamewidget). The game's are where they belong: a unit's build picture is [`info.image`](#the-fields-of-info), a button as TA has drawn it is [`button.image`](#a-buttons-fields), and the map is [`Game.MapImage`](#gamemapimage).

### A picture's fields

| Field | Meaning |
|---|---|
| `w`, `h` | Its size in its own pixels. For the minimap, TA's; for the megamap, the size it has on the screen; for a button, TA's. |
| `frames` | How many frames it has: 1 for all but a sprite. |
| `x`, `y` | A sprite's own point, see [`self:DrawAnimation`](#selfdrawanimation). Not there for the map and TA's buttons. |

They can be read anywhere.

### image:Frame

```lua
image:Frame(n)  --> image
```

One frame of a sprite, as a picture of its own: with its own `w` and `h`, and drawn without the `frame` option. The first is 1, and a frame there is not is an error. Not for the map or TA's buttons.

```lua
local arrow = self.images.sliders:Frame(over and 18 or 17)
self:DrawImage(arrow, 10, 200)
```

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
- The frames of a button are its states. Of `SLIDERS` or `BUTTONS0` they are different pieces, each with its own size: ask [`image:Frame(n).w`](#imageframe).
- Files can differ between mods. For a widget that must run in all of them, `commongui.gaf` and `cursors.gaf` are the safest.
- A sprite drawn at its own size shows exactly as in the file. Otherwise it is [resized](#how-a-picture-is-resized) like any picture, but one over a million screen pixels large may be drawn as `"nearest"`, unless you say how.
- Some mods have empty files: in Total Mayhem, the art of many build pages, such as `anims/armck1.gaf`. One of those counts as not there, and stops the widget.
- Unit pictures are easier with [`info.image`](#the-fields-of-info): some mods keep them in another folder.

#### What a sprite costs

The game keeps the GAF files it has loaded until it closes: those of its effects, pointers, buttons and weapons. A sprite of one of them is drawn from the game's own copy, so **it adds next to nothing to the widget's memory**, however large the explosion.

| The file | Is read from | Counts in the [limits](#limits-and-errors) |
|---|---|---|
| a GAF the game has loaded | the game's own copy | no |
| any other GAF | a copy loaded for the widgets, shared by all that use it | the whole file, not only the sprite |
| a PCX or PNG | a copy of the widget's own | yes |
| a font | a copy loaded for the widgets | no |

The game's log has a line for each GAF: `the game's own copy` or `loaded for the widgets`. You have nothing to do for this, and nothing to wait for: widgets start only when the game has finished loading.

## Areas: what the mouse does on a widget

A picture alone lets every click through to the map. **In `Draw` only**, say what a place is. It holds until the next `Draw`.

### self:Cover

```lua
self:Cover(x, y, w, h)
```

Solid: the map under it gets no clicks. Widgets still get them in [`widget:MouseDown`](#widgetmousedown). Over a minimap or a button placed before it, too.

### self:PlaceMinimap

```lua
self:PlaceMinimap(x, y, w, h)
```

It acts as TA's own minimap does, with every click, drag and order.

### self:PlaceButton

```lua
self:PlaceButton(button, x, y, w, h)
```

It acts as that button of TA's does, also with the right button and with Shift. This is the way to build a clickable button: no `MouseDown` needed.

## Units

**A widget sees what the player can see in TA, and no more.** In a replay, that is the player being watched.

A unit value holds the unit's number and nothing else. Its fields are read when you ask, so one kept from an earlier frame is never out of date. Every field but `id` is `nil` once the unit is gone or out of sight. The game gives the number of a unit that is gone to a later one, so a value kept for long can come to mean another unit.

### Game.Units

```lua
Game.Units([filter])  --> { unit, unit, ... }
```

The units that fit the filter. Without `owner` they are the player's own, so `Game.Units()` lists all of those. An empty list if none fits.

```lua
Game.Units{ selected = true }                                       -- what the player has selected
Game.Units{ owner = "enemy", near = unit, within = 400 }            -- the enemies in sight, nearest first
Game.Units{ host = ship, role = "drone" }                           -- that ship's drones
Game.Units{ owner = { "me", "ally" }, builds = true }               -- every builder of the team in sight
```

| Filter field | Passes |
|---|---|
| `owner` | `"me"`, `"ally"` or `"enemy"`. **Of allies and enemies only what the player sees.** |
| `selected` | `true`: what the player has selected. `false`: the rest. |
| `near` with `within` | Units within that many map pixels of a unit: `near = unit, within = 300`. The list is then in order, the nearest first. `near` alone gives all of them in that order. |
| `host` | Units on that unit, and its drones, also those that are away. |
| `role` | What they are there: see [`unit.role`](#a-units-fields). |
| `builder` | The player's own units that unit built on its pieces. |
| `category` | Units with that word in the `Category` of their unit file. |
| any field of [`info`](#the-fields-of-info) | `name = "ARMPW"`, `flies = true`, `range = { min = 400 }`, also `any`, `none` and `test`: see [filters](#filters). |

- Fields combine: a unit has to fit all of them.
- **A list means any of them**: `role = { "drone", "extension" }`.
- A field that does not exist is an error.
- Another player's commander or decoy fits no filter that asks what it is: TA does not tell the two apart either.

### Game.Unit

```lua
Game.Unit(id)  --> unit
```

The unit of that number. Nothing if there is none, or the player cannot see it.

### A unit's fields

The same names and scales as in a [unit's own script](lua-unit-scripts.md#a-units-fields).

| Of any unit in sight | |
|---|---|
| `id` | Its number in the game. Always there. |
| `name`, `title` | Its unique name, and the name the game shows. |
| `info` | What the mod's files say of it: [the fields of info](#the-fields-of-info). |
| `owner` | The [player](#a-players-fields) it belongs to. |
| `mine` | Whether it is this player's. |
| `health`, `maxHealth` | In the game's points. |
| `progress` | 0 for a frame just begun, up to 1 for a finished unit. |
| `x`, `y`, `z` | Its place in map pixels. `y` is the height. For the screen, use [`unit:ScreenArea`](#unitscreenarea). |
| `vx`, `vy`, `vz` | How fast its place changes, in map pixels a second. |
| `heading` | Where it faces, in degrees: 0 down the map, 90 towards its right edge. |
| `layer` | `"ground"`, `"air"` or `"carried"`. |
| `host` | The unit that carries it. For one of the player's own drones, its mothership, also while the drone is away. |
| `role`, `hardpoint` | What it is there: `"build"`, `"extension"`, `"drone"`, `"aircraft"` or `"passenger"`; and the name of the hardpoint or piece it sits on. |

| Of the player's own units | |
|---|---|
| `kills` | How many units it has destroyed. |
| `metalMake`, `metalUse`, `energyMake`, `energyUse` | A second. |
| `building`, `buildProgress` | The unique name of what it is building, and how far that is, 0 to 1. Not there while it builds nothing. |
| `order` | What it is doing, or nothing: `{ kind = , unit = , x = , y = , z = }`. `kind` is the game's own name for the order, such as `"Moving"`; `unit` the unit it is about, if any; `x, y, z` its point on the map. |
| `queue` | What is queued with it, in the order of its build menu: `{ { name = , count = }, ... }`. |
| `weapons` | [Its weapons](#its-weapons). |
| `longestReload` | The longest reload of its weapons, in seconds. |
| `fireState`, `moveState` | The standing orders: `"hold"`, `"return"` or `"atwill"`; `"hold"`, `"maneuver"` or `"roam"`. |
| `on`, `armored`, `busy`, `buildStance`, `yardOpen`, `buggerOff` | `true` or `false`: it is switched on; it is armoured; it is in the middle of something, such as loading; a builder stands ready; a plant's yard is open; units in the way are asked to leave. |
| `menu` | The values its Lua script shows: see [below](#a-units-menu). |

- Another player's commander or decoy has no `name`, `info`, `health` or `maxHealth`: TA does not tell the two apart either.
- `fireState` to `buggerOff` are there only in a build with Lua unit scripts, and so are the roles `"build"`, `"extension"` and `"drone"`.
- Check a field before you use it.

### Its weapons

`unit.weapons[1]` is the weapon the unit file calls `Weapon1`, and so on. A slot without a weapon is missing.

| Field | |
|---|---|
| `index` | Its number, from 1. |
| `name` | Its name in the weapon files, in capitals. |
| `info` | The weapon file's facts, as [`Game.WeaponInfo`](#gameweaponinfo) gives them. |
| `target` | What it aims at now: a unit, or a table `{ x = , y = , z = }` for a point, or nothing. |
| `reloadLeft` | Seconds until it has reloaded, and 0 when it has. `math.huge` for one that keeps a stockpile and has no shot in it. |

### unit:ScreenArea

```lua
unit:ScreenArea()  --> x, y, w, h
```

Where the ground under a unit is on the screen now. A tall unit reaches above it, and an aircraft has the box where it flies.

- The box can be partly or wholly off the screen.
- Nothing if the unit is gone, if the player no longer sees it, or while the megamap is open.
- Set `refresh = 0` in [`Game.Widget`](#gamewidget), or what you draw around a unit trails behind when the map scrolls.
- Ranges and other distances on the map are in map pixels. Divide them by [`Game.screen.scale`](#the-screens-fields) to draw them:

```lua
function widget:Draw()
	local unit = Game.mouse.unit
	local info = unit and unit.info
	if not info then return end
	local x, y, w, h = unit:ScreenArea()
	if x then self:DrawCircle(x + w / 2, y + h / 2, info.range / Game.screen.scale, 0xFF6040, 1) end
end
```

### unit:DistanceTo

```lua
unit:DistanceTo(other)  --> map pixels
unit:DistanceTo(x, z)   --> map pixels
```

How far it is there over the map. Nothing when one of the two units is gone or out of sight.

### unit:AngleTo

```lua
unit:AngleTo(other)  --> degrees
unit:AngleTo(x, z)   --> degrees
```

The compass angle to there, counted as `heading` is. Nothing in the same cases.

### A unit's menu

`unit.menu` has the values the unit's [Lua script](lua-unit-scripts.md#a-menu-for-the-unit) has set with `self:SetMenu`: `true`, `false`, numbers and texts by name. TA draws none of it; your widget does.

Nothing when the script has set no value, for a unit without a Lua script, for another player's unit, and in a build without Lua unit scripts. So a menu for the one selected unit begins like this:

```lua
local selected = Game.Units{ selected = true }
local menu = #selected == 1 and selected[1].menu
if not menu then return end
```

### self:Send

```lua
self:Send(unit, name, value)  --> true or false
```

Tells the unit's script that the player chose `value`, which is `true`, `false`, a number or a text of up to 32 bytes. Its `script:Message(from, name, value)` runs at the unit's next tick, with the player as `from`, and decides what comes of it. `false` when there is no such script to tell. Only the player's own units are told, and nobody in a replay.

- **Only in `KeyDown`, `MouseDown` and `MouseUp`, and once for each key or click.** Anything else is an error: widgets cannot give orders by themselves.
- `MouseUp` is for a slider: draw it where the pointer is while it is dragged, and send the number when it is let go.
- **Show what the script answers.** Draw the value `unit.menu` gives, not the one you sent: the script can refuse it or change it.

```lua
function widget:Draw()
	local selected = Game.Units{ selected = true }
	self.unit = #selected == 1 and selected[1] or nil
	local menu = self.unit and self.unit.menu
	self.rebuild = menu and menu.rebuild
	if self.rebuild == nil then return end
	self:DrawBox(8, 300, 112, 20, 0x202020)
	self:DrawText(self.rebuild and "REBUILD: ON" or "REBUILD: OFF", 14, 303)
end

function widget:MouseDown(x, y, button)
	if self.rebuild ~= nil and Game.Inside(x, y, 8, 300, 112, 20) then
		self:Send(self.unit, "rebuild", not self.rebuild)
		return true
	end
end
```

### A feature's fields

`Game.mouse.feature` is the one the pointer is on. What stands on the map and is no unit, TA calls a feature: wrecks, trees, rocks, metal patches, steam vents. Nothing if the pointer is on none, on a unit, or on one that TA's own bar does not name.

| Field | There when | Meaning |
|---|---|---|
| `name` | always | Its unique name in the mod's files. |
| `title` | always | Its name as TA shows it, such as `"Tree"`. |
| `reclaimable` | always | Whether it can be reclaimed. |
| `metal`, `energy` | it can be destroyed | What reclaiming it gives. |

## Players

**A widget knows of an enemy what the game shows everyone, and no more.** Of you and your allies it also knows the metal and energy.

A player, like a unit, is a value whose fields are read when you ask.

### Game.Players

```lua
Game.Players()  --> { player, player, ... }
```

Everyone who plays in this game, always in the same order. Those who are defeated but still in the game stay in the list. One who has left the game is gone from it, as from TA's scoreboard (F4), and the others keep their `id`. Spectators are not in it.

```lua
function widget:Draw()
	local y = 100
	for _, p in ipairs(Game.Players()) do
		if p.relation == "ally" then
			self:DrawBox(10, y, 100 * p.metal.stored / math.max(1, p.metal.storage), 12, p.color)
			self:DrawText(p.name, 10, y)
			y = y + 16
		end
	end
end
```

### Game.Player

```lua
Game.Player(id)  --> player
```

The player with that `id`, from 1 to 10. Nothing if there is none. A unit's owner needs no number: `unit.owner.color`.

In a replay, the seat you watch from can have a commander of its own. `Game.Player` gives its owner, without a `relation`; `Game.Players` leaves it out, because it did not play in that game.

### Game.me

You, as one of the players. In a replay, or for a spectator, that is the player being watched, and nothing while that is nobody in particular: a widget for a replay must do without it. It is the player whose units are `mine`, and whose metal and energy the resource bar shows: `Game.me.metal.stored`.

It is there while the file runs, as `Game.Players` and `Game.Player` are, to choose `images` by side:

```lua
local images = {}
for _, p in ipairs(Game.Players()) do
	images[p.prefix] = "anims/commongui.gaf:" .. p.prefix .. "PAN2"
end
```

### A player's fields

| Field | There when | Meaning |
|---|---|---|
| `id` | always | 1 to 10, the same for the whole game. On another player's computer the same player can have another one. |
| `name` | always | Two players can have the same one. |
| `relation` | there is a [`Game.me`](#gameme), except as [said above](#gameplayer) | `"me"`, `"ally"` or `"enemy"`, as seen by that player. |
| `color` | always | The player's colour, ready for the drawing functions. |
| `side` | always | Such as `"ARM"` or `"CORE"`, as in [`Game.UnitInfo`](#gameunitinfo). |
| `prefix` | always | The letters that the names of that side's art begin with, such as `"ARM"` or `"COR"`. |
| `ai` | always | Whether the computer plays. |
| `alive` | always | `false` once the player has no units any more. |
| `kills`, `losses` | always | As on TA's scoreboard (F4). Where the game goes by commanders, only those count. |
| `metal`, `energy` | you and your allies | Each `stored`, `storage` (how much fits), `income` and `use` (both a second). |
| `shared` | you | What your units' Lua scripts [share](lua-unit-scripts.md#shared-values), by name: `Game.me.shared.alarm`. |

- **An ally is one who has allied with you, and you with them.** With only one of the two, it is `"enemy"`.
- `income` and `use` are missing while they are not known: the first seconds of a network game, and after a gap in the connection.
- A spectator, and who watches a replay, gets everyone's `metal` and `energy`. So does a player in a network game who is defeated and stays to watch. TADR's own resource bars do the same.

## What a unit costs and does

What the mod's files say of a unit, by its **unique name**, such as `"ARMPW"` for the Peewee. It is the same for every player and for the whole game, so you can ask once, in `Activate`, and keep the answer. It is one table for each unit name: read it, do not write to it.

For a unit on the map, with its health and its owner, see [Units](#units). Its `unit.info` is the same table.

### Game.UnitInfo

```lua
Game.UnitInfo(name)             --> info
Game.UnitInfo(name, filter)     --> info
Game.UnitInfo(filter [, sort])  --> { info, info, ... }
```

| You give | You get |
|---|---|
| a name | That unit's [info](#the-fields-of-info). Nothing if the mod has no such unit. |
| a name and a [filter](#filters) | The same, but also nothing if the unit does not fit the filter. |
| a filter | A list of every unit that fits. `{}` fits all of them. |

```lua
local info = Game.UnitInfo("ARMPW")
self:DrawText(info.title .. ": " .. info.metal .. " metal", x, y)

-- only for units that fit: mark what can shoot very far
if Game.UnitInfo(button.unit, { range = { min = 3000 } }) then
	self:DrawBox(x, y, w, h, 0xFF6655, 2)
end

-- long-range ARM buildings that cost little, longest range first
local guns = Game.UnitInfo({
	side = "ARM", mobile = false, range = { min = 1000 }, metal = { max = 2000 },
}, "-range")
```

- **A name gives one info, a filter gives a list.** If nothing fits, the list is empty, and an empty list still counts as true in Lua. So test it with `#guns > 0`.
- `sort` is the name of a field: `"metal"` gives the lowest first, `"-metal"` the highest. Equal ones, and all without `sort`, stay in the game's own order.
- Ask for a list once, in `Activate`. All units at once took 11 to 68 milliseconds, depending on the mod and the computer, which is a frame or more.

A table by unique name is the simplest way to treat a few units in your own way:

```lua
local special = { ARMCOM = 0xFFD700, CORCOM = 0xFFD700 }

local function FrameColor(name)
	local info = Game.UnitInfo(name)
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
| `image` | Its build picture from the mod: the one TA's own menu shows for it when the selected unit can build it, else the one in `unitpics`. Nothing if it has none. You can ask for it in every `Draw`: the picture is read once, so two builders with different pictures of one unit show the first. Filters do not know it. |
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
local economy = Game.UnitInfo({
	builtBy = "ARMCK",
	any = { { extractsMetal = { min = 0.0001 } }, { energyMake = { min = 20 } } },
	none = { { makesMetal = true } },
}, "metal")
```

- **A mistake is an error**, also when no unit gets as far as that criterion: a field there is not (`rnage`), a wrong kind of value (`flies = 1`), or `any = { flies = true }` without the inner table.
- A unit the mod does not have, in `builtBy` or `canBuild`, is no mistake. It just fits nothing, so one widget can name units of several mods.

### Game.WeaponInfo

```lua
Game.WeaponInfo(name)  --> info
```

What the mod's files say of a weapon, by its name in the weapon files, in any case. Nothing if the mod has none of that name. `weapon.info` of [a unit's weapon](#its-weapons) is the same.

| Field | Meaning |
|---|---|
| `name`, `title` | The weapon's name and the name the game shows. |
| `range`, `areaOfEffect` | In map pixels. |
| `damage` | Its `default` damage. |
| `reload` | Seconds between shots, for an unhurt unit with no kills. |
| `velocity` | Map pixels a second. |
| `energy`, `metal` | What a shot costs. |
| `turret`, `ballistic`, `lineOfSight`, `vlaunch`, `beam`, `tracks`, `dropped`, `stockpile`, `commandFire`, `paralyzer`, `toAir`, `underwater` | `true` or `false`, as the weapon file's switches of those names. |

## Buttons and the build menu



### Game.PanelButtons

```lua
Game.PanelButtons()  --> { button, button, ... }, panel
```

The buttons of TA's side panel, on the page it shows now. `panel` is that page's name. For a unit's own page it starts with the unit's name and the page's number, such as `ARMLAB1`.

Some mods fill empty places with buttons whose names have `PATCH` or `EMPTY` in them.

### Game.BuildButtons

```lua
Game.BuildButtons()  --> { button, button, ... }, whole
```

One button for everything the selected builder can make, from **all** its pages, in their order. An empty list if it builds nothing.

`whole` is `false` if another page of TA's has something that is not a unit, such as a missile to stockpile. Then show the `"page"` buttons of [`Game.PanelButtons`](#gamepanelbuttons) too, so that the player can get there.

These buttons work everywhere the panel's do.

### A button's fields

| Field | `PanelButtons` | `BuildButtons` | Meaning |
|---|---|---|---|
| `id`, `name` | yes | yes | What TA calls it. |
| `kind` | yes | `"build"` | `"build"`, `"order"`, or `"page"` for the arrows and tabs. |
| `unit` | build buttons | yes | The unique name of the unit it makes, for [`Game.UnitInfo`](#gameunitinfo). |
| `queued` | yes | yes | How many are in a factory's queue. |
| `held` | yes | yes | It is pressed in. In the build menu: the building now on the pointer. |
| `disabled` | yes | `false` | Greyed out, as TA shows a button this unit cannot use. Pressing it does nothing. |
| `image` | yes | if TA shows its page | The button as TA has drawn it, text and state included, at `button.w` by `button.h`. An order's state ("FIRE AT WILL") is easiest to show this way. For a build button on another page, use the unit's [`info.image`](#the-fields-of-info). |
| `text`, `help` | if it has one | no | Its text, and the line TA shows for it. |
| `key` | if it has one | if it has one | The letter the mod gave it. TA itself only listens to those of the page its panel is on. Pages use the same letters again. |
| `page` | no | yes | The page it has in TA's own menu. |
| `x`, `y`, `w`, `h` | yes | yes | Its place and size in TA's panel, or on that page of the menu, in *TA's pixels*. |

Ask for the list again in each `Draw`: it changes with the selection.

### button:Press

```lua
button:Press([right])
```

Does what a click on that button does, with `right` a right click. Shift counts if the player holds it.

**Only in `KeyDown` and `MouseDown`, and once for each key or click.** Anything else is an error: widgets cannot give orders by themselves.

```lua
function widget:KeyDown(key)
	local button = key == "Q" and Game.BuildButtons()[1]
	if button then
		button:Press()
		return true
	end
end
```

### self:KeepOrders

```lua
self:KeepOrders()  --> true or false
```

**In `Draw` only.** TA's panel stays on its orders page while your widget shows the builds, so `Game.PanelButtons` has the orders. `false` if this unit's panel has no such choice; then nothing changes. Call it in every `Draw` that needs it.

## The minimap



### Game.MapImage

```lua
Game.MapImage()      --> image
Game.MapImage(w, h)  --> image
```

**Without a size, TA's minimap** with its dots, fog and radar. [`self:DrawImage`](#selfdrawimage) needs a size for it; `image.w` and `image.h` are its own in *TA's pixels*, to keep the map's proportions. Nothing while there is no minimap.

**With a size, the map as the megamap draws it** (Tab): its detailed ground, the fog, the units' icons and the shots. It is made for a room of `w` by `h` on the screen, at as many screen pixels, so drawn at that size it is as sharp as the screen is. The map keeps its proportions inside that room; `image.w` and `image.h` give the size it has. Nothing while there is no megamap, as when the player has it switched off.

- The two have the same proportions, so [`self:DrawCameraBox`](#selfdrawcamerabox) and [`self:PlaceMinimap`](#selfplaceminimap) work on both.
- The megamap's ground is made once for each map and size; the rest at most as often as the megamap's own (`MegamapFpsLimit`).
- One size of it for each widget: the last one asked for in that `Draw`.

```lua
local image = Game.MapImage(240, 240) or Game.MapImage()
```

### self:DrawCameraBox

```lua
self:DrawCameraBox(x, y, w, h [, color])
```

**In `Draw` only.** The box of what the camera sees, for a minimap drawn at that place. White if you give no colour.

```lua
function widget:Draw()
	local map = Game.MapImage()
	if not map then return end
	local w, h = map.w, map.h
	self:DrawImage(map, 8, 8, w * 2, h * 2)
	self:DrawCameraBox(8, 8, w * 2, h * 2)
	self:PlaceMinimap(8, 8, w * 2, h * 2)
end
```

## The game's state and time

| Field | Meaning |
|---|---|
| `Game.time` | Seconds the game has been played. It stands still in a pause and follows the game's speed. |
| `Game.paused` | Whether the game is paused. |
| `Game.waterLevel` | The height of the sea, in map pixels. |

A clock that never stands still, and the time of day, are on [`Game.screen`](#the-screens-fields).

## Saving and the log



### self:Save

```lua
self:Save(name, value)
```

Keeps a number, `true` or `false`, or a text of one line and up to 1000 bytes, for this widget and all later games. `nil` forgets it.

- `name` is 1 to 60 letters, digits, spaces, dots, `-` and `_`. `enabled` is taken: the HUD settings use it.
- It goes to `hud.ini` beside the exe at once. So save in `MouseUp`, not in every `MouseMove`.

### self.saved

`self.saved.side` is what was saved as `side`, as the kind it was saved as, or nothing. It can be read while the file runs too, as `widget.saved.side`. Writing to it is an error: [`self:Save`](#selfsave) changes it.

```lua
local x = self.saved.x or 20
```

For a value that can be `false`, ask for `nil`: `if self.saved.open == nil then ... end`.

### Game.Log

```lua
Game.Log(...)
```

Writes a line to the game's log, `tdrawlog.txt`, with the widget's name. `print` does the same.

## Limits and errors

**An error stops the widget, not the game.** TA's original is back in the same frame, the other widgets go on, and the HUD settings show the reason. The whole list of calls is in the log. The widget stays off until it is switched on again, the files are read again (`+hud reload`), or the next game begins.

| What | Limit | Past it |
|---|---|---|
| one call from the game | 1 second | the widget is stopped |
| drawing what one `Draw` asked for | 1 second | the widget is stopped |
| functions that call one another through `string.gsub`, `table.sort` or coroutines | 128 kB of the game's own stack | the widget is stopped |
| lines written with `print` or `Game.Log` in one call | 200 | an error |
| one text, or one table | 8 MB: a text of 8 million bytes, a table of 524,288 values in a row or 262,144 keys | an error, "not enough memory" |
| memory | 64 MB for Lua, and another 64 MB for pictures | stopped; `info.image` is nothing. Sprites from [the game's own copy](#what-a-sprite-costs) do not count |
| things drawn in one `Draw`, areas included | 4096 | an error |
| text in one `Draw` | 1 MB | an error |
| pictures | 512 a widget, build pictures included | the same as for memory |
| widgets | 64 | the rest are not loaded |
| areas | 256, of all widgets together | the rest do nothing |
| buttons in a list | 256 | the rest are missing |
| fonts | 48 different ones, of all widgets together; each size, and bold, counts as one | the wrong font is used |

Catch an error yourself with `pcall`, as in any Lua. A widget that is being stopped cannot: once a call has passed its second or its depth, every further step of it is the same error again.

The second runs inside `string.find`, `string.match`, `string.gmatch`, `string.gsub` and `table.sort` too: a pattern that backtracks without end, or a sort of a huge table, is stopped like a loop that never ends. Anything else Lua's own functions do to a text or a table is kept short by the 8 MB, so a widget that tries to hold the game is still stopped: of sixteen ways tried, the slowest took 1.3 seconds.

**In a multiplayer game**, and in a replay of it, only the widgets in TA's archives run, as their own files set them. Files beside the exe are not read, and there are no HUD settings: a widget that stops with an error stays off for that game, and the log says why. See [the guide](../src/widgets/examples/README.md#single-player-and-multiplayer). `self:Save` and `self.saved` work as always.

TA's archives are every one it loads from the game's folder, not only the mod's: a player who adds an archive of their own runs its widgets in a multiplayer game too, and each player's copy of the mod's `.ini` decides the Minimalistic Left Sidebar. What keeps that fair is what a widget can do at all: it sees only what the player's own HUD shows, and it cannot act by itself. Under one real click or key of the player it can press one of TA's buttons, or one entry of the selected unit's build menu, also on a page TA is not showing, and send one value to the Lua script of one of the player's own units.

**No widget runs** in a game whose host has switched TADR's extra features off, other than in a replay of it.

## What Lua has

| | |
|---|---|
| **Libraries** | `string`, `table`, `math`, `bit`, `coroutine` |
| **Functions** | `assert`, `error`, `getfenv`, `getmetatable`, `ipairs`, `next`, `pairs`, `pcall`, `print`, `rawequal`, `rawget`, `rawset`, `select`, `setfenv`, `setmetatable`, `tonumber`, `tostring`, `type`, `unpack`, `xpcall` |
| **Not there** | `io`, `os`, `debug`, `ffi`, `jit`, `package`, `require`, `load`, `loadstring`, `dofile`, `loadfile`, `string.dump`, `collectgarbage` |

Each widget has its own Lua: a global of one is not seen by another. `Game`, `self` and what they give have no metatable you can reach or replace: `getmetatable` gives `false`.

Two things differ from plain Lua:

- `xpcall` calls its handler after the error is caught, not at the place it was raised. With no `debug` library a widget cannot tell the difference.
- Nothing is compiled: LuaJIT runs the widgets in its interpreter, where every limit above can be checked.

## For TADR's developers

The guards on what a script may do (memory, time, depth, lines, the libraries it gets) are not the widgets' own: they are in [`src/lua/core.c`](../src/lua/core.c), which the [units' scripts](lua-unit-scripts.md) run on too, so that a guard added for one is there for the other. It is in the build when either `LUA_ENABLE` or `LUA_ENABLE` is 1.

`src/widgets` runs the widgets and knows nothing of the game. Everything it learns comes through the functions of `WgGame` in [host.h](../src/widgets/host.h), which [HudWidgets.cpp](../src/DDraw/HudWidgets.cpp) fills in.

What a widget is told of units, players and the mod's files is shared with the units' scripts as well: the fields and the filter are in [`src/lua/facts.c`](../src/lua/facts.c), and [LuaFacts.cpp](../src/DDraw/LuaFacts.cpp) fills them from the game.

| In Lua | Through `WgGame` | From the game |
|---|---|---|
| `Game.Players`, `Game.Player`, `Game.me` | `players` | `TAdynmemStruct::Players`, and for an ally in a network game the rates from [EconomyPanels.cpp](../src/DDraw/EconomyPanels.cpp). See below |
| `player.shared` | `shared` | the units' host, `UgHostShared` |
| `Game.Unit`, and most fields of a unit | `unit` | `LuaFacts::Unit`, under the rules of TA's unit bar (`0x46A860`) |
| `Game.Units` | `units`, `passes` | `LuaFacts::Units`: the players' stretches of the unit array, the engine's categories (`0x51E6B4`), and line of sight |
| `x` to `heading`, `layer`, `order` | `place`, `layer`, `order` | `LuaFacts::Place`, `LayerOf`, `OrderOf` |
| `host`, `role`, `hardpoint` | `hostOf`, `roleOf` | `UnitStruct::TransporterUnit_p`, `LuaDrones::MotherOf`, `UgHostRole` |
| `on` to `moveState` | `get` | COB's `GET`, by `CobInterpreter::Get` |
| `weapons` | `weaponName`, `weaponTarget`, `weaponReload` | the unit's weapon slots |
| `queue` | `queue` | `0x439D80` for each entry of the unit's menu, by [HudBuildMenu.cpp](../src/DDraw/HudBuildMenu.cpp) |
| `unit.menu`, `self:Send` | `menu`, `send` | the unit's script, by `LuaUnits::HostOf` and `LuaUnits::MenuPress` in [LuaUnits.cpp](../src/DDraw/LuaUnits.cpp). What is sent waits there for the unit's next tick |
| `Game.mouse.unit` | `unitUnderMouse` | `TAdynmemStruct::MouseOverUnit` |
| `Game.mouse.feature` | `featureUnderMouse` | `TAdynmemStruct::MouseOverFeature`, under the rules of TA's bar (`0x46B78C`) |
| `Game.mouse.button`, `Game.PanelButtons` | `hoveredButton`, `buttons` | the gadgets of TA's side panel |
| `unit:ScreenArea` | `area` | `UnitStruct::XPos`, `YPos`, `ZPos`, `SizeFootX`, `SizeFootZ`, less `EyeBallMapXPos`, `EyeBallMapYPos` |
| `Game.UnitInfo`, `Game.WeaponInfo` | `facts` | `TAdynmemStruct::UnitDef`, and the weapon types |
| `makes`, `builtBy`, `canBuild` | `facts.builds` | the units' `.GUI` pages and the download menus, read once by [HudBuildMenu.cpp](../src/DDraw/HudBuildMenu.cpp) |
| `Game.BuildButtons` | `buildMenu` | the same, with the queue from `0x439D80` |
| `button.image` | `buttonPixels` | the panel's own surface |
| `button:Press`, `self:PlaceButton` | `pressButton`, `pressMenu` | a click on TA's button; for the build menu what that does (`0x41AA00`) |
| `self:KeepOrders` | `hasOrders`, `keepOrders` | bit 22 of `UnitStruct::UnitSelected`, the page TA shows |
| sprites of a `.gaf` | `loadedGaf` | the list of banks at `0x147AB` (`0x429700`), `commongui_GAF`, `textures\logos.GAF` at `0x148D7`. See below |
| `info.image` | `unitSprite`, `unitPicture` | the menu's own sprite, or the `.PCX` in the folder named at `0x505FE4` |
| `Game.MapImage()` | `minimapPixels` | `TAdynmemStruct::RadarFinal` |
| `Game.MapImage(w, h)` | `megamapPixels` | a second set of the megamap's layers at that size, by [fullscreenminimap.cpp](../src/DDraw/fullscreenminimap.cpp) |
| `self:DrawCameraBox` | `cameraBox` | `EyeBallMapXPos`, `EyeBallMapYPos` |
| `Game.time`, `Game.paused`, `Game.waterLevel` | `gameTime`, `paused`, `waterLevel` | `GameTime`, `IsGamePaused`, `SeaLevel` |
| `Game.Part` | `originalArea` | [FloatingHud.cpp](../src/DDraw/FloatingHud.cpp), and the areas of the widgets |
| `self:Save`, `self.saved` | `save`, `load` | `hud.ini`, by [HudIni.cpp](../src/DDraw/HudIni.cpp) |

### Single player and multiplayer

`HudSettings::Allowed` is the one rule: true in a skirmish or a campaign mission (`GameingState::State`), false in a network game and its replay. The panel, the widget size, the layout, whether a widget is on, and the loose files all ask it. What a widget saves itself (`self:Save`) is kept in every game. It does not tell the mod's archives from others a player has added (see *Limits and errors*, above). To read a file from the archives only, [HudWidgets.cpp](../src/DDraw/HudWidgets.cpp) opens it with an empty mode: TA (`0x4BB2E0`) uses the mode for loose files alone, and nothing opens with an empty one.

### What a widget may know of a player

`Players` in [LuaFacts.cpp](../src/DDraw/LuaFacts.cpp) decides, not `host.c` and not a widget: TA has the metal and energy of every player in memory, also an enemy's. Only for `seesEconomy` are they copied at all. The rules are those of the ally resource bars (`EconomyPanels::Sample`) and of the scoreboard (`0x494CE6`), so a widget gives nobody an advantage over the original HUD.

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
