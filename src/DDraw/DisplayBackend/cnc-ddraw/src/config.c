#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fps_limiter.h"
#include "config.h"
#include "dd.h"
#include "dllmain.h"
#include "render_d3d9.h"
#include "../../OwnedSettings.h"

CNCDDRAWCONFIG g_config =
    { .window_rect = {.left = -32000, .top = -32000, .right = 0, .bottom = 0 }, .window_state = -1, .upscaled_state = -1 };

void cfg_load()
{
    /* Embedded display builds do not read or create ddraw.ini.
       Populate process/dll paths only and apply TA-safe defaults;
       TDrawDisplaySettingsInitialize overlays [TDrawDisplay] from totala.ini. */
    if (GetModuleFileNameA(NULL, g_config.game_path, sizeof(g_config.game_path) - 1) > 0)
        _splitpath(g_config.game_path, NULL, NULL, g_config.process_file_name, g_config.process_file_ext);
    if (GetModuleFileNameA(g_ddraw_module, g_config.dll_path, sizeof(g_config.dll_path) - 1) > 0)
        _splitpath(g_config.dll_path, NULL, NULL, g_config.dll_file_name, g_config.dll_file_ext);
    g_config.window_rect.left = -32000;
    g_config.window_rect.top = -32000;
    g_config.window_rect.right = 0;
    g_config.window_rect.bottom = 0;
    g_config.fullscreen = TRUE;
    g_config.windowed = TRUE;
    g_config.maintas = FALSE;
    g_config.aspect_ratio[0] = 0;
    g_config.boxing = FALSE;
    g_config.maxfps = -1;
    g_config.vsync = FALSE;
    g_config.adjmouse = FALSE;
    g_config.shader[0] = 0;
    strncpy(g_config.renderer, "opengl", sizeof(g_config.renderer) - 1);
    g_config.devmode = FALSE;
    g_config.border = TRUE;
    g_config.save_settings = 0;
    g_config.resizable = TRUE;
    g_config.d3d9_filter = FILTER_CUBIC;
    g_config.anti_aliased_fonts_min_size = 13;
    g_config.min_font_size = 0;
    g_config.center_window = CENTER_WINDOW_AUTO;
    g_config.inject_resolution[0] = 0;
    g_config.vhack = FALSE;
    strncpy(g_config.screenshot_dir, ".\\Screenshots\\", sizeof(g_config.screenshot_dir) - 1);
    g_config.toggle_borderless = TRUE;
    g_config.toggle_upscaled = FALSE;
    g_config.noactivateapp = FALSE;
    g_config.maxgameticks = -1;
    g_config.limiter_type = LIMIT_AUTO;
    g_config.minfps = 0;
    g_config.nonexclusive = FALSE;
    g_config.singlecpu = FALSE;
    g_config.resolutions = RESLIST_NORMAL;
    g_config.fixchilds = FIX_CHILDS_DETECT_PAINT;
    g_config.hook_peekmessage = FALSE;
    g_config.guard_lines = 200;
    g_config.max_resolutions = 32;
    g_config.lock_surfaces = TRUE;
    g_config.hook = 4;
    GameHandlesClose = TRUE;
    g_config.hotkeys.toggle_fullscreen = VK_RETURN;
    g_config.hotkeys.toggle_fullscreen2 = 0;
    g_config.hotkeys.toggle_maximize = VK_NEXT;
    g_config.hotkeys.toggle_maximize2 = 0;
    g_config.hotkeys.unlock_cursor1 = VK_TAB;
    g_config.hotkeys.unlock_cursor2 = VK_RCONTROL;
    g_config.hotkeys.screenshot = 0;
}

void cfg_save()
{
    TDrawDisplaySaveWindowPosition();
}
