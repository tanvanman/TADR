#!/usr/bin/env python3
"""Exercise the production megamap compositor's surface-lock ownership."""

from pathlib import Path
import os
import shlex
import subprocess
import tempfile

DDRAW = Path(__file__).resolve().parent.parent
source = (DDRAW / "MegamapTAStuff.cpp").read_text()
start = source.index("void MegamapTAStuff::BlitTAGameStuff(")
end = source.index("\nvoid MegamapTAStuff::InitSurface", start)
production = source[start:end]
surface_source = (DDRAW / "iddrawsurface.cpp").read_text()
start = surface_source.index("HRESULT __stdcall IDDrawSurface::Lock(")
end = surface_source.index("\nHRESULT __stdcall IDDrawSurface::ReleaseDC", start)
production_lock = surface_source[start:end]

STUBS = r'''
#include <algorithm>
#include <array>
#include <cassert>
#include <functional>
#include <iostream>
#include <vector>
#include "AlliedCursorDraw.h"
using BOOL = int;
using DWORD = unsigned;
using HRESULT = int;
using LPRECT = void*;
using LPVOID = void*;
using HANDLE = void*;
#define __stdcall
#define PROFILE_SCOPE(name)
constexpr int DD_OK = 0, TAInGame = 3;
constexpr DWORD DDLOCK_SURFACEMEMORYPTR = 2, DDLOCK_WAIT = 1;
struct TAdynmemStruct {} world, otherWorld;
TAdynmemStruct* activeWorld = &world;
TAdynmemStruct** TAmainStruct_PtrPtr = &activeWorld;
struct Shared { int TAProgress = TAInGame; } shared;
Shared* DataShare = &shared;
std::array<AlliedCursorView, 10> visibleCursors = {};
int snapshots = 0;
std::vector<int> operations;
namespace AlliedCursors {
    std::array<AlliedCursorView, 10> Snapshot(TAdynmemStruct* ta) {
        assert(ta == activeWorld); ++snapshots; return visibleCursors;
    }
}
namespace AlliedCursorDraw {
    void Draw(char* pixels, int, int, int, const TAdynmemStruct& ta,
        const std::array<AlliedCursorView, 10>& cursors, Pass pass) {
        assert(&ta == activeWorld && pass == Pass::Megamap && cursors[1].visible);
        assert(pixels != nullptr); operations.push_back(3);
    }
}
struct DDSURFACEDESC {
    struct Format { unsigned dwRGBBitCount = 8; } ddpfPixelFormat;
    void* lpSurface = nullptr;
    int dwWidth = 64, dwHeight = 48, lPitch = 80;
};
using LPDDSURFACEDESC = DDSURFACEDESC*;
#define DDRAW_INIT_STRUCT(value) value = DDSURFACEDESC()
struct Surface {
    int locks = 0, unlocks = 0, restores = 0;
    DWORD flags = 0;
    bool busy = false, lost = false;
    unsigned bitCount = 8;
    char pixels[80 * 48] = {};
    std::function<void()> onLock;
    int IsLost() { return lost ? -1 : DD_OK; }
    void Restore() { ++restores; lost = false; }
    int Lock(void*, DDSURFACEDESC* desc, DWORD requested, void*) {
        ++locks; flags = requested;
        if (busy && !(requested & DDLOCK_WAIT)) return -1;
        desc->lpSurface = pixels; desc->ddpfPixelFormat.dwRGBBitCount = bitCount;
        if (onLock) onLock();
        return DD_OK;
    }
    void Unlock(void*) { ++unlocks; operations.push_back(4); }
};
using LPDIRECTDRAWSURFACE = Surface*;
struct IDDrawSurface {
    bool lpBackLockOn = false;
    LPDIRECTDRAWSURFACE lpBack;
    void* SurfaceMemory = nullptr;
    DWORD LockedPixelBitCount = 0;
    int lPitch = 0, dwWidth = 0, dwHeight = 0;
    HRESULT Lock(LPRECT, LPDDSURFACEDESC, DWORD, HANDLE);
};
struct MegamapTAStuff {
    void BlitTAGameStuff(LPDIRECTDRAWSURFACE, BOOL, BOOL);
    void LockBlit_TA(void*, int, int, int) { operations.push_back(1); }
    void LockBlit_MEGA(void*, int, int, int) { operations.push_back(2); }
};
void Reset() {
    visibleCursors = {}; snapshots = 0; operations.clear();
    activeWorld = &world; shared.TAProgress = TAInGame; DataShare = &shared;
}
'''

