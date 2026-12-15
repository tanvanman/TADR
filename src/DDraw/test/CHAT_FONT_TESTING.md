# Chat font (ChatFont.cpp): how it is tested

`ChatFont` draws chat text with a TrueType face rasterised by GDI into an 8-bit
glyph atlas. Two paths use it:

* `ChatRenderer = tadr` with `ChatFontSize > 0` (ChatLayout), at that size;
* the Ctrl-F2 chat backdrop with `ChatRenderer = engine` ("crisp chat",
  ChatBackdrop's DrawText hook), at the COMIX line height + 2 (16), its ASCII
  ink placed one row under the line's top.

The face, decided once per process:

1. Haettenschweiler, the one `anims/hattfont12.gaf` (sequence
   "Haettenschweiler (120)") was made from, if it is installed in Windows.
   It is not bundled.
2. Otherwise ESCFONT, an original face made for this (see "The bundled
   file"), bundled as RCDATA `CHATFONT_TTF` (20) and registered privately with
   `AddFontMemResourceEx` (never inside DllMain, never when 1 works).
3. If the resource is missing, will not register, or GDI hands back another
   face, ChatFont refuses and the native font is drawn.

Each atlas build logs one `[ChatFont] ...` line (at most 16) with the face and
where it came from, or why the native font is used.

## Offline: `chat_font_test.py` (fake engine: the real ChatFont.cpp, real GDI)

```
python chat_font_test.py                      # 7 variants + static checks
python chat_font_test.py --dll ..\Public\tdraw.dll --mutants
```

Needs MSVC (found with vswhere, 32-bit like tdraw.dll). No game.

Every working variant (installed, preferred, bundled, renamed) checks:

* every size 1..128 builds, with the cell height GDI gives that size;
* each byte 0x21..0xFF the face has a glyph for, drawn by DrawString, is
  pixel-identical to GDI drawing it (14 sizes);
* whole strings are pixel-identical to GDI drawing the string (8 sizes x 4
  strings, incl. `j`, `ÎÏîï`, brackets);
* the first inked glyph's ink starts at x, with a `j` hook too, and leading
  spaces advance;
* `Measure` ends where DrawString's pen ends, whatever precedes the last
  glyph: spaces, control bytes, a glyph with a side bearing. This is the
  backdrop box width;
* `AsciiInkOffset` puts the top of the ASCII ink where it says (sizes 8..48);
* no write outside the surface, for text placed anywhere from far off-screen
  left/top to past right/bottom (pitch > width);
* no wrap into the next row when `ScreenRect.right > lPitch`;
* no ink outside the line's rows;
* no GDI handle leak over 200 rebuilds;
* the log is capped at 16 lines and stays silent on a cached Ensure.

The crisp check (installed, bundled, renamed): at 16 px on the 14 px pitch,
the ASCII ink stays inside the black box (rows -1..14).

| variant | what it proves |
|---|---|
| static | resource.h, ddraw.rc (one RCDATA line, outside the per-config `#if`), the TTF's family name and weight, and ChatFont.cpp's faces and weight agree. The TTF's licence record is the SIL Open Font License, `ESCFONT-OFL.txt` sits next to it, and fsType allows embedding. Every defined cp1252 byte has a glyph (other code pages reported) |
| installed | Haettenschweiler installed here is drawn, and the bundled font is never registered. Its crisp placement equals the build tested in game (16 px drawn at y - 2: `AsciiInkOffset` 3). **Skipped on a machine without Haettenschweiler** |
| preferred | the same order with Verdana as the preferred face, so it is checked on any machine |
| bundled | preferred face installed nowhere: ESCFONT from the resource is drawn |
| renamed | the bundled TTF renamed to a family installed nowhere: proves resource -> AddFontMemResourceEx -> CreateFont on any machine |
| substitute | a bundled face name the resource does not provide: GDI returns Arial; refuse |
| missing | no resource: refuse, log says so |
| corrupt | a resource that is not a font: AddFontMemResourceEx rejects it; refuse |
| `--dll` | the built tdraw.dll carries RCDATA 20 byte-identical to the TTF |
| `--mutants` | 23 source mutations of ChatFont.cpp; each must make a variant or the static check fail. They cover the face names and order, the face checks, registration, the log, the rasteriser, the clips, the anchor and Measure, and the ASCII offset |

Blind to (state it with any result): TotalA.exe, the chat hooks
(0x464060, 0x4A50E0), ChatLayout's layout and line fitting, the palette and
the colour/outline options, cnc-ddraw scaling, other locales than this
machine's (cp1252), timing inside the game, and what a player sees.

Also printed, not asserted:

* the one-off atlas build time per size;
* the letter heights per size, as H and a rows. The game's hattfont12 has
  H 10 / a 8. Haettenschweiler and ESCFONT give the same rows at every size
  12..20 (16 px: H10/a8).

Bytes the face has no glyph for are listed, not compared. GDI draws its
missing-glyph box for them, differently for different requested weights, so
the test's weight-neutral reference would not match. For both faces these are
DEL and the five bytes cp1252 leaves undefined.

## The bundled file

`resources/default/fonts/ESCFONT.ttf`, 218 680 B, a new font made for this
change: every glyph was built from rectangles, rounded rectangles and straight
strokes by a script that is not part of this repository. No outline or bitmap
of another font was read. SIL Open Font License 1.1, text in `ESCFONT-OFL.txt`
and in the font's own name records. Weight 400, drawn with FW_NORMAL, which the
static check asserts (a mutant to FW_BOLD must fail it).

It stands in for Haettenschweiler, so its proportions follow Haettenschweiler's
measured metrics: the capital height at each pixel size from 12 to 36 px is
the height GDI gives Haettenschweiler's `H` at the same cell height, and
x-height, descender and stem width follow from that. These are numbers
measured from GDI's rendering. No shapes were traced or copied.

How it draws: the em equals the GDI cell, so `ChatFontSize` N draws at exactly
N px (Haettenschweiler: 15 draws as 14). For 9..36 px the font carries
pixel-placed 1-bit bitmaps (EBLC/EBDT strikes), so GDI draws stored pixels.
Above 36 px it draws the hinted outlines. Checked outside this repository on
the committed file: GDI draws every cp1252 character at every size 9..36
exactly as stored (6 104 renders), no ink leaves the cell, and no two
characters share a bitmap, except NBSP = space, soft hyphen = hyphen, `‚` =
`,`, and at 9 px `©` = `®` and `ª` = `º`. Accents stand clear of their letter
wherever the cell has 3 free rows above it (4 for the ring). Where it has
fewer they touch: capital accents at 9, 10 and 12 px, the ring of `Å` at 11, 13
and 14 px and of `å` at 9 and 10 px.

Against Haettenschweiler, same three lines of chat, totals:

| size | 9-11 | 12 | 13 | 14-17 | 18-20 | 21-23 | 24-36 |
|---|---|---|---|---|---|---|---|
| width | +66..+86% | +38% | +21% | +4..+8% | +13..+19% | -2..+4% | +2..+17% |
| ink | +18..+45% | +20% | +15% | -2..+6% | +9..+19% | -2..+3% | -5..+6% |

Below 12 px Haettenschweiler's letters close into blobs (6 px capitals) and
ESCFONT keeps them open, so it is much wider there. From 14 px up it is at
most about a fifth wider. The step at 18 px is where stems go from 1 to 2 px.

Coverage, by defined bytes with a glyph:

| code page | glyphs |
|---|---|
| cp1252 | all (asserted) |
| cp1254 | 211/216 (no Ğ ğ İ Ş ş) |
| cp1250 | 165/218 |
| cp1257 | 164/211 |
| cp1251 (Cyrillic) | Latin only, 127/222 |
| cp1253 (Greek) | Latin only, 134/206 |

TotalA.exe's text input refuses every byte outside 0x20..0x7F (see below), so
typed chat never needs them. A player name could.

## Live tests (run 2026-12-15)

Escalation ReleasePublic build in a test install, 1920x1080, cnc-ddraw, one
skirmish per run, typed chat lines, screenshots. "Pixel-identical" means each
shown line matched, pixel for pixel, a render made with separate GDI code, with
no chat-coloured pixel left over. The judge and input script belong to the
local autotest harness, not to this repository. Haettenschweiler is installed
on the test machine. The bundled path was run with a test build whose
preferred face was a name installed nowhere, so ESCFONT is used, as on a
machine without Haettenschweiler.

| build, settings | result |
|---|---|
| production, `ChatRenderer = tadr`, size 24, outline | `[ChatFont] Haettenschweiler at 24 px (installed): cell 24 px, ascent 21`; pixel-identical; pitch 24 px; outline whole |
| production, `engine`, Ctrl-F2 backdrop on | `... at 16 px (installed): cell 16 px, ascent 14`; pixel-identical; lines 14 px apart; chat pixels identical to the 2026-12-14 build (first screenshot whole; second: the shared lines, apart from rows the earlier shot's extra older line covered) |
| production, `engine`, size 0, backdrop off | no `[ChatFont]` line |
| bundled test build, `tadr`, size 24, outline | `[ChatFont] ESCFONT at 24 px (bundled; TADRNoSuchFaceLive not installed): cell 24 px, ascent 21`; pixel-identical; pitch 24 px; outline whole |
| bundled test build, `engine`, backdrop on | `... ESCFONT at 16 px (bundled; ...): cell 16 px, ascent 14`; pixel-identical; lines 14 px apart; ink inside the black boxes |

Seen in the screenshots, not asserted: at 24 px ESCFONT's `the quick brown
fox jumps over the lazy dog.` is 421 px wide with 3 146 ink pixels, against
Haettenschweiler's 376 px and 3 082; in crisp mode (16 px) 232 px and 700
against 227 px and 687.

Not run in game: a machine where Haettenschweiler is not installed. There the
production build takes the same path as the bundled test build, which differs
only in the preferred face's name.

**Crisp mode size** (measured 2026-12-14 with Haettenschweiler). At the line
pitch itself (14 px) `<` and `>` collapsed into near-dashes and several digits
were ragged: GDI's non-antialiased rendering at that size. Crisp mode
therefore asks for line pitch + 2 (16 px) and places the top of the ASCII ink
one row under the line's top. In both faces the ASCII ink then spans rows
1..13 of the 14-row pitch (offline, printed by the test), so ASCII on
consecutive lines cannot touch. An accented capital (rows down to -2) under a
descender can. With Haettenschweiler, 17 px makes `3` read like `8` and 18 px
spills below the box.

**Earlier build (2026-12-14), the same Haettenschweiler file then bundled in
the DLL.** These results are not repeated above and still apply: with PR #23's
options off, chat was identical to v2026.12.12.2 (control, Verdana, pitch 23 px
at `tadr` 24); `tadr` at size 16 was pixel-identical with a 16 px pitch.

**Non-ASCII chat cannot be typed.** Five lines of cp1252 letters
(€ Š š Ž ž Œ œ Ÿ / á é í ó ú ã õ ç / their capitals / Î Ï î ï ß Ø ø Å / ê ô â ü ñ ¿ ¡ « »),
spaces between letters, then one ASCII line, were typed as WM_CHAR under
`tadr` 24, crisp mode and the native font. In all three runs the chat ring
(TA+0x12EF, 30 x 0x48 B) afterwards held only the ASCII line, and nothing was
drawn for the other five. TotalA.exe's text input refuses every character
outside 0x20..0x7F (0x4AB942: `cmp ebx,20h / jl`, `cmp ebx,7Fh / jg`; bytes
checked in the test install's TotalA.exe). Why the leftover spaces were not
sent as a line was not checked. So no keyboard input reaches either this font
or Verdana with such a byte, except through TADR's `UnicodeSupport` IME path
(double-byte code pages, off unless set in the ini). How ChatFont draws bytes
0x80..0xFF is covered offline only.

**Not tested in game:** non-ASCII text reaching chat by another way (player
names, other code pages), multiplayer, scrollback, sizes 15 and 48, frame time,
Wine.
