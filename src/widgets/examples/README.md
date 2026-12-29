# HUD widgets

A widget is one Lua file in the `widgets` folder beside the game's exe, or under `widgets/` in a
mod's archives. It can draw anywhere on the screen, and it can take the place of one of TA's own
parts. TA's part is hidden only while such a widget runs: switch the widget off, or let it fail, and
the original is back in the same frame.

**The feature is on in Total Mayhem's build and off in the other mods'.** It works in a `tdraw.dll` built with
`LUA_WIDGETS_ENABLE 1`, see [for mods](#for-mods-ship-widgets-with-your-mod).

**TADR comes with no widgets.** They come from a mod, or from a player for single-player games. The
files in this folder are working examples to copy from: put one in `widgets`, with the `common`
folder, and switch it on.

## Single player and multiplayer

**Changing the HUD is for single-player games**: skirmishes and campaign missions. In a multiplayer
game everyone has the HUD of the archives in their game folder: the mod's, and any a player added.
A widget there still sees only what the player's own HUD shows, and gives no orders.

| | Single player | Multiplayer, and replays of it |
| --- | --- | --- |
| The HUD settings (Ctrl+F3, `+hud`) | yes | no |
| Widgets in the archives (the mod's, or one a player added) | yes | yes |
| Files in the `widgets` folder | yes | not read, also not in place of the mod's own |
| A widget is on or off | as you chose | as the mod's file says (`enabled`) |
| Minimalistic Left Sidebar | as you chose | as the mod's `.ini` says; off if it says nothing |
| Original, Widget or Off, and Size | as you chose | the mod's widget, or TA's own part; 100% |
| What a widget saves itself | kept | kept |

## For players

- **Ctrl+F3**, or `+hud` in the chat line, opens the HUD settings in a single-player game.
- **Minimalistic Left Sidebar** removes the column on the left of the screen: the battlefield goes to
  the edge, and only TA's panels lie over it. It is off at first, unless the mod turns it on, and
  takes effect from the next game on. It has nothing to do with the megamap.
- With it on, each part (minimap, build and order panel, resource bar, unit info bar) is **Original**, **Widget**
  or **Off**. These change at once.
- Each widget has its own **On** and **Off**. One that failed says why. Neither is lit while its part is on
  **Original** or **Off**: the widget is then hidden, and says so. **On** brings it back.
- **Size** makes all widgets larger or smaller. They already grow with the screen above 1080p.
- `+hud reload`, or **Read the files again**, loads changed files without leaving the game.

### The build and order panel

`build_panel.lua` shows everything the selected unit can build, with its orders below. It has
twelve pictures to a page, four across and three down, about a tenth of the screen's height each. A
longer list has more pages: the button over it, or the wheel, turns them.

- The two little pages in its top right corner switch to **TA's pages**: every button in the place it
  has in TA's own menu, with the pages side by side. Click them again for twelve to a page.
- A click on a cell does what TA's button does: Shift adds five to a factory's queue, the right
  button takes one away.
- A list longer than twelve has four groups over it: Economy, Combat, Utility, Builders. Click one to
  see only that, and again for everything. A grey one is empty for this unit.
- Some mods have letters of their own on build buttons. The panel shows them and they work. A letter
  that comes back on a later page is for the picture you see.
- Click **Grid keys** to use the whole panel from the keyboard instead. Q W E R, A S D F, Z X C V press
  the twelve cells and B turns the page. In a long list Z, X, C or V picks the group first, and
  Backspace goes back to everything. On TA's pages there are no groups: the letters are on two pages
  side by side, and B moves them on.
- The groups come from each unit's stats. A mod can move units in `widgets/common/categories.lua`.

Your choices are in `hud.ini` beside the exe. Delete it to start again.

## A first widget

`widgets/hello.lua`:

```lua
local widget = Game.Widget{
    name = "Hello",
    description = "The metal you have, in the top left corner.",
    author = "You",
}

function widget:Draw()
    local me = Game.me
    if not me then return end
    self:DrawBox(8, 40, 120, 26, Game.Color(0, 0, 0, 0.6))
    self:DrawText("Metal " .. math.floor(me.metal.stored), 16, 46, { size = 14 })
end
```

Every file calls `Game.Widget` once. It returns the table that functions such as `Draw` are added to.
`Game` is the game: reading it needs no brackets. `self` is the widget, and drawing is something it does.
Only files directly in `widgets/` are widgets. Shared files go in a folder under it, and
`Game.Include("widgets/common/look.lua")` runs one.

## For mods: ship widgets with your mod

- **Switch the feature on in your mod's build**: set `LUA_WIDGETS_ENABLE` to `1` in the mod's
  `src/DDraw/config_*.h`. It is `0` in every mod for now, and with `0` none of this is there. `1` alone
  changes nothing on the screen: the widgets and the `.ini` line below are yours to add.
- **Put them in an archive of the mod**, such as its `.gp3` or `.ufo`, under `widgets/`, with their
  pictures, fonts and shared files. Loose files are fine while you work on them, but a multiplayer
  game does not read them.
- **`enabled` in the file is your default.** Leave it out, or write `true`, for a widget every player
  should have. `false` is for one that a player can try in a skirmish.
- **If a widget takes the place of one of TA's parts**, add this line under `[Preferences]` in the
  `.ini` your mod's exe reads (`totala.ini`, `ta.ini` or one named after the mod), or the widget
  waits and TA's part stays:

  ```ini
  MinimalisticLeftSidebar = TRUE;
  ```

  It removes the empty column on the left, so that the space of a part is free once the part is gone.
- **Test it in a skirmish**, with Ctrl+F3 and `+hud reload`. Then pack it and play one multiplayer game.

## Take the place of one of TA's parts

Add `replaces` to a widget, and TA's own part is hidden while the widget runs. Nothing else is needed:
there is no function to hide a part. `widgets/mybar.lua`, in place of TA's resource bar:

```lua
local widget = Game.Widget{
    name = "My bar",
    description = "Metal and energy in one line.",
    author = "You",
    replaces = "topbar",
}

function widget:Draw()
    local me = Game.me
    if not me then return end
    local x, y, w, h = Game.screen.w / 2 - 130, 6, 260, 30
    self:DrawBox(x, y, w, h, Game.Color(0, 0, 0, 0.6))
    self:DrawText(("Metal %d   Energy %d"):format(me.metal.stored, me.energy.stored), x + 12, y + 8, { size = 14 })
end
```

| `replaces` | TA's part |
| --- | --- |
| `"minimap"` | the minimap |
| `"sidepanel"` | the build and order panel |
| `"topbar"` | the resource bar |
| `"bottombar"` | the unit info bar |

A list, such as `{ "topbar", "bottombar" }`, takes several.

- **Draw where you like.** TA's part leaves its place empty, and the map shows there.
- **It needs the Minimalistic Left Sidebar**, see
  [for mods](#for-mods-ship-widgets-with-your-mod), and the part set to **Widget** in the HUD settings, as it is at
  first. Switching the widget on there sets the part too.
- **To hide a part and put nothing there**, set it to **Off** in the HUD settings. No widget is needed.
- **If two widgets want the same part**, the one with the lower `layer` gets it and the other waits.

## Where to go from here

**Every function, callback and field is in [the reference](../../../docs/lua-widgets.md)**.

The examples, from small to large:

| File | Shows how to |
| --- | --- |
| `clock.lua` | draw a small box, drag it with the mouse, and save where it was left |
| `resources.lua` | replace one of TA's parts, and read metal and energy |
| `minimap.lua` | show TA's minimap at another size, with all its clicks and orders |
| `unit_info.lua` | read the unit, wreck or tree under the pointer, what the mod's files say of it, and the button there |
| `game_art.lua` | a small window made of TA's own art: metal, buttons that press in, TA's letters, an explosion when you click Stop |
| `unit_marks.lua` | draw on the map around a unit: a ring, a health bar, its range |
| `build_panel.lua` | use the whole build menu, TA's buttons, pages and the keyboard |
| `common/look.lua` | share colours and helpers between widgets |
| `common/categories.lua` | sort units by what they are |

Three things to know before you start:

- **Sizes are for 1080p.** On a larger screen the game makes everything larger by itself.
- **A widget sees what the player can see, and cannot give orders by itself.** It can press one of TA's
  buttons for the player, once for each key or click.
- **An error stops only that widget.** TA's original comes back, and the HUD settings show the reason.
  Correct the file, then `+hud reload`.