TESTS = r'''
int main() {
    Surface native;
    IDDrawSurface wrapper; wrapper.lpBack = &native;
    DDSURFACEDESC desc;
    assert(wrapper.Lock(nullptr, &desc, 0, nullptr) == DD_OK);
    assert(wrapper.LockedPixelBitCount == 8 && wrapper.SurfaceMemory == native.pixels);
    native.bitCount = 32;
    assert(wrapper.Lock(nullptr, &desc, 0, nullptr) == DD_OK);
    assert(wrapper.LockedPixelBitCount == 32);
    native.busy = true;
    assert(wrapper.Lock(nullptr, &desc, 0, nullptr) != DD_OK);
    assert(wrapper.LockedPixelBitCount == 0 && wrapper.SurfaceMemory == nullptr);
    MegamapTAStuff compositor;
    Reset();
    Surface empty;
    compositor.BlitTAGameStuff(&empty, false, false);
    assert(empty.locks == 0 && empty.unlocks == 0);
    for (int native = 1; native < 4; ++native) {
        Reset(); Surface surface;
        compositor.BlitTAGameStuff(&surface, native & 1, native & 2);
        assert(surface.locks == 1 && surface.unlocks == 1);
        assert(surface.flags == (DDLOCK_SURFACEMEMORYPTR | DDLOCK_WAIT));
        std::vector<int> expected;
        if (native & 1) expected.push_back(1);
        if (native & 2) expected.push_back(2);
        expected.push_back(4); assert(operations == expected);
    }
    Reset(); visibleCursors[1].visible = true;
    Surface composed;
    compositor.BlitTAGameStuff(&composed, true, true);
    assert(composed.locks == 1 && composed.unlocks == 1);
#if ALLIED_CURSORS_ENABLE
    assert((operations == std::vector<int>{1, 2, 3, 4}));
    // A cursor-only pass must never wait on a busy rendering surface.
    Reset(); visibleCursors[1].visible = true; Surface cosmetic;
    compositor.BlitTAGameStuff(&cosmetic, false, false);
    assert(cosmetic.locks == 1 && cosmetic.unlocks == 1);
    assert(cosmetic.flags == DDLOCK_SURFACEMEMORYPTR);
    assert((operations == std::vector<int>{3, 4}));
    Reset(); visibleCursors[1].visible = true; Surface busy; busy.busy = true;
    compositor.BlitTAGameStuff(&busy, false, false);
    assert(busy.locks == 1 && busy.unlocks == 0 && operations.empty());
    assert(busy.flags == DDLOCK_SURFACEMEMORYPTR);
    // A hidden/revoked cursor cannot survive a surface wait as a stale snapshot.
    for (int native = 0; native < 2; ++native) {
        Reset(); visibleCursors[1].visible = true; Surface hidden;
        hidden.onLock = [] { visibleCursors[1].visible = false; };
        compositor.BlitTAGameStuff(&hidden, false, native);
        assert(hidden.locks == 1 && hidden.unlocks == 1);
        assert(std::find(operations.begin(), operations.end(), 3) == operations.end());
    }
    // Recheck the world after a native lock that can yield into the menu.
    Reset(); visibleCursors[1].visible = true; Surface menu;
    menu.onLock = [] { shared.TAProgress = 0; };
    compositor.BlitTAGameStuff(&menu, false, true);
    assert((operations == std::vector<int>{2, 4}));
    Reset(); visibleCursors[1].visible = true; Surface changed;
    changed.onLock = [] { activeWorld = &otherWorld; };
    compositor.BlitTAGameStuff(&changed, true, false);
    assert((operations == std::vector<int>{1, 4}));
    Reset(); visibleCursors[1].visible = true; Surface rgb; rgb.bitCount = 32;
    compositor.BlitTAGameStuff(&rgb, true, false);
    assert((operations == std::vector<int>{1, 4}));
    Reset(); visibleCursors[1].visible = true; shared.TAProgress = 0; Surface noGame;
    compositor.BlitTAGameStuff(&noGame, false, false);
    assert(noGame.locks == 0 && snapshots == 0);
#else
    assert((operations == std::vector<int>{1, 2, 4}));
    assert(snapshots == 0);
    Reset(); visibleCursors[1].visible = true; Surface disabled;
    compositor.BlitTAGameStuff(&disabled, false, false);
    assert(disabled.locks == 0 && snapshots == 0);
#endif
    std::cout << "Production cursor compositor lock/layering checks passed\n";
}
'''

with tempfile.TemporaryDirectory(prefix="allied-cursor-render-pass-") as directory:
    directory = Path(directory)
    cpp = directory / "render_pass_test.cpp"
    cpp.write_text(STUBS + "\n" + production_lock + "\n" + production + "\n" + TESTS)
    for enabled in [0, 1]:
        output = directory / f"render-pass-{enabled}"
        command = shlex.split(os.environ.get("CXX", "g++")) + [
            "-std=c++14", "-Wall", "-Wextra", "-Werror", "-pedantic",
            "-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-g",
            f"-DALLIED_CURSORS_ENABLE={enabled}", "-DUSEMEGAMAP=1",
            "-DTA_HOOK_ENABLE=0",
            "-I", str(DDRAW), str(cpp), "-o", str(output)]
        subprocess.run(command, check=True)
        subprocess.run([str(output)], check=True,
                       env=dict(os.environ, ASAN_OPTIONS="detect_leaks=0"))
