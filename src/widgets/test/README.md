# Tests of the widget host

`host_test.py` runs the widget host (`host.c`) without the game and needs no game files:

```
python3 src/widgets/test/host_test.py
```

It takes about five seconds. On Linux it needs msvc-wine and a build made with tadr-drive's `build-linux.sh`, which
also makes LuaJIT's library; on Windows, a prompt with the x86 compiler and `src/3rdparty/luajit/build.bat` run once.

| Folder | What its widgets check |
|---|---|
| `widgets` | each deliberate fault (an endless loop, too much memory, a syntax error) stops its own widget only, for the reason expected |
| `panel`, `panel/images` | every drawing function, by the colours of single pixels |
| `scale` | the same at other sizes of the HUD |
| `art` | TA's own pictures and fonts, whole and damaged; the files are made by the test |

It also compares `docs/lua-widgets.md` with the functions `host.c` offers, and what `draw.c` reports to a renderer
(`WgSurface.touch`) with the pixels it changed: every one of them, before it is changed, and few others.

`ingame/renderer_test.py` plays four games with the hardware renderer, by Vulkan and by OpenGL, and looks at the screen:
`python3 src/DDraw/test/tests.py run lua-widgets-game --game <a ProTA game folder>`.
