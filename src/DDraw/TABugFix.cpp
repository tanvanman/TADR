#include "config.h"

#include "Dialog.h"
#include "iddraw.h"
#include "iddrawsurface.h"
#include "HexDump.h"
#include "TPacket.h"

#include "hook/etc.h"
#include "hook/hook.h"

#include "tamem.h"
#include "tafunctions.h"
#include "TAbugfix.h"
#include "TenPlayerReplay.h"
#include "Gaf.h"
#include "TAConfig.h"
#include "LimitCrack.h"
#include "IncreaseCompositeSize.h"
#include "CameraBounds.h"
#include "SmallMapViewport.h"
#if LUA_WIDGETS_ENABLE
#include "FloatingHud.h"
#endif
#if HARDWARE_RENDERER_ENABLE
#include "HardwareFrameBridge.h"
#endif
#if MEX_UPGRADE_ENABLE
#include "MexUpgrade.h"
#include <intrin.h>
#if CONSTRUCTION_KICKOUT_ENABLE
#include "ConstructionKickout.h"
#endif
#endif

#include "ddraw.h"
#include "ExtraWeapons.h"
#include "Profiler.h"

#include <chrono>
#include <csignal>
#include <cstring>
#include <random>
#include <sstream>
#include <stdlib.h>
#include <tlhelp32.h>

TABugFixing * FixTABug;

namespace
{
    static_assert(offsetof(TAdynmemStruct, MapSizeX)==0x1422B && offsetof(TAdynmemStruct, MapSizeY)==0x1422F, "Camera map extents");
    static_assert(offsetof(TAdynmemStruct, EyeBallMapXPos)==0x1431F && offsetof(TAdynmemStruct, MapXScrollingTo)==0x14327, "Camera coordinates");
    static_assert(offsetof(TAdynmemStruct, GameScreenWidth)==0x37E37 && offsetof(TAdynmemStruct, GameScreenHeight)==0x37E3B, "Camera viewport spans");
    static_assert(offsetof(TAdynmemStruct, BuildSpotState)==0x2CC6 && offsetof(TAdynmemStruct, TILE_SET)==0x14283, "Small-map input and tile bank");
    static_assert(offsetof(OFFSCREEN, lpSurface)==0x0C && offsetof(OFFSCREEN, ScreenRect)==0x1C, "Indexed framebuffer ABI");
    BYTE CameraBoundsCode[sizeof(CameraBounds::Sites) / sizeof(CameraBounds::Sites[0])][32];
    BYTE SmallMapPhaseCode[32];
    const BYTE SmallMapPhaseExpected[] = {0x8B,0x0D,0xE8,0x1D,0x51,0x00};
    bool SmallMapHooksInstalled = false;

#if LUA_WIDGETS_ENABLE
    // The same treatment serves a map smaller than the view and a camera scrolled past an edge.
    bool HasSmallMap(const TAdynmemStruct* ta)
    {
        if (!ta || ta->MapSizeX <= 0 || ta->MapSizeY <= 0) return false;
        const int width = static_cast<int>(ta->GameScreenWidth), height = static_cast<int>(ta->GameScreenHeight);
        return SmallMapViewport::Small(ta->MapSizeX, ta->MapSizeY, width, height)
            || ta->EyeBallMapXPos < 0 || ta->EyeBallMapYPos < 0
            || ta->EyeBallMapXPos + width > ta->MapSizeX || ta->EyeBallMapYPos + height > ta->MapSizeY;
    }
#else
    bool HasSmallMap(const TAdynmemStruct* ta)
    {
        return ta && SmallMapViewport::Small(ta->MapSizeX, ta->MapSizeY,
            static_cast<int>(ta->GameScreenWidth), static_cast<int>(ta->GameScreenHeight));
    }
#endif

    void __stdcall ClampCurrentCamera()
    {
        TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
        CameraBounds::ClampPair(ta->EyeBallMapXPos, ta->EyeBallMapYPos, ta->MapSizeX, ta->MapSizeY,
#if LUA_WIDGETS_ENABLE
            ta->GameScreenWidth, ta->GameScreenHeight, FloatingHud::CameraMargins());
#else
            ta->GameScreenWidth, ta->GameScreenHeight);
#endif
    }
    void __stdcall ClampDesiredCamera()
    {
        TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
        CameraBounds::ClampPair(ta->MapXScrollingTo, ta->MapYScrollingTo, ta->MapSizeX, ta->MapSizeY,
#if LUA_WIDGETS_ENABLE
            ta->GameScreenWidth, ta->GameScreenHeight, FloatingHud::CameraMargins());
#else
            ta->GameScreenWidth, ta->GameScreenHeight);
#endif
    }

    // Reset/save/mode transitions can leave a zero destination on a centred
    // axis. Normalize both positions before the glide compares them, so an
    // idle camera does not try to approach zero again on every simulation tick.
    void __stdcall NormalizeSmallMapState()
    {
        TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
        if (!HasSmallMap(ta)) return;
        const int oldX=ta->EyeBallMapXPos, oldY=ta->EyeBallMapYPos;
        ClampCurrentCamera();
        ClampDesiredCamera();
        if(oldX!=ta->EyeBallMapXPos || oldY!=ta->EyeBallMapYPos)
        {
            *reinterpret_cast<BYTE*>(reinterpret_cast<BYTE*>(ta)+0x142F1) |= 2;
            ta->LosType &= ~8u;
        }
    }

    SmallMapViewport::Rect WorldView(const TAdynmemStruct* ta)
    {
        const RECT& r = ta->GameSreen_Rect;
        return {r.left, r.top, r.right + 1, r.bottom + 1};
    }
    SmallMapViewport::Surface PixelSurface(OFFSCREEN* surface)
    {
        const RECT& r = surface->ScreenRect;
        return {static_cast<BYTE*>(surface->lpSurface), surface->Width, surface->Height,
            surface->lPitch, {r.left, r.top, r.right + 1, r.bottom + 1}};
    }

    // Small-map terrain fix by TAG_Venom. Clip source rows/columns before
    // reading tile IDs: clipping only the destination allowed horizontal wrap.
    void __stdcall DrawSmallMapTerrain(OFFSCREEN* surface)
    {
        TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
        if (!HasSmallMap(ta))
        {
            reinterpret_cast<void (__stdcall*)(OFFSCREEN*)>(0x00483FA0u)(surface);
            return;
        }
        const DWORD* bank = reinterpret_cast<const DWORD*>(ta->TILE_SET);
        const WORD* ids = *reinterpret_cast<const WORD* const*>(reinterpret_cast<const BYTE*>(ta) + 0x1428B);
        SmallMapViewport::Terrain terrain = {ids, bank ? reinterpret_cast<const BYTE*>(bank[1]) : NULL,
            ta->FeatureMapSizeX / 2, ta->FeatureMapSizeY / 2, bank ? bank[0] : 0,
            ta->MapSizeX, ta->MapSizeY};
        SmallMapViewport::DrawTerrain(PixelSurface(surface), WorldView(ta),
            ta->EyeBallMapXPos, ta->EyeBallMapYPos, terrain);
    }

    // This call is after world/fog/selection drawing and before HUD drawing.
    // Mask only unused world margins, never the sidebar, minimap or resource UI.
    void __stdcall DrawStripWithSmallMapMargins(OFFSCREEN* surface)
    {
        const TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
        if (HasSmallMap(ta))
        {
            const SmallMapViewport::Surface s = PixelSurface(surface);
            const SmallMapViewport::Rect view = WorldView(ta);
            SmallMapViewport::ClearMargins(s, view,
                ta->EyeBallMapXPos, ta->EyeBallMapYPos, ta->MapSizeX, ta->MapSizeY);
#if HARDWARE_RENDERER_ENABLE
            if (SmallMapViewport::Valid(s))
            {
                const SmallMapViewport::Rect clip = SmallMapViewport::Clip(s, view);
                if (!SmallMapViewport::Empty(clip))
                {
                    const int leftX = SmallMapViewport::Bounded(static_cast<std::int64_t>(view.left) - ta->EyeBallMapXPos, clip.left, clip.right);
                    const int rightX = SmallMapViewport::Bounded(static_cast<std::int64_t>(view.left) - ta->EyeBallMapXPos + ta->MapSizeX, leftX, clip.right);
                    const int topY = SmallMapViewport::Bounded(static_cast<std::int64_t>(view.top) - ta->EyeBallMapYPos, clip.top, clip.bottom);
                    const int botY = SmallMapViewport::Bounded(static_cast<std::int64_t>(view.top) - ta->EyeBallMapYPos + ta->MapSizeY, topY, clip.bottom);
                    if (topY > clip.top)
                    {
                        RECT r = { clip.left, clip.top, clip.right, topY };
                        HardwareFrameBridge::ObserveWrite(surface->lpSurface, surface->lPitch, r);
                    }
                    if (clip.bottom > botY)
                    {
                        RECT r = { clip.left, botY, clip.right, clip.bottom };
                        HardwareFrameBridge::ObserveWrite(surface->lpSurface, surface->lPitch, r);
                    }
                    if (botY > topY && leftX > clip.left)
                    {
                        RECT r = { clip.left, topY, leftX, botY };
                        HardwareFrameBridge::ObserveWrite(surface->lpSurface, surface->lPitch, r);
                    }
                    if (botY > topY && clip.right > rightX)
                    {
                        RECT r = { rightX, topY, clip.right, botY };
                        HardwareFrameBridge::ObserveWrite(surface->lpSurface, surface->lPitch, r);
                    }
                }
            }
#endif
        }
        reinterpret_cast<void (__stdcall*)(OFFSCREEN*)>(0x004689C0u)(surface);
    }

    void __stdcall BuildSmallMapFogCache()
    {
        reinterpret_cast<void (__stdcall*)()>(0x004843C0u)();
        const TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
        if (!HasSmallMap(ta)) return;
        // Stock extends missing corners at the screen borders. A centred map
        // needs that same extension at its actual grid borders inside the view.
        const int* cache = *reinterpret_cast<const int* const*>(reinterpret_cast<const BYTE*>(ta)+0x1421F);
        if (cache)
            SmallMapViewport::ExtendFogEdges(reinterpret_cast<BYTE*>(cache[0]),cache[1],cache[2],cache[3],
                ta->EyeBallMapXPos,ta->EyeBallMapYPos,ta->FeatureMapSizeX/2,ta->FeatureMapSizeY/2);
    }

    void __stdcall UpdateSmallMapMinimap(int* rect)
    {
        const TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
        if (!HasSmallMap(ta))
        {
            reinterpret_cast<void (__stdcall*)(int*)>(0x00466B70u)(rect);
            return;
        }
        const BYTE* state = reinterpret_cast<const BYTE*>(ta);
        SmallMapViewport::MinimapAxis(rect[0],rect[2],*reinterpret_cast<const short*>(state+0x142E7),
            ta->RadarPicSizeX,ta->EyeBallMapXPos,ta->GameScreenWidth,ta->MapSizeX);
        SmallMapViewport::MinimapAxis(rect[1],rect[3],*reinterpret_cast<const short*>(state+0x142E9),
            ta->RadarPicSizeY,ta->EyeBallMapYPos,ta->GameScreenHeight,ta->MapSizeY);
    }

    void __stdcall ProjectSmallMapPointer(int x, int y, void* position)
    {
        TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
        if (HasSmallMap(ta))
            ta->BuildSpotState = SmallMapViewport::PointerFlags(ta->BuildSpotState,
                x, y, ta->MapSizeX, ta->MapSizeY);
        reinterpret_cast<void (__stdcall*)(int, int, void*)>(0x00484B50u)(x, y, position);
    }

    int __stdcall SmallMapBuildPreviewContains(const RECT* rect, int x, int y)
    {
        const TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
        if (!HasSmallMap(ta))
            return reinterpret_cast<int (__stdcall*)(const RECT*,int,int)>(0x004B6720u)(rect,x,y);
        return SmallMapViewport::ContainsScreen(WorldView(ta),ta->EyeBallMapXPos,ta->EyeBallMapYPos,
            ta->MapSizeX,ta->MapSizeY,x,y) ? 1 : 0;
    }

    // Preserve the original ECX receiver/flag word and four-byte stack cleanup.
    // Margin clicks must not turn the clamped height-resolver point into orders.
    void __fastcall DispatchSmallMapCommand(void* context, void*, int* message)
    {
        TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
        if (HasSmallMap(ta) && (ta->BuildSpotState & 3) == 0) return;
        reinterpret_cast<void (__thiscall*)(void*, int*)>(0x00498F70u)(context, message);
    }

    // The map debug overlay 0x418310 (the Contour command, and the debug views of main+0x14280) limits
    // only the last cells it reads: past the map's top or left edge it read before the feature grid.
    // In place of `lea ecx,[ecx+eax+1]; dec edx` at 0x4183B4, with the view's first column in EAX and
    // first row in EDI: the last column as before, then the first cells no lower than 0. Each cell's
    // place on the screen is worked out from its number, so the lines stay where they belong.
    __declspec(naked) void StartOverlayOnMap()
    {
        __asm
        {
            lea  ecx, [ecx+eax+1]
            dec  edx
            test eax, eax
            jns  row
            xor  eax, eax
        row:
            test edi, edi
            jns  done
            xor  edi, edi
        done:
            ret
        }
    }

#if MEX_UPGRADE_ENABLE


    int __stdcall ProbePreparedExtractorBuild(UnitDefStruct* definition, unsigned packed,
        int ignoredSlot, PlayerStruct* owner)
    {
        bool valid = false;
        if (MexUpgrade::ProbePreparedBuild(*TAmainStruct_PtrPtr, definition,
            packed, ignoredSlot, owner, valid))
        {
#if CONSTRUCTION_KICKOUT_ENABLE
            ConstructionKickout::ResetBuildSquareColor();
#endif
            return valid ? 1 : 0;
        }
        return reinterpret_cast<int (__stdcall*)(UnitDefStruct*, unsigned, int, PlayerStruct*)>(
            0x0047D2E0u)(definition, packed, ignoredSlot, owner);
    }

    void __stdcall DispatchPreparedExtractorBuild(const void* message)
    {
        if (!message) return;
        // Row/click-snap callers supply only three DWORDs. Only the keys at
        // +8 are shared with MOUSEEVENT; its message field need not exist.
        static_assert(offsetof(MOUSEEVENT, fwKeys) == 8, "Native build keys ABI");
        unsigned keys = 0;
        std::memcpy(&keys, static_cast<const BYTE*>(message) + 8, sizeof(keys));
        bool applied = false;
        if (MexUpgrade::TryPreparedBuild(*TAmainStruct_PtrPtr, keys, &applied))
        {
            if (!applied)
            {
                // Only the guarded _TAMapClick call owns this continuation.
                // A site can become blocked after its last valid preview;
                // skip the success sound/mode reset and allow repositioning.
                DWORD* caller = static_cast<DWORD*>(_AddressOfReturnAddress());
                if (*caller == 0x00498F9Du) *caller = 0x004990F6u;
            }
            return;
        }
        reinterpret_cast<void (__stdcall*)(const void*)>(0x00419670u)(message);
    }
#endif

    struct SmallMapCall
    {
        DWORD address;
        BYTE expected[5];
        void* replacement;
        BYTE patch[5];
    };
    SmallMapCall SmallMapCalls[] = {
        // The clamp at 0041C3C6 always resumes at 0041C43C; its other
        // minimap CALL at 0041C426 is bypassed and must remain untouched.
        {0x0041C442u, {0xE8,0x29,0xA7,0x04,0x00}, reinterpret_cast<void*>(&UpdateSmallMapMinimap)},
        {0x00468DB0u, {0xE8,0xEB,0xB1,0x01,0x00}, reinterpret_cast<void*>(&DrawSmallMapTerrain)},
        {0x004183B4u, {0x8D,0x4C,0x01,0x01,0x4A}, reinterpret_cast<void*>(&StartOverlayOnMap)},
        {0x004848FAu, {0xE8,0xC1,0xFA,0xFF,0xFF}, reinterpret_cast<void*>(&BuildSmallMapFogCache)},
        {0x00469F9Fu, {0xE8,0x1C,0xEA,0xFF,0xFF}, reinterpret_cast<void*>(&DrawStripWithSmallMapMargins)},
        {0x00469DF6u, {0xE8,0x25,0xC9,0x04,0x00}, reinterpret_cast<void*>(&SmallMapBuildPreviewContains)},
        {0x00498EF9u, {0xE8,0x52,0xBC,0xFE,0xFF}, reinterpret_cast<void*>(&ProjectSmallMapPointer)},
        {0x004995B3u, {0xE8,0xB8,0xF9,0xFF,0xFF}, reinterpret_cast<void*>(&DispatchSmallMapCommand)}
    };
#if MEX_UPGRADE_ENABLE

    SmallMapCall MexPreparedPreview = {
        0x004198C6u, {0xE8,0x15,0x3A,0x06,0x00}, reinterpret_cast<void*>(&ProbePreparedExtractorBuild)
    };
    SmallMapCall MexPreparedCommand = {
        0x00498F98u, {0xE8,0xD3,0x06,0xF8,0xFF}, reinterpret_cast<void*>(&DispatchPreparedExtractorBuild)
    };
    // Refusal resumes at _TAMapClick's existing stack-cleanup epilogue.
    // Validate both ends before installing either prepared-build hook.
    const BYTE MexPreparedSuccessBytes[] = {0x6A,0x00,0x68,0x60,0x96,0x50,0x00};
    const BYTE MexPreparedExitBytes[] = {0x5E,0x59,0xC2,0x04,0x00};
#endif
    // Spacebar status-bar 24.85-day uptime fix by TAG_Venom.
    // DrawPopupButtomDialog (0x4689C0) compares its static next-poll tick
    // [0x51E544] (initialized to 0) against GetTickCount() (thunk 0x4B6560)
    // via signed CMP/JGE at 0x4689DA..0x4689E5. When system uptime is
    // 24.85..49.71 days (common with Windows Fast Startup), GetTickCount() is
    // negative as int32_t, so (int32_t)0 >= (int32_t)now is always true and
    // Spacebar never opens the bottom strip.
    // Replace CMP [0x51E544],EAX / JGE with wrap-safe SUB EAX,[0x51E544] / JS
    // and seed [0x51E544] to the current tick. Stock skips while next >= now;
    // JS skips only while (int32_t)(now - next) < 0, so the deadline tick
    // (now == next) now also polls (15 ms minimum interval instead of >15 ms).
    // EAX is dead on every outgoing path (0x4689E6 calls 0x4B6560; 0x468AC0
    // loads 0x511DE8; 0x468CD6 returns void to 0x469FA4 which loads 0x511DE8).
    const DWORD SpacebarTimerCheckAddr = 0x004689D5u;
    const DWORD SpacebarTimerPatchAddr = 0x004689DAu;
    const DWORD SpacebarTimerTickAddr  = 0x0051E544u;
    const DWORD SpacebarTimerClockAddr = 0x004B6560u;
    const BYTE SpacebarTimerExpected[] = {
        0xE8, 0x86, 0xDB, 0x04, 0x00,                   // call 0x4B6560 (GetTickCount)
        0x39, 0x05, 0x44, 0xE5, 0x51, 0x00,             // cmp  [0x51E544], eax
        0x0F, 0x8D, 0xD2, 0x00, 0x00, 0x00,             // jge  0x468AB8
        0xE8, 0x75, 0xDB, 0x04, 0x00,                   // call 0x4B6560 (GetTickCount)
        0x83, 0xC0, 0x0F,                               // add  eax, 0x0F
        0x6A, 0x20,                                     // push VK_SPACE
        0xA3, 0x44, 0xE5, 0x51, 0x00                    // mov  [0x51E544], eax
    };
    BYTE SpacebarTimerPatch[] = {
        0x2B, 0x05, 0x44, 0xE5, 0x51, 0x00,             // sub  eax, [0x51E544]
        0x0F, 0x88, 0xD2, 0x00, 0x00, 0x00              // js   0x468AB8 (skip while now - next < 0)
    };

    // Map-selection preview fix by TAG_Venom.
    const DWORD MapPreviewCopyCallAddr = 0x004666C0u;
    // PUSH 0, PUSH 0, LEA EDX,[ESP+68], PUSH EDI, PUSH EDX, CALL DrawFrame.
    const BYTE MapPreviewCopyContext[] = {
        0x6A, 0x00, 0x6A, 0x00, 0x8D, 0x54, 0x24, 0x68, 0x57, 0x52,
        0xE8, 0xCB, 0x18, 0x05, 0x00
    };
    BYTE MapPreviewCopyCallPatch[5];

    static_assert(sizeof(GAFFrame) == 0x18, "Retail frame ABI");
    static_assert(offsetof(GAFFrame, Background) == 0x08, "Retail color key ABI");
    static_assert(offsetof(GAFFrame, PtrFrameBits) == 0x10, "Retail pixels ABI");
    static_assert(sizeof(OFFSCREEN) == 0x30, "Retail surface ABI");

    // This CALL alone is intercepted. The stock allocator leaves frame+08
    // uninitialized; DrawFrame uses it as a color key, leaving matching pixels
    // in the temporary image untouched. Preserve every index before stock scaling.
    void __stdcall CopyMapPreviewFrame(OFFSCREEN* destination, GAFFrame* source,
        int x, int y)
    {
        typedef void (__stdcall *DrawFrameFn)(OFFSCREEN*, GAFFrame*, int, int);
        const DrawFrameFn original = reinterpret_cast<DrawFrameFn>(0x004B7F90u);
        const bool expected = destination && source && destination->lpSurface &&
            source->PtrFrameBits && x == 0 && y == 0 && source->xPosition == 0 &&
            source->yPosition == 0 && source->Compressed == 0 && source->FramePointers == 0 &&
            source->Width > 0 && source->Height > 0 &&
            destination->Width == source->Width && destination->Height == source->Height &&
            destination->lPitch >= source->Width &&
            destination->ScreenRect.left == 0 && destination->ScreenRect.top == 0 &&
            destination->ScreenRect.right == source->Width - 1 &&
            destination->ScreenRect.bottom == source->Height - 1;
        if (!expected)
        {
            original(destination, source, x, y);
            return;
        }

        BYTE* output = static_cast<BYTE*>(destination->lpSurface);
        for (int row = 0; row < source->Height; ++row)
            std::memcpy(output + static_cast<size_t>(row) * destination->lPitch,
                source->PtrFrameBits + static_cast<size_t>(row) * source->Width,
                source->Width);
    }

	const DWORD AntiNukeTargetSearchAddr = 0x0049D120u;
	const BYTE AntiNukeTargetSearchExpected[5] = { 0x8B, 0x44, 0x24, 0x08, 0x53 };
	BYTE AntiNukeTargetSearchPatch[5];
	const DWORD AntiNukeMinimapCoverageAdjustAddr = 0x004670C4u;
	const BYTE AntiNukeMinimapCoverageAdjustExpected[6] = { 0x81, 0xE9, 0x00, 0x02, 0x00, 0x00 };
	BYTE AntiNukeMinimapCoverageAdjustPatch[6] = { 0x90, 0x90, 0x90, 0x90, 0x90, 0x90 };

#if AI_COMMANDER_KEEPS_ORDERS_ENABLE
	// Skips ReactToAttack's DeleteOrders on a hit local-AI commander, which stalls the AI.
	// Only the AI's host runs that block, so it cannot desync. The 3.9.02 exe ships this patch.
	const DWORD AiCommanderKeepsOrdersCheckAddr = 0x00406FAEu;
	const BYTE AiCommanderKeepsOrdersExpected[11] = {
		0x8B, 0x88, 0x45, 0x02, 0x00, 0x00,  // mov ecx,[eax+245h]
		0xF6, 0xC5, 0x10,                    // test ch,10h
		0x74, 0x3D                           // je 0x00406FF6
	};
	const DWORD AiCommanderKeepsOrdersPatchAddr = 0x00406FB4u;
	BYTE AiCommanderKeepsOrdersPatch[2] = { 0xEB, 0x40 };  // jmp 0x00406FF6
#endif

	// Mirror TA's target search at 0x0049D120, replacing only its independent
	// X/Y bounds with a circular horizontal-distance check.
	ProjectileStruct* __stdcall FindAntiNukeTargetCircular(UnitStruct* unit, unsigned int weaponIndex)
	{
		weaponIndex &= 0xFFu;
		if (!unit)
		{
			return NULL;
		}

		const BYTE* unitBytes = reinterpret_cast<const BYTE*>(unit);
		const UnitWeaponSlot* slot = ExtraWeapons::Slot(unit, static_cast<int>(weaponIndex));	// null past the unit's count
		if (!slot || slot->Stockpile == 0)   // no such slot, or an empty stockpile
		{
			return NULL;
		}

		WeaponStruct* weapon = slot->Weapon;
		TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
		if (!weapon || !ta || !ta->Projectiles || ta->NumProjectiles <= 0)
		{
			return NULL;
		}

		const __int64 radius = static_cast<__int64>(weapon->coverage) << 16;
		const __int64 radiusSquared = radius * radius;
		const int unitX = *reinterpret_cast<const int*>(unitBytes + 0x6A);
		const int unitMapY = *reinterpret_cast<const int*>(unitBytes + 0x72);

		ProjectileStruct* projectiles = ta->Projectiles;
		const int projectileCount = ta->NumProjectiles;
		for (int i = 0; i < projectileCount; ++i)
		{
			ProjectileStruct* candidate = &projectiles[i];
			if (candidate->myLos_PlayerID == unit->cOwnerID
				|| !candidate->Weapon
				|| (candidate->Weapon->WeaponTypeMask & WTM_Targetable) == 0)
			{
				continue;
			}

			const BYTE* candidateBytes = reinterpret_cast<const BYTE*>(candidate);
			const __int64 dx = static_cast<__int64>(unitX)
				- *reinterpret_cast<const int*>(candidateBytes + 0x28);
			// The engine keeps the projectile's current 16.16 map coordinates at
			// +0x28 and +0x30; these are the same fields used by the original search.
			const __int64 dy = static_cast<__int64>(unitMapY)
				- *reinterpret_cast<const int*>(candidateBytes + 0x30);
			if (dx < -radius || dx > radius || dy < -radius || dy > radius
				|| dx * dx + dy * dy > radiusSquared)
			{
				continue;
			}

			bool alreadyTargeted = false;
			for (int j = 0; j < projectileCount; ++j)
			{
				ProjectileStruct* target = *reinterpret_cast<ProjectileStruct**>(
					reinterpret_cast<BYTE*>(&projectiles[j]) + 0x56);
				if (target == candidate)
				{
					alreadyTargeted = true;
					break;
				}
			}

			if (!alreadyTargeted)
			{
				return candidate;
			}
		}

		return NULL;
	}
}
///////---------------------
/*
.text:004866E8 078 75 04                                                           jnz     short loc_4866EE
	.text:004866EA 078 33 F6                                                           xor     esi, esi
	.text:004866EC 078 EB 18                                                           jmp     short loc_486706
	-> if it's null, straight jmp to across the routine that used esi as unit ptr
	*/

unsigned int NullUnitDeathVictimAddr= 0x04866E8;
BYTE NullUnitDeathVictimBits[]={0x0F, 0x84, 0x6B, 0x07, 0x00, 0x00};

//.text:00438EDE 03C 0F 8C 69 01 00 00                                               jl      loc_43904D
//->    jle      loc_43904D  Radius most bigger than 0
unsigned int CircleRadiusAddr= 0x00438EDE;
BYTE CircleRadiusBits[]= {0x0F, 0x8E, 0x69, 0x01, 0x00, 0x00};

unsigned int CrackCdAddr= 0x0041D4CD;

BYTE CrackCDBits[]= {0x90, 0x90 , 0x90 , 0x90 , 0x90 , 0x90};
unsigned int CrackCd2Addr= 0x0050289C;
BYTE CrackCD2Bits[]= {0};

unsigned int CrackCd3Addr= 0x41D6B0;
BYTE CrackCD3Bits[]= {0x90, 0x90, 0xB0, 0x2E};

unsigned int LosTypeShouldBeACheatCodeAddr = 0x501df4;  // command level for +lostype handler
BYTE LosTypeShouldBeACheatCodeBits[] = { 2 };           // 1=normal; 2=cheat; 7=debug

unsigned int GUIErrorLengthAry[GUIERRORCOUNT]=
{
	0x04AEBBE,
	0x04AEBCA,
	0x04AEC2C,
	0x04AEC87
};
BYTE GUIErrorLengthBits[]= {0x80};

unsigned int CDMusic_TABAddr= 0x00460E0D;
BYTE CDMusic_TABBits[]= {0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90};

unsigned int CDMusic_Menu_PauseAddr= 0x00490B30;
unsigned int CDMusic_Victory_PauseAddr= 0x4996DF;


unsigned int CDMusic_StopAddr= 0x4CED4b;
BYTE CDMusic_StopBits[]= {0x44, 0xb6, 0x50};


unsigned int UnitVolumeYequZero_Addr= 0x049CE65;

unsigned int UnitIDOutRangeAddr= 0x48A26B;
unsigned int UnitIDOutRangeRtn= 0x048A270;
unsigned int UnitDeath_BeforeUpdateUIAddr= 0x04995EF;


unsigned int EnterDrawPlayer_MAPPEDMEMAddr= 0x0467440;
unsigned int LeaveDrawPlayer_MAPPEDMEMAddr= 0x0465572;

unsigned int EnterUnitLoopAddr= 0x0464F80;
unsigned int LeaveUnitLoopAddr= 0x046563B;
unsigned int LeaveUnitLoop2Addr= 0x04655F4;

unsigned int SavePlayerColorHookAddr = 0x454927;
unsigned int RestorePlayerColorHookAddr = 0x45493c;

unsigned int DisplayModeMinHeight768EnumAddr = 0x45E589;
BYTE DisplayModeMinHeight768EnumBits[] = { 0x00, 0x03 };
unsigned int DisplayModeMinHeight768DefAddr = 0x42FA97;
BYTE DisplayModeMinHeight768DefBits[] = { 0x00, 0x03 };
unsigned int DisplayModeMinHeight768RegAddr = 0x42FA83;

unsigned int DisplayModeMinWidth1024DefAddr = 0x42FA42;
BYTE DisplayModeMinWidth1024DefBits[] = { 0x00, 0x04 };
unsigned int DisplayModeMinWidth1024RegAddr = 0x42FA2E;

unsigned int SinglePlayerStartButtonAddr = 0x456780;
BYTE SinglePlayerStartButtonBits[] = { 0x02, 0x7d };

// Patch map features to be owned by player_idx = 11 (instead of player_idx = 10 as per original behaviour)
// This enables the DrawPlayer11DT patch to draw the features
unsigned int DrawPlayer11DTEnableAddrs[] = { 0x483a75, 0x483ad3, 0x483b31 };
BYTE DrawPlayer11DTEnableBits[] = { 11 };

// Draw map features (player_idx = 11 if DrawPlayer11DTEnable patch is activated) regardless of LOS
unsigned int DrawPlayer11DTAddr = 0x469a7b;
int __stdcall DrawPlayer11DTProc(PInlineX86StackBuffer X86StrackBuffer)
{
	PROFILE_SCOPE("Hook.DrawPlayer11DT");
	const UnitStruct* unit = (const UnitStruct*)X86StrackBuffer->Esi;
	if ((X86StrackBuffer->Ecx & 0x0f) == 11)  // change to 10 if you want to draw map features without also requiring DrawPlayer11DTEnable patch
	{
		X86StrackBuffer->rtnAddr_Pvoid = (LPVOID)0x469aaf;	// draw feature regardless of LOS
		return X86STRACKBUFFERCHANGE;
	}
	return 0;
}

// the resource strip draws more line that it should
unsigned int ResourceStripHeightFixAddr = 0x469078;
int __stdcall ResourceStripHeightFixProc(PInlineX86StackBuffer X86StrackBuffer)
{
	PROFILE_SCOPE("Hook.ResourceStripHeightFix");
	TAdynmemStruct* taPtr = *(TAdynmemStruct**)0x00511de8;
	short* gaf = (short*)X86StrackBuffer->Eax;
	if (gaf[1] >= taPtr->GameSreen_Rect.top) {
		gaf[1] = taPtr->GameSreen_Rect.top - 1;
	}
	return 0;
}

unsigned int PatrolDisableBuildRepairAddr = 0x4059e4;
int __stdcall PatrolDisableBuildRepairProc(PInlineX86StackBuffer X86StrackBuffer)
{
	const UnitStruct* unit = (const UnitStruct*)X86StrackBuffer->Esi;
	Dialog* settingsDialog = (Dialog*)LocalShare->Dialog;
	int unitMovementSetting = ((unit->UnitSelected & 0x000c0000) >> 18);
	int patrolOption = settingsDialog->GetConUnitPatrolOption(unitMovementSetting);
	if (patrolOption == Dialog::RECLAIM_ONLY)
	{
		X86StrackBuffer->rtnAddr_Pvoid = (LPVOID)0x405b18;	// skip check for build/repair, return directly to find-reclaim
		return X86STRACKBUFFERCHANGE;
	}
	return 0;
}

unsigned int PatrolDisableReclaimAddr = 0x405b18;
int __stdcall PatrolDisableReclaimProc(PInlineX86StackBuffer X86StrackBuffer)
{
	const UnitStruct* unit = (const UnitStruct*)X86StrackBuffer->Esi;
	Dialog* settingsDialog = (Dialog*)LocalShare->Dialog;
	int unitMovementSetting = ((unit->UnitSelected & 0x000c0000) >> 18);
	int patrolOption = settingsDialog->GetConUnitPatrolOption(unitMovementSetting);
	if (patrolOption == Dialog::ASSIST_ONLY)
	{
		X86StrackBuffer->rtnAddr_Pvoid = (LPVOID)0x405d4a;	// skip check for reclaim, return early
		return X86STRACKBUFFERCHANGE;
	}
	return 0;
}

unsigned int VTOLPatrolDisableBuildRepairAddr = 0x41547d;
int __stdcall VTOLPatrolDisableBuildRepairProc(PInlineX86StackBuffer X86StrackBuffer)
{
	const UnitStruct* unit = (const UnitStruct*)X86StrackBuffer->Edi;
	Dialog* settingsDialog = (Dialog*)LocalShare->Dialog;
	int unitMovementSetting = ((unit->UnitSelected & 0x000c0000) >> 18);
	int patrolOption = settingsDialog->GetConUnitPatrolOption(unitMovementSetting);
	if (patrolOption == Dialog::RECLAIM_ONLY)
	{
		X86StrackBuffer->rtnAddr_Pvoid = (LPVOID)0x415621;	// skip check for build/repair, return directly to find-reclaim
		return X86STRACKBUFFERCHANGE;
	}
	return 0;
}

unsigned int VTOLPatrolDisableReclaimAddr = 0x415621;
int __stdcall VTOLPatrolDisableReclaimProc(PInlineX86StackBuffer X86StrackBuffer)
{
	const UnitStruct* unit = (const UnitStruct*)X86StrackBuffer->Edi;
	Dialog* settingsDialog = (Dialog*)LocalShare->Dialog;
	int unitMovementSetting = ((unit->UnitSelected & 0x000c0000) >> 18);
	int patrolOption = settingsDialog->GetConUnitPatrolOption(unitMovementSetting);
	if (patrolOption == Dialog::ASSIST_ONLY)
	{
		X86StrackBuffer->rtnAddr_Pvoid = (LPVOID)0x4157bd;	// skip check for reclaim, return early
		return X86STRACKBUFFERCHANGE;
	}
	return 0;
}

// Pass 3 of DrawOtherPlayer_MAPPEDMEM: radar/sonar jammers suppress the contact
// bits set by pass 2.  Stock TA only exempts jammers owned by the view player
// outright; we widen that to any ALLY unit (jumping past both jam callbacks).
//
// IsPlayerAllyUnit() answers TRUE for every unit while a demo is playing or the
// local slot is a watcher, which is what we want for a free-roaming watcher, but
// NOT when the watcher is following one player's POV -- there the display is
// meant to reproduce that player's sensor picture, and blanket-exempting every
// jammer means enemy jamming is simply not simulated.  Use the strict ally test
// in that case.
unsigned int JammingOwnRadarAddr = 0x467608;
int __stdcall JammingOwnRadarProc(PInlineX86StackBuffer X86StrackBuffer)
{
	PROFILE_SCOPE("Hook.JammingOwnRadar");
	const TAdynmemStruct* ptr = *(TAdynmemStruct**)0x00511de8;
	const UnitStruct* unit = (UnitStruct*)(X86StrackBuffer->Esi - 0x92);
	const BOOL isFriendly = IsWatchingOtherPlayerPov()
		? IsPlayerAllyUnitStrict(unit->UnitInGameIndex, ptr->LOS_Sight_PlayerID)
		: IsPlayerAllyUnit(unit->UnitInGameIndex, ptr->LOS_Sight_PlayerID);
	if (isFriendly) {
		X86StrackBuffer->rtnAddr_Pvoid = (LPVOID)0x46765a;
		return X86STRACKBUFFERCHANGE;
	}
	return 0;
}

unsigned int KeepOnReclaimPreparedOrderAddr = 0x4a7132;	// toggle the reclaim order
int __stdcall KeepOnReclaimPreparedOrderProc(PInlineX86StackBuffer X86StrackBuffer)
{
	TAProgramStruct* programPtr = *(TAProgramStruct**)0x0051fbd0;
	TAdynmemStruct* taPtr = *(TAdynmemStruct**)0x00511de8;
	unsigned char* isReclaimOrderActivated = (unsigned char*) X86StrackBuffer->Ebp + 0x138;
	if (taPtr->PrepareOrder_Type == ordertype::BUILD && *isReclaimOrderActivated) {
		// bypass toggle of reclaim order
		X86StrackBuffer->rtnAddr_Pvoid = (LPVOID)0x4a715c;
		return X86STRACKBUFFERCHANGE;
	}
	return 0;
}

#if !COMMANDER_INITIAL_SYNC_ENABLE
unsigned int GhostComFixAddr = 0x4553f2;	// start of 0x2c packet handler
int __stdcall GhostComFixProc(PInlineX86StackBuffer X86StrackBuffer)
{
	TAdynmemStruct* taPtr = *(TAdynmemStruct**)0x00511de8;
	unsigned char* data = (unsigned char*)X86StrackBuffer->Edx;
	PlayerStruct* player = (PlayerStruct*)X86StrackBuffer->Edi;

	if (taPtr->GameTime >= taPtr->PlayerUnitsNumber_Skim ||
		!player->PlayerActive ||
		(player->PlayerInfo->PropertyMask & WATCH) ||
		InferredPlayerTypeIsLocal(player))
	{
		return 0;
	}

	// assert the commander's position whenever we receive a movement order for him.
	SerialBitArrayStruct sba;
	sba.data = data;
	sba.dword_ofs = 0u;
	sba.bit_ofs = 0u;
	if (0x2c == SerialBitArrayRead(&sba, 0, 8)) {
		int size = SerialBitArrayRead(&sba, 0, 16);
		int gameTicks = SerialBitArrayRead(&sba, 0, 32);
		int unitIndex = SerialBitArrayRead(&sba, 0, 16);
		if (unitIndex == 0) {	// commander
			int unitDefIndex = SerialBitArrayRead(&sba, 0, taPtr->UNITINFOCount_SignificantBitsCount);
			int bits = SerialBitArrayRead(&sba, 0, 3);
			if (bits & 4) {
				int fromX = SerialBitArrayRead(&sba, 0, 16);
				int fromY = SerialBitArrayRead(&sba, 0, 16);
				int toX = SerialBitArrayRead(&sba, 0, 16);
				int toY = SerialBitArrayRead(&sba, 0, 16);
				player->Units[0].XPos = fromX;
				player->Units[0].YPos = fromY;
			}
		}
	}

	return 0;
}

// main loop, after processing network packets, before updating game state
unsigned int GhostComFixAssistAddr = 0x4954ed;
int __stdcall GhostComFixAssistProc(PInlineX86StackBuffer X86StrackBuffer)
{
	TAdynmemStruct* taPtr = *(TAdynmemStruct**)0x00511de8;
	unsigned char* data = (unsigned char*)X86StrackBuffer->Edx;
	PlayerStruct* player = (PlayerStruct*)X86StrackBuffer->Edi;

	if (taPtr->GameTime == 90) // 3 secs
	{
		for (int iPlayer = 0; iPlayer < 10; ++iPlayer)
		{
			PlayerStruct* p = &taPtr->Players[iPlayer];
			if (p->PlayerActive &&
				!(p->PlayerInfo->PropertyMask & WATCH) &&
				(p->My_PlayerType == Player_LocalHuman || p->My_PlayerType == Player_LocalAI))
			{
				for (int iUnit = 0; iUnit < taPtr->PlayerUnitsNumber_Skim && iUnit < taPtr->GameTime; ++iUnit)
				{
					unsigned** moveClassVirtualFunction1C = (unsigned**)p->Units[iUnit].IsUnit;
					if (p->Units[iUnit].UnitID > 0 &&
						moveClassVirtualFunction1C && *moveClassVirtualFunction1C)
					{
						// send out a dummy move command to assist GhostComFix
						PacketBuilderStruct pb;
						PacketBuilder_Initialise(&pb, 0);
						PacketBuilder_AppendBits(&pb, 0, 0x2c, 8);	// packet code
						PacketBuilder_AppendBits(&pb, 0, 0, 16);	// placeholder for size
						PacketBuilder_AppendBits(&pb, 0, taPtr->GameTime, 32);

						switch (0x1c + **moveClassVirtualFunction1C)
						{
						case 0x4fd474:	//MoveClass_Land_Vtbl
						{
							PacketBuilder_AppendBits(&pb, 0, 0, 16);	// unit index (commander=0)
							PacketBuilder_AppendBits(&pb, 0, p->Units[iUnit].UnitID, taPtr->UNITINFOCount_SignificantBitsCount);
							PacketBuilder_AppendBits(&pb, 0, 4, 3);		// bits

							int fromX = p->Units[iUnit].XPos;
							int fromY = p->Units[iUnit].YPos;
							PacketBuilder_AppendBits(&pb, 0, fromX, 16);
							PacketBuilder_AppendBits(&pb, 0, fromY, 16);

							int toX = fromX, toY = fromY;
							UnitOrdersStruct* uo = p->Units[iUnit].UnitOrders;
							if (uo != NULL && uo->Pos.X > 0 && uo->Pos.Y > 0) {
								// com has already been orderd to move but we continue regardless
								// because the remote might have missed the move command
								toX = uo->Pos.X;
								toY = uo->Pos.Y;
							}

							PacketBuilder_AppendBits(&pb, 0, toX, 16);
							PacketBuilder_AppendBits(&pb, 0, toY, 16);
							PacketBuilder_AppendBits(&pb, 0, 0xffff, 16);

							int size = (pb.bit_count + 7) / 8 + 4 * pb.dword_count;
							PacketBuilder_AssignByteAtOfs(&pb, 0, 1, size);
							PacketBuilder_AssignByteAtOfs(&pb, 0, 2, size >> 8);
							HAPI_BroadcastMessage(p->DirectPlayID, (char*)pb.buffer_ptr, size);
							break;
						}
						//case 0x4fd4a4:	//MoveClass_RemoteLand_Vtbl
						};
					}
				}
			}
		}
	}
	return 0;
}
#endif // !COMMANDER_INITIAL_SYNC_ENABLE

// TA natively assigns the first available ID, starting its search from 0.
// Unfortunately if that ID was used by a recently-deceased unit, we may still receive damage packets for it.
// So we're going to additionally require that the ID be available for at least a few seconds before making it available for recycling.
//
// Beyond that margin we hand out the slot free the LONGEST, not the lowest-numbered one: a stale
// packet naming a recycled slot finds a live unit of the wrong TYPE, the divergence that kills
// ReceiveWeaponFired (UnitIdentity.h), and LRU maximises the window in which it lands on an empty
// slot instead and is discarded.
//
// Per player: a FIFO of freed slots holding freedAt, plus a bump pointer over never-used ones.
// GameTime is monotonic so the queue stays sorted by age. Both ends O(1); the old lowest-free
// search was O(nIds) per create, quadratic across a mass transfer (UNITS_GiveUnit is destroy +
// recreate, so a '.take' of a 1000-unit army is 1000 creates).
//
// UNITS_CreateFromNetwork @0x4861d0 writes UnitINFOID directly and never reaches this hook, so a
// held slot can be occupied behind our back. Every hand-out re-checks UnitID == 0 and skips; a
// skipped slot rejoins the FIFO when its unit dies.
static const int RECYCLE_MARGIN_TIME = 5 * 30;			// 5 sec

// Why holding a slot longer helps: Send_UnitStatAndMove_2C @0x0048B710 advertises
// Units_Begin + (GameTime % Skim) each tick, an empty slot as typeID 0; then
// UnitMove_DeserializeAndUpdate @0x0048B3F0 sets PENDING_DEATH at 0x0048B42C and
// AutoHealAndAimLoop @0x0048AFB9 reaps it. One sweep clears a ghost.

struct UnitIdFreeList
{
	struct Entry
	{
		unsigned short slot;
		int freedAt;    // GameTime the slot was released; both age tests derive from this
	};

	std::vector<Entry> ring;
#if UNIT_ID_RECYCLE_OWNER_FIX
	std::vector<unsigned char> inRing;
#endif
	unsigned head = 0;			// oldest entry
	unsigned count = 0;
	unsigned bumpNext = 0;		// slots [bumpNext, ring.size()) have never been handed out

	void Reset(unsigned nIds)
	{
		ring.assign(nIds, Entry{ 0, 0 });
#if UNIT_ID_RECYCLE_OWNER_FIX
		inRing.assign(nIds, 0);
#endif
		head = 0;
		count = 0;
		bumpNext = 0;
	}

	void Push(unsigned short slot, int freedAt)
	{
#if UNIT_ID_RECYCLE_OWNER_FIX
		// One push per free (UNITS_ReceiveUnitDeath bails on an already-dead unit at 0x486706),
		// and inRing prevents duplicates if UNITS_CreateFromNetwork overwrites a queued slot.
		if (ring.empty() || slot >= inRing.size() || inRing[slot] || count >= ring.size()) {
			return;
		}
		ring[(head + count) % ring.size()] = Entry{ slot, freedAt };
		inRing[slot] = 1;
		++count;
#else
		// One push per free (UNITS_ReceiveUnitDeath bails on an already-dead unit at 0x486706),
		// and a slot is popped before it can be freed again, so the ring cannot overflow.
		if (ring.empty() || count >= ring.size()) {
			return;
		}
		ring[(head + count) % ring.size()] = Entry{ slot, freedAt };
		++count;
#endif
	}
};

static UnitIdFreeList unitIdFreeList[10];

static void UnitIdFreeList_SyncSize(const TAdynmemStruct* taPtr)
{
	const unsigned nIds = taPtr->PlayerUnitsNumber_Skim;
	for (int i = 0; i < 10; ++i) {
		if (taPtr->GameTime == 0 || unitIdFreeList[i].ring.size() != nIds) {
			unitIdFreeList[i].Reset(nIds);
		}
	}
}

unsigned int FixFactoryExplosionsAssignUnitIdAddr = 0x486036;
int __stdcall FixFactoryExplosionsAssignUnitIdProc(PInlineX86StackBuffer X86StrackBuffer)
{
	// Assign next available unit index

	TAdynmemStruct* taPtr = *(TAdynmemStruct**)0x00511de8;
	int playerIndex = *(int*)(X86StrackBuffer->Esp + 0x14 - 4) / 0x14b;
#if UNIT_ID_RECYCLE_OWNER_FIX
	int unitIndexRequested = (int)(X86StrackBuffer->Edx & 0xFFFF);
#else
	int unitIndexRequested = X86StrackBuffer->Edx;
#endif

	UnitIdFreeList_SyncSize(taPtr);
	const unsigned nIds = taPtr->PlayerUnitsNumber_Skim;

	PlayerStruct* player = &taPtr->Players[playerIndex];
	UnitStruct* units = (UnitStruct*)X86StrackBuffer->Esi;
	if (unitIndexRequested > 0) {
		if (units->UnitID == 0) {
			//IDDrawSurface::OutptFmtTxt("[FixFactoryExplosionsAssignUnitIdProc] player=%d, assignedId(requested)=%d\n", playerIndex, unitIndexRequested);
			X86StrackBuffer->rtnAddr_Pvoid = (LPVOID)0x48605d;
			return X86STRACKBUFFERCHANGE;
		}
		else {
			// requested unitID is not available
			X86StrackBuffer->rtnAddr_Pvoid = (LPVOID)0x4861bd;
			return X86STRACKBUFFERCHANGE;
		}
	}

	int assigned = -1;
	if (unsigned(playerIndex) >= 10) {
		// Shouldn't happen; fall back to stock lowest-free rather than refuse to create.
		for (unsigned n = 0; n < nIds; ++n) {
			if (0 == player->Units[n].UnitID) {
				assigned = int(n);
				break;
			}
		}
	}
	else {
		UnitIdFreeList& freeList = unitIdFreeList[playerIndex];

		// Prefer a slot that has never been handed out: no stale packet can name it at all.
		while (assigned < 0 && freeList.bumpNext < nIds) {
			const unsigned n = freeList.bumpNext++;
#if UNIT_ID_RECYCLE_OWNER_FIX
			if (0 == player->Units[n].UnitID && !freeList.inRing[n]) {
#else
			if (0 == player->Units[n].UnitID) {
#endif
				assigned = int(n);
			}
		}

		// Oldest-first, one age gate; the queue is sorted by age so "the front is too young"
		// proves none qualify. Nothing old enough => "no ids available", as stock TA did.
		//
		// A stricter 2*Skim gate was tried and removed as dead code: FIFO considers the oldest
		// first whatever the threshold, so it can never pick a different slot than this one does.
		while (assigned < 0 && freeList.count > 0) {
			const UnitIdFreeList::Entry entry = freeList.ring[freeList.head];
			if (taPtr->GameTime - entry.freedAt < RECYCLE_MARGIN_TIME) {
				break;
			}
			freeList.head = (freeList.head + 1) % freeList.ring.size();
			--freeList.count;
#if UNIT_ID_RECYCLE_OWNER_FIX
			if (entry.slot < freeList.inRing.size()) {
				freeList.inRing[entry.slot] = 0;
			}
#endif
			if (0 == player->Units[entry.slot].UnitID) {
				assigned = entry.slot;
			}
		}
	}

	if (assigned >= 0) {
		//IDDrawSurface::OutptFmtTxt("[FixFactoryExplosionsAssignUnitIdProc] player=%d, assignedId=%d\n", playerIndex, assigned);
		X86StrackBuffer->Esi = (DWORD)&player->Units[assigned];
		X86StrackBuffer->rtnAddr_Pvoid = (LPVOID)0x48605d;
		return X86STRACKBUFFERCHANGE;
	}

	// no UnitIds available
	X86StrackBuffer->rtnAddr_Pvoid = (LPVOID)0x486053;
	return X86STRACKBUFFERCHANGE;
}

unsigned int FixFactoryExplosionsRecycleUnitIdAddr = 0x486dc1;
int __stdcall FixFactoryExplosionsRecycleUnitIdProc(PInlineX86StackBuffer X86StrackBuffer)
{
	// recycle a unit index

	TAdynmemStruct* taPtr = *(TAdynmemStruct**)0x00511de8;
	UnitStruct* unit = (UnitStruct*)(X86StrackBuffer->Esi);
	char* packetData = *(char**)(X86StrackBuffer->Esp + 0x7c);
	int unitInGameIndex = *(unsigned short*)(packetData + 1);

	UnitIdFreeList_SyncSize(taPtr);

	if (!unit) {
		IDDrawSurface::OutptTxt("[FixFactoryExplosionsRecycleUnitIdProc] null unit!\n");
	}
	else if (!unit->Owner_PlayerPtr0) {
		IDDrawSurface::OutptTxt("[FixFactoryExplosionsRecycleUnitIdProc] null unit->Owner_PlayerPtr0!\n");
	}
#if UNIT_ID_RECYCLE_OWNER_FIX
	else if ((unsigned short)unit->UnitInGameIndex != unitInGameIndex) {
		IDDrawSurface::OutptFmtTxt("[FixFactoryExplosionsRecycleUnitIdProc] UnitInGameIndex misatch! packet:%d, unit:%d\n",
			unitInGameIndex, (unsigned short)unit->UnitInGameIndex);
	}
	else {
		// UnitStruct+0xFC (OwnerIndex) is inside the 4-byte transfer-cooldown timer at +0xFB
		// and is 0 for normal units; cOwnerID (+0xFF) is the owning Players[] slot (0..9).
		const int ownerIndex = (int)unit->cOwnerID;
		if (ownerIndex < 0 || ownerIndex >= 10) {
			IDDrawSurface::OutptFmtTxt("[FixFactoryExplosionsRecycleUnitIdProc] Invalid unit->cOwnerID:%d\n", ownerIndex);
		}
		else {
			const int playerUnitIndex =
				(int)(unsigned short)unit->UnitInGameIndex -
				(int)(unsigned short)unit->Owner_PlayerPtr0->UnitsIndex_Begin;
			if (unsigned(playerUnitIndex) >= taPtr->PlayerUnitsNumber_Skim) {
				IDDrawSurface::OutptFmtTxt("[FixFactoryExplosionsRecycleUnitIdProc] Out of range unit->UnitInGameIndex:%d. owner->UnitsIndex_Begin=%d, PlayerUnitsNumber_Skim=%d\n",
					(unsigned short)unit->UnitInGameIndex, (unsigned short)unit->Owner_PlayerPtr0->UnitsIndex_Begin, taPtr->PlayerUnitsNumber_Skim);
			}
			else {
				// Store when it was freed, not a deadline, so the age test lives with the allocator.
				unitIdFreeList[ownerIndex].Push((unsigned short)playerUnitIndex, taPtr->GameTime);
			}
		}
	}
#else
	else if (unit->UnitInGameIndex != unitInGameIndex) {
		IDDrawSurface::OutptFmtTxt("[FixFactoryExplosionsRecycleUnitIdProc] UnitInGameIndex misatch! packet:%d, unit:%d\n",
			unitInGameIndex, unit->UnitInGameIndex);
	}
	else if (unit->OwnerIndex < 0 || unit->OwnerIndex >= 10) {
		IDDrawSurface::OutptFmtTxt("[FixFactoryExplosionsRecycleUnitIdProc] Invalid unit->OwnerIndex:%d\n", unit->OwnerIndex);
	}
	else {
		int playerUnitIndex = unit->UnitInGameIndex - unit->Owner_PlayerPtr0->UnitsIndex_Begin;
		if (unsigned(playerUnitIndex) >= taPtr->PlayerUnitsNumber_Skim) {
			IDDrawSurface::OutptFmtTxt("[FixFactoryExplosionsRecycleUnitIdProc] Out of range unit->UnitInGameIndex:%d. owner->UnitsIndex_Begin=%d, PlayerUnitsNumber_Skim=%d\n",
				unit->UnitInGameIndex, unit->Owner_PlayerPtr0->UnitsIndex_Begin, taPtr->PlayerUnitsNumber_Skim);
		}
		else {
			// Store when it was freed, not a deadline, so the age test lives with the allocator.
			unitIdFreeList[unit->OwnerIndex].Push((unsigned short)playerUnitIndex, taPtr->GameTime);
		}
	}
#endif
	return 0;
}

unsigned int JunkYardmapFixAddr = 0x42cf5e;
int __stdcall JunkYardmapFixProc(PInlineX86StackBuffer X86StrackBuffer)
{
	const UnitDefStruct* ud = (UnitDefStruct*)X86StrackBuffer->Ebp;
	const bool yardmapDefined = X86StrackBuffer->Eax;
	// Its size is the product, signed: one negative footprint asks for more memory than there is.
	if (!yardmapDefined || ud->FootX == 0 || ud->FootY == 0 || (ud->FootX < 0) != (ud->FootY < 0)) {
		// null yardmap
		X86StrackBuffer->rtnAddr_Pvoid = (LPVOID)0x42d073;
		return X86STRACKBUFFERCHANGE;
	}
	return 0;
}

unsigned int PutDeadHostInWatchModeAddr = 0x4656e5;
int __stdcall PutDeadHostInWatchModeProc(PInlineX86StackBuffer X86StrackBuffer)
{
	TAProgramStruct* programPtr = *(TAProgramStruct**)0x0051fbd0;
	TAdynmemStruct* taPtr = *(TAdynmemStruct**)0x00511de8;
	PlayerStruct* host = FindPlayerByPlayerNum(1);
	if (host && host->PlayerAryIndex == taPtr->LocalHumanPlayer_PlayerID) {
		SendText(
			"You're out!  You are placed in watch mode because you're hosting.\n"
			"If you exit, the game may terminate and that would make the others sad,\n"
			"possibly even mad.", 1);
		X86StrackBuffer->rtnAddr_Pvoid = (LPVOID)0x465508;
		return X86STRACKBUFFERCHANGE;
	}
	return 0;
}

// Ensure the random wind speed speed is the same for all players by using host's DPID as a random seed
unsigned int WindSpeedSyncAddr = 0x490c5a;
int __stdcall WindSpeedSyncProc(PInlineX86StackBuffer X86StrackBuffer)
{
	PROFILE_SCOPE("Hook.WindSpeedSync");
	TAProgramStruct* programPtr = *(TAProgramStruct**)0x0051fbd0;
	TAdynmemStruct* taPtr = *(TAdynmemStruct**)0x00511de8;

	static std::unique_ptr<std::default_random_engine> RNG;
	if (RNG.get() == NULL) {
		PlayerStruct* host = FindPlayerByPlayerNum(1);
		if (host && (host->DirectPlayID > 0)) {
			IDDrawSurface::OutptFmtTxt("[WindSpeedSyncProc] initialsing RNG using host DPID. host=%s, dpid=0x%x",
				host->Name, host->DirectPlayID);
			RNG = std::make_unique<std::default_random_engine>(host->DirectPlayID);
		}
		else {
			// steady_clock, not system_clock: see the note in AutoTeam.cpp
			unsigned t = std::chrono::steady_clock::now().time_since_epoch().count();
			IDDrawSurface::OutptFmtTxt("[WindSpeedSyncProc] initialsing RNG using current time. t=%d", t);
			RNG = std::make_unique<std::default_random_engine>(t);
		}
	}

	taPtr->WindSpeedGameTicksNextUpdate += 30 * (5 + (*RNG)() % 10);
	if (taPtr->MaxWindSpeed <= taPtr->MinWindSpeed) {
		taPtr->WindSpeed = taPtr->MinWindSpeed;
	}
	else {
		taPtr->WindSpeed = (*RNG)() % (taPtr->MaxWindSpeed - taPtr->MinWindSpeed) + taPtr->MinWindSpeed;
	}

	if (taPtr->WindSpeed > 0) {
		taPtr->WindDirection = (*RNG)() % 0x10000;
	}

	X86StrackBuffer->rtnAddr_Pvoid = (LPVOID)0x490ce8;
	return X86STRACKBUFFERCHANGE;
}

unsigned int NetworkRawReceiveLogAddr = 0x44fa68;
int __stdcall NetworkRawReceiveLogProc(PInlineX86StackBuffer X86StrackBuffer)
{
	TAProgramStruct* programPtr = *(TAProgramStruct**)0x0051fbd0;
	TAdynmemStruct* taPtr = *(TAdynmemStruct**)0x00511de8;

	HAPINETStruct* hapinet = *(HAPINETStruct**)(X86StrackBuffer->Esp + 0x118 + 0x04);
	std::uint8_t* buffer = *(std::uint8_t**)(X86StrackBuffer->Esp + 0x118 + 0x08);
	std::uint32_t* bufferSize = *(std::uint32_t**)(X86StrackBuffer->Esp + 0x118 + 0x0c);

	unsigned fromDpid = taPtr->hapinet.fromDpid;
	unsigned toDpid = taPtr->hapinet.toDpid;
	PlayerStruct* fromPlayer = FindPlayerByDPID(fromDpid);
	PlayerStruct* toPlayer = FindPlayerByDPID(toDpid);
	std::string fromName = fromPlayer ? fromPlayer->Name : "<unknown>";
	std::string toName = toPlayer ? toPlayer->Name : "<unknown>";

	std::ostringstream ss;
	ss << "[NetworkRawReceiveLogAddr] from: " << fromName << "(" << std::dec << fromDpid << '/' << std::hex << fromDpid << "), "
		<< "to: " << toName << "(" << std::dec << toDpid << '/' << std::hex << toDpid << ")\n";
	taflib::HexDump(buffer, *bufferSize, ss);
	std::string dump = ss.str();
	IDDrawSurface::OutptTxt(dump.c_str(), false);

	return 0;
}

unsigned int NetworkDispatchLogAddr = 0x453db4;
int __stdcall NetworkDispatchLogProc(PInlineX86StackBuffer X86StrackBuffer)
{
	TAProgramStruct* programPtr = *(TAProgramStruct**)0x0051fbd0;
	TAdynmemStruct* taPtr = *(TAdynmemStruct**)0x00511de8;

	if (taPtr->GameTime < 60 * 30)
	{
		unsigned fromDpid = taPtr->hapinet.fromDpid;
		unsigned toDpid = taPtr->hapinet.toDpid;
		PlayerStruct* fromPlayer = FindPlayerByDPID(fromDpid);
		PlayerStruct* toPlayer = FindPlayerByDPID(toDpid);
		std::string fromName = fromPlayer ? fromPlayer->Name : "<unknown>";
		std::string toName = toPlayer ? toPlayer->Name : "<unknown>";

		int len = tapacket::TPacket::getExpectedSubPacketSize((std::uint8_t*)taPtr->PacketBuffer_p, taPtr->PacketBufferSize);
		std::ostringstream ss;
		ss << "[NetworkDispatchLogProc] from: " << fromName << "(" << std::dec << fromDpid << '/' << std::hex << fromDpid << "), "
			<< "to: " << toName << "(" << std:: dec << toDpid << '/' << std::hex << toDpid << ")\n";
		taflib::HexDump(taPtr->PacketBuffer_p, len, ss);
		std::string dump = ss.str();
		IDDrawSurface::OutptTxt(dump.c_str(), false);
	}
	return 0;
}

unsigned int RemoveSharedResourcesFromTotalAddr = 0x401bae;
int __stdcall RemoveSharedResourcesFromTotalProc(PInlineX86StackBuffer X86StrackBuffer)
{
	TAdynmemStruct* taPtr = *(TAdynmemStruct**)0x00511de8;
	PlayerStruct *player = (PlayerStruct*)X86StrackBuffer->Edi;
	player->PlayerRes.fTotalMetalProduced -= player->resourcesShared->fMetalReceived;
	player->PlayerRes.fTotalEnergyProduced -= player->resourcesShared->fEnergyReceived;
	// 10-player-replay funnel income/expense arrows (backup path; no-op otherwise).
	TenPlayerReplay_OverrideFunnelIncome(player);
    return 0;
}

unsigned int MultiplayerVictorySoundAddr = 0x46a182;
int __stdcall MultiplayerVictorySoundProc(PInlineX86StackBuffer X86StrackBuffer)
{
	static int victoryTime = 0;

	// this is running in the main drawscreen loop so it gets called many times
	TAdynmemStruct* taPtr = *(TAdynmemStruct**)0x00511de8;
	if (taPtr->GameTime < victoryTime || taPtr->GameTime - victoryTime > 10 * 30)
	{
		PlaySound_Effect("Victory Condition", 0);
	}
	victoryTime = taPtr->GameTime;
    return 0;
}

unsigned int FixedPositionGuardingConsAddr = 0x4066ac;
int __stdcall FixedPositionGuardingConsProc(PInlineX86StackBuffer X86StrackBuffer)
{
	UnitOrdersStruct* const orders = (UnitOrdersStruct*)(X86StrackBuffer->Ebx);
	UnitStruct* const guardingUnit = orders->Unit_ptr;
	Dialog* settingsDialog = (Dialog*)LocalShare->Dialog;

	int unitMovementSetting = ((guardingUnit->UnitSelected & 0x000c0000) >> 18);
	int guardOption = settingsDialog->GetConUnitGuardOption(unitMovementSetting);

	int guardOffset;
	switch (guardOption)
	{
	case Dialog::STAY:
		guardOffset = 7 * orders->BuildUnitID / 20;	// Not really BuildUnitID in this context ...
		break;
	case Dialog::SCATTER:
		guardOffset = orders->BuildUnitID;	// Not really BuildUnitID in this context ...
		break;
	default:
		return 0;
	}

	// change con's home position to point on the closest diagonal
	UnitStruct* guardedUnit = (UnitStruct*)(X86StrackBuffer->Eax);
	int dx = (int)guardingUnit->XPos - (int)guardedUnit->XPos;
	int dy = (int)guardingUnit->YPos - (int)guardedUnit->YPos;

	orders->Pos.X = dx >= 0
		? guardOffset
		: -guardOffset;

	orders->Pos.Y = dy >= 0
		? guardOffset
		: -guardOffset;

	return 0;
}

#define LOG_TRACE_HOOK(hookAddr, n, regDisplay) \
unsigned int LogTrace##n##Addr = (hookAddr); \
int __stdcall LogTrace##n##Proc(PInlineX86StackBuffer X86StrackBuffer) \
{ \
	IDDrawSurface::OutptFmtTxt("[LogTrace%d] "##fmtstr, n, X86StrackBuffer->##regDisplay); \
    return 0; \
}

// allocate 0x48 bytes instead of 0x3c bytes
// copy 0x12 dwords intead of 0x0f dwords
unsigned int CanBuildArrayBufferOverrunFixAddr = 0x42dac7;
BYTE CanBuildArrayBufferOverrunFixBytes[] = {
	0x6a, 0x48, 0x50, 0xe8, 0xe1, 0xa8, 0x0a, 0x00,
	0x89, 0x86, 0x56, 0x01, 0x00, 0x00, 0xb9, 0x12
};

// LoadUnitsDownload (0x42dcf0) allocates a build-menu table (one 0xBD-byte block per
// download/*.tdf) via cmalloc_comt (0x4d83b0 -> cmalloc_MM 0x4d83c0), which does NOT zero in
// release. Each block's section-count slot is only written if the file parses >=1 section, so
// an empty/0-section download tdf leaves it holding heap garbage. The loop at 0x42df86 then
// reads that count and walks (count * 0x25) bytes off the block -> OOB fault. Benign on
// native Windows (slot happens to read 0), fatal under Wine (large garbage); e.g. TAF-Twilight
// ships ~307 empty download/*.tdf.
//
// Fix: redirect the single cmalloc_comt CALL at 0x42dd74 to a wrapper that allocates then
// zeroes the block, so every never-written count slot reads 0 (= "no entries", correct).
// This is a plain 5-byte CALL replacement (the site is already a CALL) -- no instruction
// relocation / heap trampoline, which is important because TotalA.exe runs under the Windows
// AppCompat shim stack where the inline-jmp trampoline form proved unstable.
typedef void* (__cdecl* CmallocComtFn)(const char* name, unsigned int size);
static BYTE ZeroDownloadMenuCallPatch[5];	// E8 + rel32, filled in the ctor before install

static void* __cdecl ZeroingDownloadMenuAlloc(const char* name, unsigned int size)
{
	void* p = ((CmallocComtFn)0x004d83b0)(name, size);	// real cmalloc_comt
	if (p && size)
	{
		memset(p, 0, size);
	}
	return p;
}

// Wine 9.0's kernel32 IsBadReadPtr / IsBadWritePtr only catches
// EXCEPTION_ACCESS_VIOLATION (0xC0000005); it does NOT catch
// STATUS_GUARD_PAGE_VIOLATION (0x80000001). When TA's freed GAF pixel
// pointer happens to land on a Wine thread-stack guard page, the
// IsBadReadPtr probe escapes as an unhandled exception and kills the
// process. Wrap the probe in our own __try/__except so EXCEPTION_EXECUTE_HANDLER
// catches both AV and GUARD_PAGE.
static bool SafeIsBadReadPtr(const void* p, size_t n)
{
	if (!p) return true;
	__try
	{
		const volatile unsigned char* b = (const volatile unsigned char*)p;
		for (size_t i = 0; i < n; ++i) (void)b[i];
		return false;
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		return true;
	}
}

static bool SafeIsBadWritePtr(void* p, size_t n)
{
	if (!p) return true;
	__try
	{
		volatile unsigned char* b = (volatile unsigned char*)p;
		for (size_t i = 0; i < n; ++i) b[i] = b[i];
		return false;
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		return true;
	}
}

// ---- Diagnostic ring buffer for 0x4CBED5 crash ----
struct CrashRingEntry {
    uintptr_t  callerEip;
    OFFSCREEN* srcCtx;
    void*      lpSurface;
    int        Width;
    int        Height;
    int        lPitch;
    RECT       srcRect;
    bool       badReadPtr;  // IsBadReadPtr(lpSurface,1) was true at hook time
};
static const int CRASH_RING_SIZE = 64;
static CrashRingEntry g_crashRing[CRASH_RING_SIZE];
static volatile LONG  g_crashRingHead = 0;

// ---- Diagnostic ring buffer for GAF_GetCurrentFramePtr ----
struct GafRingEntry {
    uintptr_t statePtr;   // GAFSpriteState* the caller passed in
    uintptr_t seqPtr;     // GAFSequence* read from state->pSequence
    int       frame;      // state->CurrentFrame at hook entry
    int       frameCount; // seq->Frames (declared frame count); -1 if seq unreadable
    char      seqName[32];// seq->Name (best-effort) — identifies animation
    void*     framePtr;   // *(seq + 0x28 + frame*8) — engine return value (GAFFrame*)
    void*     pixelBits;  // framePtr->PtrFrameBits if framePtr readable; else NULL
    bool      oobFrame;   // frame >= frameCount (out-of-bounds slot read)
    bool      badFramePtr;// SafeIsBadReadPtr(framePtr, sizeof(GAFFrame)) was true
    bool      badPixelBits;// SafeIsBadReadPtr(pixelBits, 1) was true
};
static const int GAF_RING_SIZE = 64;
static GafRingEntry g_gafRing[GAF_RING_SIZE];
static volatile LONG g_gafRingHead = 0;

// ---- Diagnostic ring buffer for DrawCompsiteBuf_Unit AABB clamp ----
// Filled whenever the composite sprite AABB exceeds the 600x600 fixed buffer,
// recording the oversized dimensions and the unit that triggered it.
// This is the primary evidence for confirming the ARMGEO_UPGRADE cargo-chain bug
// (UNITS_BroadcastUnitBuildFinished skips detach for RemoteHuman controller type 3):
//   Option A fix: hook UNITS_BroadcastUnitBuildFinished (0x41B8D0) — after it returns,
//     if builtUnit->+0x86 (BeingTransportedByUnit) is still non-zero, force-call
//     AttachUnitToUnitByPieceIdx(builtUnit, 0, 0xFF, 1) to detach.
//   Option B fix: 2-byte patch at 0x41B957 — extend the controller-type switch to
//     also handle type 3 (Player_RemoteHuman), jumping to the existing detach code
//     at 0x41B990 instead of falling through to the skip at 0x41B9A6.
struct ClampRingEntry {
    int  origWidth;       // new_width  before clamp (from SI at 0x458B87)
    int  origHeight;      // new_height before clamp (from DX at 0x458B87)
    char unitName[32];    // UnitType->Name of the unit being drawn (best-effort)
};
static const int CLAMP_RING_SIZE = 16;
static ClampRingEntry g_clampRing[CLAMP_RING_SIZE];
static volatile LONG  g_clampRingHead = 0;

unsigned int CrashFix004cbed5Addr = 0x4CBE81;
int __stdcall CrashFix004cbed5Proc(PInlineX86StackBuffer X)
{
	uintptr_t ebp = (uintptr_t)X->Ebp;

	OFFSCREEN* srcCtx = *(OFFSCREEN**)(ebp + 0x0C);
	OFFSCREEN* dstCtx = *(OFFSCREEN**)(ebp + 0x08);

	RECT* srcRect = *(RECT**)(ebp + 0x10);
	RECT* dstRect = *(RECT**)(ebp + 0x14);

	bool hasProblem = false;

	// Null pointer checks
	if (!srcCtx || !dstCtx || !srcRect || !dstRect)
		hasProblem = true;

	int srcWidth = 0, srcHeight = 0;
	int dstWidth = 0, dstHeight = 0;

	if (srcRect && dstRect)
	{
		srcWidth = srcRect->right - srcRect->left + 1;
		srcHeight = srcRect->bottom - srcRect->top + 1;
		dstWidth = dstRect->right - dstRect->left + 1;
		dstHeight = dstRect->bottom - dstRect->top + 1;
	}

	// Range checks only if pointers valid
	if (srcCtx && srcRect)
	{
		if (srcWidth > srcCtx->lPitch) hasProblem = true;
		if (srcRect->left < 0 || srcRect->top < 0 ||
			srcRect->right >= srcCtx->Width ||
			srcRect->bottom >= srcCtx->Height)
			hasProblem = true;

		if (!srcCtx->lpSurface) hasProblem = true;
		if (srcCtx->lpSurface && SafeIsBadReadPtr(srcCtx->lpSurface, 1)) hasProblem = true;
		if (srcCtx->lPitch <= 0) hasProblem = true;
	}

	if (dstCtx && dstRect)
	{
		if (dstWidth > dstCtx->lPitch) hasProblem = true;
		if (dstRect->left < 0 || dstRect->top < 0 ||
			dstRect->right > dstCtx->Width ||
			dstRect->bottom > dstCtx->Height)
			hasProblem = true;

		if (!dstCtx->lpSurface) hasProblem = true;
		if (dstCtx->lPitch <= 0) hasProblem = true;
	}

	// Always record into the rotating ring buffer (no disk I/O on happy path).
	{
		LONG slot = InterlockedIncrement(&g_crashRingHead) - 1;
		CrashRingEntry& e = g_crashRing[slot % CRASH_RING_SIZE];
		e.callerEip  = *(uintptr_t*)X->Esp;
		e.srcCtx     = srcCtx;
		e.lpSurface  = srcCtx ? srcCtx->lpSurface : nullptr;
		e.Width      = srcCtx ? srcCtx->Width  : 0;
		e.Height     = srcCtx ? srcCtx->Height : 0;
		e.lPitch     = srcCtx ? srcCtx->lPitch : 0;
		e.srcRect    = (srcRect && !SafeIsBadReadPtr(srcRect, sizeof(RECT))) ? *srcRect : RECT{};
		e.badReadPtr = srcCtx && srcCtx->lpSurface && SafeIsBadReadPtr(srcCtx->lpSurface, 1);
	}

	// If everything is normal, just execute normally, no log file write
	if (!hasProblem)
	{
		return 0;
	}

	// ---- LOGGING ONLY WHEN A PROBLEM EXISTS ----
	FILE* f = fopen("Errorlog.txt", "a");
	if (f)
	{
		fprintf(f, "\n----- CopyScreenContext PROBLEM DETECTED -----\n");
		fprintf(f, "Hook=0x4CBE81  EBP=0x%08X  Resume=0x4CBE86\n",
			(unsigned)ebp);

		fprintf(f, "Pointers: srcCtx=%p dstCtx=%p srcRect=%p dstRect=%p\n",
			srcCtx, dstCtx, srcRect, dstRect);

		if (srcCtx)
			fprintf(f, "SRC CTX: W=%d H=%d pitch=%d surf=%p\n",
				srcCtx->Width, srcCtx->Height,
				srcCtx->lPitch, srcCtx->lpSurface);
		else
			fprintf(f, "SRC CTX: NULL\n");

		if (dstCtx)
			fprintf(f, "DST CTX: W=%d H=%d pitch=%d surf=%p\n",
				dstCtx->Width, dstCtx->Height,
				dstCtx->lPitch, dstCtx->lpSurface);
		else
			fprintf(f, "DST CTX: NULL\n");

		if (srcRect)
			fprintf(f, "SRC RECT: L=%d T=%d R=%d B=%d W=%d H=%d\n",
				srcRect->left, srcRect->top,
				srcRect->right, srcRect->bottom,
				srcWidth, srcHeight);
		else
			fprintf(f, "SRC RECT: NULL\n");

		if (dstRect)
			fprintf(f, "DST RECT: L=%d T=%d R=%d B=%d W=%d H=%d\n",
				dstRect->left, dstRect->top,
				dstRect->right, dstRect->bottom,
				dstWidth, dstHeight);
		else
			fprintf(f, "DST RECT: NULL\n");

		if (srcRect && srcCtx && srcWidth > srcCtx->lPitch)
			fprintf(f, "ERROR: srcWidth (%d) > srcPitch (%d)\n",
				srcWidth, srcCtx->lPitch);

		if (dstRect && dstCtx && dstWidth > dstCtx->lPitch)
			fprintf(f, "ERROR: dstWidth (%d) > dstPitch (%d)\n",
				dstWidth, dstCtx->lPitch);

		if (srcRect && srcCtx &&
			(srcRect->left < 0 || srcRect->top < 0 ||
				srcRect->right >= srcCtx->Width ||
				srcRect->bottom >= srcCtx->Height))
			fprintf(f, "ERROR: srcRect out of bounds\n");

		if (dstRect && dstCtx &&
			(dstRect->left < 0 || dstRect->top < 0 ||
				// occurs frequently with right==Width and bottom==Height but without crashing
				dstRect->right > dstCtx->Width ||
				dstRect->bottom > dstCtx->Height))
			fprintf(f, "ERROR: dstRect out of bounds\n");

		if (srcCtx && !srcCtx->lpSurface)
			fprintf(f, "ERROR: srcCtx->lpSurface is NULL\n");

		if (srcCtx && srcCtx->lpSurface && SafeIsBadReadPtr(srcCtx->lpSurface, 1))
			fprintf(f, "ERROR: srcCtx->lpSurface=%p is NOT readable (freed/unmapped heap)\n",
				srcCtx->lpSurface);

		if (dstCtx && !dstCtx->lpSurface)
			fprintf(f, "ERROR: dstCtx->lpSurface is NULL\n");

		if (srcCtx && srcCtx->lPitch <= 0)
			fprintf(f, "ERROR: srcCtx->lPitch invalid (%d)\n",
				srcCtx->lPitch);

		if (dstCtx && dstCtx->lPitch <= 0)
			fprintf(f, "ERROR: dstCtx->lPitch invalid (%d)\n",
				dstCtx->lPitch);

		uintptr_t* sub_458810_ret_addr = (uintptr_t*)(ebp + 0x148);
		if (*sub_458810_ret_addr == 0x0045AE78)
		{
			UnitStruct** unit = (UnitStruct**)(ebp + 0x120);
			if (unit && *unit && (*unit)->UnitType && (*unit)->UnitType->Name)
			{
				fprintf(f, "Unit=%s\n", (*unit)->UnitType->Name);
			}
			else
			{
				fprintf(f, "Unit=NULL\n");
			}
		}

		fclose(f);
	}

	// Continue execution normally (and allow the crash)
	return 0;
}

// ============================================================================
// Order-state-machine dispatch guard.
//
// MainOrderStateController (0x0043B7C0) and BackgroundOrderStateController
// (0x0043BAD0) dispatch a unit's current order through
//
//     CALL dword ptr [g_COBTable + order->COBHandler_index * 0x19 + 4]
//
// with NO bounds check against g_COBTable_end (0x00512348). COBHandler_index is
// a raw byte, so any recycled / half-freed OrderStruct drives an indirect call
// through whatever lies past the end of the table. Diagnosed from game 189724
// (ProTA 4.9test2, 2026-08-31): EIP ended up on dynmem+0x14353 -- a data address
// -- out of MainOrderStateController, with an empty breadcrumb ring because
// nothing on the order path recorded anything.
//
// We hook the instruction that loads the table base (BEFORE the three argument
// pushes), so ESP is still exactly at the post-prologue level. That makes a
// clean bail-out possible: jumping to the function's own epilogue unwinds the
// frame correctly.
//
//   site 0x0043B865  MOV ECX,[0x00512344]  (6 bytes)  -> epilogue 0x0043BA9C
//                    ESI=OrderStruct*, unit at [Esp+0x18]   (5 POPs + RET 4)
//   site 0x0043BB0F  MOV EDX,[0x00512344]  (6 bytes)  -> epilogue 0x0043BC57
//                    ESI=OrderStruct*, EDI=UnitStruct*      (4 POPs + RET 4)
//   site 0x0043A202  MOV ECX,[0x00512344]  (6 bytes)  -> resume 0x0043A21E
//                    ESI=OrderStruct*, unit at ESI->Unit_ptr
//
// The third site (added 2026-09-15) is UnitScriptingData_CancelOrder's teardown
// dispatch -- the one that re-entered Order_MobileBuild in the 2026-09-14 "venom"
// crash. Without it a re-entrant dispatch appeared as an MBRE breadcrumb with no
// matching "Order dispatch" row, which reads like the two views disagree.
//
// Two things differ from the other sites. Its bail-out is not the epilogue: the
// call here is one optional notification (condition_mask bit 1), so resuming at
// 0x0043A21E leaves the rest of the cancel to run. ESP matches at both addresses
// (the argument pushes are balanced by the handler's RET 0xC). And it does NOT
// stamp g_currentOrderUnit -- it runs nested inside another unit's live handler,
// so stamping would mis-attribute that unit's nanolathe for the rest of the
// outer dispatch.
//
// DEFAULT IS OBSERVE-ONLY -- WE WANT THE CRASH.
// Bailing out would work (the epilogue targets above unwind cleanly, and this
// path writes nothing to game state so there is no new desync surface), but a
// client that survives never produces an ErrorLog and nobody ever sends the
// report in. No crash, no report, no diagnosis. So while we are still hunting
// this bug the guard records everything and then lets the dispatch proceed
// exactly as before, i.e. straight into the crash -- which now arrives with the
// offending order named in the report's "Order dispatch" section and the
// preceding KICK / MBRE breadcrumbs still in the ring.
//
// Flip TDRAW_ORDER_DISPATCH_BAILOUT to 1 once the cause is understood and the
// goal changes from "diagnose" to "protect players". Compile-time only, per the
// no-runtime-switches-on-sim-features rule: a mixed fleet where some clients
// bail and others don't is exactly the kind of divergence that rule exists to
// prevent.
// ============================================================================

#define TDRAW_ORDER_DISPATCH_BAILOUT 0

static const unsigned OrderDispatchGuardMainAddr       = 0x0043b865;
static const unsigned OrderDispatchGuardMainBailout    = 0x0043ba9c;
static const unsigned OrderDispatchGuardBgAddr         = 0x0043bb0f;
static const unsigned OrderDispatchGuardBgBailout      = 0x0043bc57;
// "Bailout" here means "skip the notification call", not "unwind the function".
static const unsigned OrderDispatchGuardTeardownAddr   = 0x0043a202;
static const unsigned OrderDispatchGuardTeardownSkip   = 0x0043a21e;

// Last few dispatches, kept OUTSIDE the breadcrumb ring on purpose: this path
// runs once per order per unit per tick (~10k/s in a big game), which would
// flush the 128-entry ring in a few milliseconds and bury every rare event.
// A tiny dedicated ring costs 6 stores and gives the crash report the one thing
// it most needs -- the order that was being dispatched when we died.
struct OrderDispatchNote
{
	DWORD unit, order, idx, count, handler, tick;
	const char* which;
};
static const int ORDER_DISPATCH_NOTES = 4;
static OrderDispatchNote g_orderDispatchNotes[ORDER_DISPATCH_NOTES];
static volatile LONG     g_orderDispatchHead = 0;
static DWORD             g_orderDispatchRejects = 0;

// A permanently-corrupt order would otherwise re-reject every tick forever.
// Breadcrumbs are cheap and always recorded; only the tdrawlog line is throttled.
static bool OrderDispatchShouldLog(DWORD n)
{
	return n <= 20 || (n % 1000) == 0;
}

// TotalA.exe code range -- a handler_fn outside this is garbage even when the
// index happens to fall inside the table (the recycled-table case).
static const DWORD kTaCodeLo = 0x00401000u;
static const DWORD kTaCodeHi = 0x004fc000u;

// Published for TeamColorNanolathe: during order dispatch the unit whose handler is running is
// the one emitting nanolathe particles, so it can be used directly instead of scanning the whole
// unit array for the nearest unit to the emission point. Stamped with GameTime so a consumer can
// reject it outside the dispatch window rather than reading a stale unit.
DWORD g_currentOrderUnit = 0;
int   g_currentOrderUnitTick = -1;

static int OrderDispatchGuardCommon(PInlineX86StackBuffer buf, DWORD unit,
                                    unsigned bailout, const char* which)
{
	UnitOrdersStruct* order = (UnitOrdersStruct*)buf->Esi;

	// The order pointer itself can already be freed memory. Probe only the 5
	// bytes we are about to read (through COBHandler_index at +4) -- this runs
	// once per order per unit per tick, and SafeIsBadReadPtr is a byte-at-a-time
	// volatile loop, so probing the whole 0x56-byte struct here would cost ~17x
	// more for no benefit. The reject path re-probes in full before it logs the
	// deeper fields.
	const bool readable = order && !SafeIsBadReadPtr(order, 5);

	unsigned idx = 0xFFFFFFFFu, count = 0;
	DWORD handler = 0;
	if (readable)
	{
		const BYTE* begin = (const BYTE*)*COBSciptHandler_Begin;
		const BYTE* end   = (const BYTE*)*COBSciptHandler_End;
		// sizeof(COBHandle) is 0x19 -- tamem.h is inside #pragma pack(1). Spelled
		// out so a stray packing change can't silently re-scale the stride.
		const unsigned kStride = 0x19u;
		count = (begin && end && end > begin) ? (unsigned)((end - begin) / kStride) : 0;
		idx   = order->COBHandler_index;
		if (idx < count)
			handler = *(const DWORD*)(begin + idx * kStride + 4);  // COBHandle::orderFunctionPointer
	}

	// Record the note for EVERY dispatch, good or bad. The whole point of this
	// snapshot is to survive into the crash report, and the dispatch we care
	// about most is the one that is about to kill us -- so it must be the
	// newest entry, not squeezed out by the reject path returning early.
	LONG slot = InterlockedIncrement(&g_orderDispatchHead) - 1;
	OrderDispatchNote& n = g_orderDispatchNotes[slot & (ORDER_DISPATCH_NOTES - 1)];
	n.unit = unit; n.order = (DWORD)order; n.idx = idx; n.count = count;
	n.handler = handler; n.which = which;
	TAdynmemStruct* ta = *(TAdynmemStruct**)0x00511de8;
	n.tick = ta ? (DWORD)ta->GameTime : 0;

	if (readable && idx < count && handler >= kTaCodeLo && handler < kTaCodeHi)
		return 0;                       // normal case: let the dispatch proceed

	++g_orderDispatchRejects;
	CrashTrace_RecordEvent(TRACE_CAT_OBAD, unit, (DWORD)order,
		readable ? (idx | (count << 16)) : 0xFFFFFFFFu, handler);
	if (OrderDispatchShouldLog(g_orderDispatchRejects))
	{
		// Only the first 5 bytes are known-readable, and maybe not even those.
		bool deep = readable && !SafeIsBadReadPtr(order, sizeof(UnitOrdersStruct));
		IDDrawSurface::OutptFmtTxt(
			"[OrderDispatchGuard] %s: BAD dispatch unit=%08X order=%08X readable=%d "
			"COBHandler_index=%d (table has %u) handler=%08X state=%d orderState=%08X "
			"next=%08X tick=%lu (#%u)",
			which, unit, (DWORD)order, (int)readable,
			readable ? (int)idx : -1, count, handler,
			readable ? (int)order->State : -1,
			deep ? order->Order_State : 0xBADBAD00u,
			deep ? (DWORD)order->NextOrder : 0xBADBAD00u,
			(unsigned long)n.tick, g_orderDispatchRejects);
	}

#if TDRAW_ORDER_DISPATCH_BAILOUT
	// Survive instead of crashing: unwind via the function's own epilogue,
	// costing one tick of this unit's order processing. Verified stack-correct
	// (ESP is still at post-prologue level at the hook site), but OFF by default
	// -- see the comment block above for why.
	buf->rtnAddr_Pvoid = (LPVOID)bailout;
	return X86STRACKBUFFERCHANGE;
#else
	(void)bailout;
	return 0;
#endif
}

// Only the two top-level controllers publish the current unit; the teardown site
// is nested inside one of them and must not overwrite the stamp.
static void StampCurrentOrderUnit(DWORD unit)
{
	const TAdynmemStruct* ta = *(TAdynmemStruct**)0x00511de8;
	g_currentOrderUnit = unit;
	g_currentOrderUnitTick = ta ? ta->GameTime : -1;
}

int __stdcall OrderDispatchGuardMainProc(PInlineX86StackBuffer buf)
{
	// MainOrderStateController: unit_ptr is the stdcall arg at [Esp+0x18]
	// (5 pushed regs + return address below it).
	const DWORD* stackTop = (const DWORD*)buf->Esp;
	DWORD unit = (stackTop && !SafeIsBadReadPtr(stackTop, 0x1c)) ? stackTop[6] : 0;
	StampCurrentOrderUnit(unit);
	return OrderDispatchGuardCommon(buf, unit, OrderDispatchGuardMainBailout, "main");
}

int __stdcall OrderDispatchGuardBgProc(PInlineX86StackBuffer buf)
{
	// BackgroundOrderStateController keeps unit_ptr in EDI across the loop.
	StampCurrentOrderUnit(buf->Edi);
	return OrderDispatchGuardCommon(buf, buf->Edi, OrderDispatchGuardBgBailout, "background");
}

int __stdcall OrderDispatchGuardTeardownProc(PInlineX86StackBuffer buf)
{
	// __fastcall, order in ESI since 0x0043A1F2; the unit is order->Unit_ptr, the
	// same value the engine pushes at 0x0043A219. Probe first -- this whole guard
	// exists because the order can be freed memory.
	const UnitOrdersStruct* order = (const UnitOrdersStruct*)buf->Esi;
	DWORD unit = (order && !SafeIsBadReadPtr(order, 0x12)) ? (DWORD)order->Unit_ptr : 0;
	return OrderDispatchGuardCommon(buf, unit, OrderDispatchGuardTeardownSkip, "teardown");
}

// ============================================================================
// Sound instance limiting -- see config.h for why and the measurements behind it.
// ============================================================================
#if SOUND_INSTANCE_LIMIT_MS > 0

static const unsigned kSoundSlots = 512;          // power of two
struct SoundStamp { DWORD key; DWORD ms; };
static SoundStamp g_playStamp[kSoundSlots];
static unsigned g_sndPlayed = 0, g_sndDropped = 0;
static DWORD g_sndLogMs = 0;

static inline unsigned SoundSlot(DWORD key)
{
	key ^= key >> 16; key *= 0x7FEB352Du; key ^= key >> 15;
	return key & (kSoundSlots - 1);
}

// True when this key already fired inside the window, i.e. the caller should suppress.
// Direct-mapped: a colliding key simply refreshes the slot, so the worst case is a missed
// suppression, never a wrongly suppressed sound.
static bool SoundFiredRecently(SoundStamp* table, DWORD key, DWORD windowMs, DWORD now)
{
	SoundStamp& s = table[SoundSlot(key)];
	if (s.key == key && (now - s.ms) < windowMs)
		return true;
	s.key = key;
	s.ms = now;
	return false;
}

static void SoundLimitHeartbeat(DWORD now)
{
	if (now - g_sndLogMs < 30000u)
		return;
	g_sndLogMs = now;
	const unsigned play = g_sndPlayed + g_sndDropped;
	IDDrawSurface::OutptFmtTxt(
		"[SoundLimit] played=%u dropped=%u (%u%% dropped)",
		g_sndPlayed, g_sndDropped, play ? (g_sndDropped * 100u / play) : 0u);
}
#endif

#if SOUND_INSTANCE_LIMIT_MS > 0
// Hooked just past DSoundP_PlayBuffer's prologue (SUB ESP,0x1C + 4 pushes), so the suppress path
// can jump to the function's own early return at 0x004CF5D7 rather than doing stack surgery.
// The two stolen instructions are local-variable stores the early-return path never reads.
// arg1 is SoundEffectsArray[soundId] -- a stable per-sound object, verified in Ghidra at
// 0047F367 (MOV EBX,[EAX+ECX*4+0x33A13]), so it keys the cooldown correctly.
static const unsigned SoundPlayHookAddr  = 0x004cf582;
static const unsigned SoundPlayHookLen   = 8;          // resumes at 0x004CF58A
static const unsigned SoundPlayEarlyRet  = 0x004cf5d7; // XOR EAX,EAX; POP x4; ADD ESP,0x1C; RET 0xC
static const unsigned char SoundPlayBytes[8] = { 0x89, 0x74, 0x24, 0x18, 0x89, 0x6C, 0x24, 0x10 };

int __stdcall SoundInstanceLimitProc(PInlineX86StackBuffer buf)
{
	// SUB ESP,0x1C then 4 pushes => the caller's arguments start at Esp+0x30.
	const DWORD* args = (const DWORD*)(buf->Esp + 0x30);
	const DWORD soundObj = args[0];
	const DWORD now = GetTickCount();

	if (soundObj && SoundFiredRecently(g_playStamp, soundObj, SOUND_INSTANCE_LIMIT_MS, now))
	{
		++g_sndDropped;
		buf->rtnAddr_Pvoid = (LPVOID)SoundPlayEarlyRet;
		return X86STRACKBUFFERCHANGE;
	}
	++g_sndPlayed;
	SoundLimitHeartbeat(now);
	return 0;
}
#endif


// ============================================================================
// Generic crash report — fires for ANY fatal exception that the address-specific
// handlers above don't claim. Captures registers, bytes@EIP, the faulting-memory
// window, an EBP stack walk + raw stack attributed to modules, a TA game-state
// snapshot, and the breadcrumb event ring — the context TA's own 1998 Watcom
// fault handler can't produce. Dedups by faulting EIP (so probe-style first-
// chance AVs don't spam) and skips faults inside our own DLL (SafeIsBadReadPtr
// probes / hook code, which carry their own __except).
// ============================================================================

// ---- General-purpose breadcrumb event ring (public via TAbugfix.h) ----
// Payloads are stored at FULL size in a separate circular arena (not a fixed
// per-entry prefix): each event keeps a (offset,len) into the arena. Recent
// packets retain all their bytes; old payloads recycle when the arena wraps.
struct TraceEvent {
	DWORD seq, cat, a, b, c, d;
	DWORD tid;        // GetCurrentThreadId() of the recording thread
	DWORD payOff;     // monotonic byte offset into g_traceArena (payload start)
	DWORD payLen;     // payload bytes captured (full packet, up to TRACE_PKT_CAP)
};
static const int TRACE_RING_SIZE = 128;                 // power of two
static TraceEvent    g_traceRing[TRACE_RING_SIZE];
static volatile LONG g_traceRingHead = 0;

static const unsigned TRACE_ARENA_BYTES = 0x20000u;     // 128 KB (power of two)
static const unsigned TRACE_PKT_CAP     = 2048u;        // max bytes captured per packet
static BYTE          g_traceArena[TRACE_ARENA_BYTES];
static volatile LONG g_traceArenaHead = 0;              // monotonic byte cursor

static void traceRecord(unsigned cat, unsigned a, unsigned b, unsigned c, unsigned d,
                        const BYTE* payload, unsigned payloadLen)
{
	LONG slot = InterlockedIncrement(&g_traceRingHead) - 1;
	TraceEvent& e = g_traceRing[slot & (TRACE_RING_SIZE - 1)];
	e.seq = (DWORD)slot; e.cat = cat; e.a = a; e.b = b; e.c = c; e.d = d;
	e.tid = GetCurrentThreadId();
	unsigned n = payload ? payloadLen : 0;
	if (n > TRACE_PKT_CAP) n = TRACE_PKT_CAP;
	if (n)
	{
		DWORD off = (DWORD)InterlockedExchangeAdd(&g_traceArenaHead, (LONG)n);
		for (unsigned i = 0; i < n; ++i)
			g_traceArena[(off + i) & (TRACE_ARENA_BYTES - 1)] = payload[i];
		e.payOff = off; e.payLen = n;
	}
	else { e.payOff = 0; e.payLen = 0; }
}

void CrashTrace_RecordEvent(unsigned cat, unsigned a, unsigned b, unsigned c, unsigned d)
{
	traceRecord(cat, a, b, c, d, NULL, 0);
}

// RECV-style: a=fromDpid, b=full size; buf[] holds the first min(buflen,47) bytes.
void CrashTrace_RecordPacket(unsigned cat, unsigned fromDpid, unsigned size,
                             const void* buf, unsigned buflen)
{
	traceRecord(cat, fromDpid, size, 0, 0, (const BYTE*)buf, buflen);
}

// Our own module range, captured at install. Faults here are almost always
// SafeIsBadReadPtr probes; the first-chance one-liner still records them.
static uintptr_t g_selfModBase = 0;
static uintptr_t g_selfModEnd  = 0;

static void CaptureSelfModuleRange()
{
	HMODULE self = NULL;
	if (GetModuleHandleExA(
			GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
			(LPCSTR)&CaptureSelfModuleRange, &self) && self)
	{
		HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, GetCurrentProcessId());
		if (snap != INVALID_HANDLE_VALUE)
		{
			MODULEENTRY32 me; me.dwSize = sizeof(me);
			if (Module32First(snap, &me))
			{
				do {
					if (me.hModule == self)
					{
						g_selfModBase = (uintptr_t)me.modBaseAddr;
						g_selfModEnd  = g_selfModBase + me.modBaseSize;
						break;
					}
				} while (Module32Next(snap, &me));
			}
			CloseHandle(snap);
		}
	}
}

// ---------------------------------------------------------------------------
// Crash-report timestamping.
//
// Errorlog.txt is append-only across runs and has no clock of its own, so a
// CRASHTRACE block on its own can't be placed in time: you can't tell whether
// it killed the process or whether it was a swallowed first-chance probe that
// the run sailed straight past. (Real case: game 188954, where cnc-ddraw's
// SEH-guarded module scan produced a full CRASHTRACE at startup and the player
// then went on to play a 24-minute game and exit cleanly.)
//
// Every block therefore carries wall-clock local time plus process uptime, and
// InstallCrashTrace/ExitProcess bracket the run so a reader can see at a glance
// that play continued after the report. Wall clock is what lines up with
// game_<id>.log; uptime is what survives a machine whose clock is wrong.
// ---------------------------------------------------------------------------
static DWORD  g_crashTraceInstallTick = 0;
static volatile LONG g_crashReportCount = 0;

static void FormatLocalTime(char* buf, size_t cb)
{
	SYSTEMTIME st;
	GetLocalTime(&st);
	_snprintf_s(buf, cb, _TRUNCATE, "%04u-%02u-%02u %02u:%02u:%02u.%03u",
		st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
}

// Milliseconds since InstallCrashTrace(). GetTickCount wraps at 49.7 days;
// unsigned subtraction still yields the correct delta across the wrap.
static DWORD CrashTraceUptimeMs()
{
	return g_crashTraceInstallTick ? (DWORD)(GetTickCount() - g_crashTraceInstallTick) : 0;
}

static void WriteCrashTimestamp(FILE* f)
{
	char when[40];
	FormatLocalTime(when, sizeof(when));
	DWORD ms = CrashTraceUptimeMs();
	fprintf(f, "Time = %s local, %u.%03us after CrashTrace install (report #%ld)\n",
		when, ms / 1000, ms % 1000, (long)InterlockedIncrement(&g_crashReportCount));
}

static const char* ExceptionCodeName(DWORD code)
{
	switch (code) {
		case 0xC0000005: return "ACCESS_VIOLATION";
		case 0xC0000094: return "INT_DIVIDE_BY_ZERO";
		case 0xC0000095: return "INT_OVERFLOW";
		case 0xC000001D: return "ILLEGAL_INSTRUCTION";
		case 0xC0000096: return "PRIV_INSTRUCTION";
		case 0xC00000FD: return "STACK_OVERFLOW";
		case 0xC000008E: return "FLT_DIVIDE_BY_ZERO";
		case 0xC0000409: return "STACK_BUFFER_OVERRUN";
		case 0x0EEDFADE: return "DELPHI_EXCEPTION";
		default:         return "EXCEPTION";
	}
}

static bool IsFatalExceptionCode(DWORD code)
{
	switch (code) {
		// NOTE: STACK_OVERFLOW (0xC00000FD) is deliberately excluded — the report
		// allocates a multi-KB module table + deep fprintf, which would re-fault on
		// an already-exhausted stack. The cheap first-chance one-liner still logs it.
		// NOTE: DELPHI_EXCEPTION (0x0EEDFADE) is deliberately excluded — it's the demo
		// recorder's own language exceptions, raised and caught routinely; logging them
		// first-chance would spam Errorlog.txt with benign Delphi control flow.
		case 0xC0000005: case 0xC0000094: case 0xC0000095:
		case 0xC000001D: case 0xC0000096:
		case 0xC000008E: case 0xC0000409:
			return true;
		default: return false;
	}
}

// Dedup by faulting EIP. Benign cross-thread race (worst case a duplicate
// report); fatal crashes are rare so no lock.
static uintptr_t    g_dumpedEips[32];
static volatile LONG g_dumpedEipCount = 0;
static bool ClaimGenericDump(uintptr_t eip)
{
	LONG n = g_dumpedEipCount;
	if (n >= (LONG)(sizeof(g_dumpedEips) / sizeof(g_dumpedEips[0]))) return false;
	for (LONG i = 0; i < n; ++i) if (g_dumpedEips[i] == eip) return false;
	g_dumpedEips[n] = eip;
	InterlockedIncrement(&g_dumpedEipCount);
	return true;
}

// Minimal module table snapshot for attributing code addresses in the report.
struct ModInfo { uintptr_t base, end; char name[40]; };
static int BuildModuleTable(ModInfo* arr, int maxN)
{
	int count = 0;
	HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, GetCurrentProcessId());
	if (snap == INVALID_HANDLE_VALUE) return 0;
	MODULEENTRY32 me; me.dwSize = sizeof(me);
	if (Module32First(snap, &me))
	{
		do {
			if (count >= maxN) break;
			arr[count].base = (uintptr_t)me.modBaseAddr;
			arr[count].end  = arr[count].base + me.modBaseSize;
			lstrcpynA(arr[count].name, me.szModule, sizeof(arr[count].name));
			++count;
		} while (Module32Next(snap, &me));
	}
	CloseHandle(snap);
	return count;
}
static const char* ModForAddr(const ModInfo* arr, int count, uintptr_t addr)
{
	for (int i = 0; i < count; ++i)
		if (addr >= arr[i].base && addr < arr[i].end) return arr[i].name;
	return "?";
}

static void WriteHexWindow(FILE* f, const char* label, uintptr_t addr, int bytes)
{
	if (!addr || SafeIsBadReadPtr((void*)addr, 1))
	{
		fprintf(f, "%s @%08X: <unreadable>\n", label, (unsigned)addr);
		return;
	}
	fprintf(f, "%s @%08X:", label, (unsigned)addr);
	for (int i = 0; i < bytes; ++i)
	{
		if (SafeIsBadReadPtr((void*)(addr + i), 1)) { fprintf(f, " ??"); continue; }
		fprintf(f, " %02X", *(unsigned char*)(addr + i));
	}
	fprintf(f, "\n");
}

static void WriteStackWalk(FILE* f, DWORD ebp, const ModInfo* mods, int nmods)
{
	fprintf(f, "Stack walk (EBP chain):\n");
	DWORD cur = ebp; int frames = 0;
	for (int i = 0; i < 16 && cur; ++i)
	{
		if (SafeIsBadReadPtr((void*)cur, 8)) break;
		DWORD ret = *(DWORD*)(cur + 4);
		fprintf(f, "  [%2d] ret=%08X (%s) ebp=%08X\n",
			i, ret, ModForAddr(mods, nmods, ret), (unsigned)cur);
		DWORD next = *(DWORD*)cur;
		if (next <= cur) break;   // x86 stack grows down
		cur = next; ++frames;
	}
	if (!frames) fprintf(f, "  (no walkable frames)\n");
}

static void WriteRawStack(FILE* f, DWORD esp, const ModInfo* mods, int nmods, int dwords)
{
	fprintf(f, "Raw stack (ESP=%08X), code-like values flagged:\n", (unsigned)esp);
	for (int i = 0; i < dwords; ++i)
	{
		uintptr_t a = esp + i * 4;
		if (SafeIsBadReadPtr((void*)a, 4)) break;
		DWORD v = *(DWORD*)a;
		const char* m = ModForAddr(mods, nmods, v);
		fprintf(f, "  %08X: %08X%s%s\n", (unsigned)a, v,
			(m[0] != '?') ? "  <- " : "", (m[0] != '?') ? m : "");
	}
}

static void WriteGameStateSnapshot(FILE* f)
{
	fprintf(f, "--- TA game state ---\n");
	if (SafeIsBadReadPtr((void*)0x00511de8, 4)) { fprintf(f, "(TAdynmem ptr unreadable)\n"); return; }
	TAdynmemStruct* ta = *(TAdynmemStruct**)0x00511de8;
	if (!ta || SafeIsBadReadPtr(ta, sizeof(int))) { fprintf(f, "(TAdynmem NULL)\n"); return; }
	if (!SafeIsBadReadPtr(&ta->GameTime, 4))
		fprintf(f, "GameTime=%d  localPlayerId=%d\n", ta->GameTime, (int)ta->LocalHumanPlayer_PlayerID);
	if (!SafeIsBadReadPtr(&ta->GameingState_Ptr, 4) && ta->GameingState_Ptr &&
		!SafeIsBadReadPtr(ta->GameingState_Ptr, 4))
		fprintf(f, "GameingState.State=%d\n", ta->GameingState_Ptr->State);
	for (int i = 0; i < 10; ++i)
	{
		PlayerStruct* p = &ta->Players[i];
		if (SafeIsBadReadPtr(p, sizeof(PlayerStruct))) continue;
		if (!p->PlayerActive) continue;
		fprintf(f, "  P%d num=%d type=%d dpid=%08X units=%d name=%.30s\n",
			i, (int)p->PlayerNum, (int)p->My_PlayerType, p->DirectPlayID,
			(int)p->UnitsNumber, p->Name);
	}
}

// The order that was being dispatched when we died. Kept separate from the
// breadcrumb ring because this path is far too hot to breadcrumb (see the
// OrderDispatchGuard comment block).
static void WriteOrderDispatch(FILE* f)
{
	fprintf(f, "--- Order dispatch (last %d, newest first; %u flagged bad this run) ---\n",
		ORDER_DISPATCH_NOTES, g_orderDispatchRejects);
	LONG head = g_orderDispatchHead;
	bool any = false;
	for (int i = 1; i <= ORDER_DISPATCH_NOTES; ++i)
	{
		const OrderDispatchNote& n = g_orderDispatchNotes[(head - i) & (ORDER_DISPATCH_NOTES - 1)];
		if (!n.order) continue;
		any = true;
		fprintf(f, "  %-10s tick=%-8lu unit=%08X order=%08X idx=%-4d/%-4u handler=%08X%s\n",
			n.which ? n.which : "?", (unsigned long)n.tick,
			n.unit, n.order, (int)n.idx, n.count, n.handler,
			(n.idx == 0xFFFFFFFFu || n.idx >= n.count ||
			 n.handler < kTaCodeLo || n.handler >= kTaCodeHi) ? "   <== BAD" : "");
	}
	if (!any) fprintf(f, "(none)\n");
}

static void WriteTraceRing(FILE* f)
{
	fprintf(f, "--- Breadcrumb ring (last %d events, oldest first) ---\n", TRACE_RING_SIZE);
	LONG head = g_traceRingHead;
	bool any = false;
	for (int i = 0; i < TRACE_RING_SIZE; ++i)
	{
		int idx = (int)((head + i) & (TRACE_RING_SIZE - 1));
		const TraceEvent& e = g_traceRing[idx];
		if (!e.cat) continue;
		any = true;
		if (e.cat == TRACE_CAT_RECV)
		{
			fprintf(f, "  #%lu tid=%lu RECV fromDpid=%08X size=%-5u [",
				(unsigned long)e.seq, (unsigned long)e.tid, e.a, e.b);
			DWORD arenaNow = (DWORD)g_traceArenaHead;
			if (e.payLen && (DWORD)(arenaNow - e.payOff) <= TRACE_ARENA_BYTES)
				for (DWORD j = 0; j < e.payLen; ++j)
					fprintf(f, "%02X ", g_traceArena[(e.payOff + j) & (TRACE_ARENA_BYTES - 1)]);
			else if (e.payLen)
				fprintf(f, "<aged out> ");
			if (e.payLen < e.b) fprintf(f, "... (+%u more)", e.b - e.payLen);
			fprintf(f, "]\n");
		}
		else
		{
			char tag[5] = { (char)(e.cat >> 24), (char)(e.cat >> 16), (char)(e.cat >> 8), (char)e.cat, 0 };
			fprintf(f, "  #%lu tid=%lu %s a=%08X b=%08X c=%08X d=%08X\n",
				(unsigned long)e.seq, (unsigned long)e.tid, tag, e.a, e.b, e.c, e.d);
		}
	}
	if (!any) fprintf(f, "(empty)\n");
}

static void WriteGenericCrashReport(FILE* f, PEXCEPTION_POINTERS ei)
{
	const EXCEPTION_RECORD* er = ei->ExceptionRecord;
	const CONTEXT* ctx = ei->ContextRecord;
	DWORD code = er->ExceptionCode;
	uintptr_t eip = (uintptr_t)er->ExceptionAddress;
	uintptr_t faultAddr = er->NumberParameters >= 2 ? (uintptr_t)er->ExceptionInformation[1] : 0;
	int isWrite = er->NumberParameters >= 1 ? (int)er->ExceptionInformation[0] : -1;

	ModInfo mods[96];
	int nmods = BuildModuleTable(mods, 96);

	fprintf(f, "\n===== CRASHTRACE: %s (0x%08X) at %08X (%s) =====\n",
		ExceptionCodeName(code), code, (unsigned)eip, ModForAddr(mods, nmods, eip));
	WriteCrashTimestamp(f);
	// This is a FIRST-CHANCE report: the VEH runs before any __try/__except in
	// the faulting module gets a look, and we return EXCEPTION_CONTINUE_SEARCH.
	// The process may well survive this. Compare the timestamp above against the
	// "process exiting" line at the end of the run before calling it a crash.
	fprintf(f, "(first-chance report - the process may have handled this and continued)\n");
	// VEH runs on the faulting thread, so this is the thread that crashed
	// (cross-reference against the per-event tid in the breadcrumb ring below).
	fprintf(f, "Faulting thread id = %lu\n", (unsigned long)GetCurrentThreadId());
	if (code == 0xC0000005)
		fprintf(f, "Faulting %s of 0x%08X\n",
			isWrite == 1 ? "write" : isWrite == 0 ? "read" : "access", (unsigned)faultAddr);
	fprintf(f, "EAX=%08X EBX=%08X ECX=%08X EDX=%08X\n", ctx->Eax, ctx->Ebx, ctx->Ecx, ctx->Edx);
	fprintf(f, "ESI=%08X EDI=%08X EBP=%08X ESP=%08X EIP=%08X EFL=%08X\n",
		ctx->Esi, ctx->Edi, ctx->Ebp, ctx->Esp, ctx->Eip, ctx->EFlags);

	WriteHexWindow(f, "bytes@EIP", eip, 16);
	if (faultAddr) WriteHexWindow(f, "bytes@fault", faultAddr, 16);
	WriteStackWalk(f, ctx->Ebp, mods, nmods);
	WriteRawStack(f, ctx->Esp, mods, nmods, 32);
	WriteGameStateSnapshot(f);
	WriteOrderDispatch(f);
	WriteTraceRing(f);

	fprintf(f, "--- modules ---\n");
	for (int i = 0; i < nmods; ++i)
		fprintf(f, "  %08X-%08X %s\n", (unsigned)mods[i].base, (unsigned)mods[i].end, mods[i].name);
	fprintf(f, "===== end CRASHTRACE =====\n");
}

LONG CALLBACK VectoredHandler(
	_In_  PEXCEPTION_POINTERS ExceptionInfo
	)
{
	const DWORD code = ExceptionInfo->ExceptionRecord->ExceptionCode;

	// First-chance AV trace. Logs the first ~16 distinct first-chance access
	// violations seen this run with EIP, faulting addr, and registers, then
	// suppresses further logs to avoid spam if there's a tight crash loop
	// being caught/swallowed somewhere upstream. Always returns control to
	// the SEH chain so existing behaviour is unchanged.
	if (code == EXCEPTION_ACCESS_VIOLATION)
	{
		static volatile LONG s_avSeen = 0;
		LONG n = InterlockedIncrement(&s_avSeen);
		if (n <= 16)
		{
			const CONTEXT* ctx = ExceptionInfo->ContextRecord;
			uintptr_t faultAddr = ExceptionInfo->ExceptionRecord->NumberParameters >= 2
				? ExceptionInfo->ExceptionRecord->ExceptionInformation[1] : 0;
			int isWrite = ExceptionInfo->ExceptionRecord->NumberParameters >= 1
				? (int)ExceptionInfo->ExceptionRecord->ExceptionInformation[0] : -1;
			DWORD elapsed = CrashTraceUptimeMs();
			IDDrawSurface::OutptFmtTxt(
				"[CrashTrace] first-chance AV #%ld t=+%u.%03us at EIP=0x%08X (%s 0x%p) "
				"EAX=%08X ECX=%08X EDX=%08X EBX=%08X ESI=%08X EDI=%08X EBP=%08X ESP=%08X",
				n, elapsed / 1000, elapsed % 1000,
				(unsigned)ExceptionInfo->ExceptionRecord->ExceptionAddress,
				isWrite == 1 ? "write" : isWrite == 0 ? "read" : "?",
				(void*)faultAddr,
				ctx->Eax, ctx->Ecx, ctx->Edx, ctx->Ebx,
				ctx->Esi, ctx->Edi, ctx->Ebp, ctx->Esp);
		}
		else if (n == 17)
		{
			IDDrawSurface::OutptTxt("[CrashTrace] (suppressing further first-chance AV trace)");
		}
	}

	if (ExceptionInfo->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION &&
		(uintptr_t)ExceptionInfo->ExceptionRecord->ExceptionAddress == 0x4CBED5u)
	{
		FILE* f = fopen("Errorlog.txt", "a");
		if (f)
		{
			// --- Crash registers ---
			const CONTEXT* ctx = ExceptionInfo->ContextRecord;
			fprintf(f, "\n===== CRASH AT 0x4CBED5 =====\n");
			WriteCrashTimestamp(f);
			fprintf(f, "Registers: EAX=%08X EBX=%08X ECX=%08X EDX=%08X\n",
				ctx->Eax, ctx->Ebx, ctx->Ecx, ctx->Edx);
			fprintf(f, "           ESI=%08X EDI=%08X EBP=%08X ESP=%08X\n",
				ctx->Esi, ctx->Edi, ctx->Ebp, ctx->Esp);
			fprintf(f, "ESI is the faulting src pixel ptr. "
				"ECX=bytes-remaining-in-scanline, EDX=row-advance-delta.\n");
			fprintf(f, "Effective srcCtx stride = ECX+EDX = %u\n",
				ctx->Ecx + ctx->Edx);

			// --- srcCtx from crash EBP ---
			// CopyScreenContext frame: [EBP+0x0C] = srcCtx*; srcCtx+0x08 = lPitch.
			// (EBP chain above is broken — CopyGafToContext clobbers EBP at 0x4B802C
			//  to hold composite_frame->Top, so we cannot walk further up to UnitStruct.)
			uintptr_t crashEbp = (uintptr_t)ctx->Ebp;
			if (!SafeIsBadReadPtr((void*)(crashEbp + 0x0C), 4))
			{
				OFFSCREEN* srcCtx = *(OFFSCREEN**)(crashEbp + 0x0C);
				if (srcCtx && !SafeIsBadReadPtr(srcCtx, 12))
				{
					fprintf(f, "srcCtx @ %p: W=%d H=%d lPitch=%d surf=%p%s\n",
						(void*)srcCtx,
						srcCtx->Width, srcCtx->Height, srcCtx->lPitch,
						srcCtx->lpSurface,
						srcCtx->lPitch > 600
							? " <-- COMPOSITE OVERFLOW (lPitch>600, fixed buf=600x600)"
							: "");
				}
			}

			// --- AABB clamp ring (primary evidence for composite overflow bug) ---
			// If lPitch>600 entries appear above AND clamp ring shows a unit name here,
			// that unit is the one whose sub-unit cargo chain caused the AABB explosion.
			// A non-empty clamp ring confirms the DrawCompsiteBuf_Unit overflow path.
			// See Options A/B in the ClampRingEntry comment block for the real fix.
			fprintf(f, "\n--- Composite AABB clamp ring (last %d oversized draws) ---\n",
				CLAMP_RING_SIZE);
			bool anyClamp = false;
			LONG clampHead = g_clampRingHead;
			for (int i = 0; i < CLAMP_RING_SIZE; ++i)
			{
				int idx = (int)((clampHead + i) % CLAMP_RING_SIZE);
				const ClampRingEntry& e = g_clampRing[idx];
				if (!e.origWidth) continue;
				anyClamp = true;
				fprintf(f, "[%2d] origW=%d origH=%d unit=%s\n",
					i, e.origWidth, e.origHeight,
					e.unitName[0] ? e.unitName : "(unknown)");
			}
			if (!anyClamp)
				fprintf(f, "(empty — crash was NOT a composite overflow, "
					"see blit/GAF rings below)\n");

			// --- Blit ring buffer ---
			fprintf(f, "\n--- Blit ring buffer (last %d CopyScreenContext calls) ---\n",
				CRASH_RING_SIZE);
			LONG head = g_crashRingHead;
			for (int i = 0; i < CRASH_RING_SIZE; ++i)
			{
				int idx = (int)((head + i) % CRASH_RING_SIZE);
				const CrashRingEntry& e = g_crashRing[idx];
				if (!e.callerEip) continue;
				const char* flag = e.badReadPtr       ? " <-- BAD-READ-PTR"
				                 : e.lPitch > 600     ? " <-- lPitch>600"
				                 :                      "";
				fprintf(f, "[%2d] EIP=%08X src=%p surf=%p W=%d H=%d pitch=%d "
					"rect=(%d,%d,%d,%d)%s\n",
					i, (unsigned)e.callerEip,
					(void*)e.srcCtx, e.lpSurface,
					e.Width, e.Height, e.lPitch,
					e.srcRect.left, e.srcRect.top,
					e.srcRect.right, e.srcRect.bottom,
					flag);
			}

			// --- GAF ↔ Blit cross-reference ---
			// The most recent CrashRingEntry corresponds to the CopyScreenContext
			// call that just crashed. Take its lpSurface and search g_gafRing for
			// any GAF whose framePtr->PtrFrameBits or framePtr address matches —
			// that pinpoints the (seq, frame, name) that produced the freed buffer.
			void* faultSurface = nullptr;
			{
				LONG headForCorr = g_crashRingHead;
				if (headForCorr > 0)
				{
					int idx = (int)((headForCorr - 1) % CRASH_RING_SIZE);
					faultSurface = g_crashRing[idx].lpSurface;
				}
			}
			if (faultSurface)
			{
				fprintf(f, "\n--- GAF correlation for fault surface %p ---\n", faultSurface);
				int matches = 0;
				LONG ghead2 = g_gafRingHead;
				for (int i = 0; i < GAF_RING_SIZE; ++i)
				{
					int idx = (int)((ghead2 + i) % GAF_RING_SIZE);
					const GafRingEntry& e = g_gafRing[idx];
					if (!e.seqPtr && !e.statePtr) continue;
					if (e.pixelBits == faultSurface || e.framePtr == faultSurface)
					{
						fprintf(f, "  MATCH [%2d] seq=%08X name=\"%.32s\" frame=%d/%d "
							"framePtr=%p pixelBits=%p\n",
							i, (unsigned)e.seqPtr, e.seqName,
							e.frame, e.frameCount, e.framePtr, e.pixelBits);
						matches++;
					}
				}
				if (!matches)
					fprintf(f, "  (no GAF ring entry matches — fault surface did not "
						"come from a recent GAF_GetCurrentFramePtr call; check composite "
						"buffer or other surface-producing path)\n");
			}

			// --- GAF ring buffer ---
			fprintf(f, "\n--- GAF frame ptr ring (last %d GAF_GetCurrentFramePtr calls) ---\n",
				GAF_RING_SIZE);
			LONG ghead = g_gafRingHead;
			for (int i = 0; i < GAF_RING_SIZE; ++i)
			{
				int idx = (int)((ghead + i) % GAF_RING_SIZE);
				const GafRingEntry& e = g_gafRing[idx];
				if (!e.seqPtr && !e.statePtr) continue;
				fprintf(f,
					"[%2d] state=%08X seq=%08X name=\"%.32s\" frame=%d/%d framePtr=%p pixelBits=%p%s%s%s\n",
					i,
					(unsigned)e.statePtr,
					(unsigned)e.seqPtr,
					e.seqName,
					e.frame, e.frameCount,
					e.framePtr, e.pixelBits,
					e.oobFrame      ? " <-- OOB-FRAME"     : "",
					e.badFramePtr   ? " <-- BAD-FRAME-PTR" : "",
					e.badPixelBits  ? " <-- BAD-PIXEL-BITS": "");
			}

			fprintf(f, "===== end crash diagnostics =====\n");
			fclose(f);
		}
	}
	// ---- Ballistic projectile divide-by-zero (0x49CF19) ----
	//
	// UNITS_FireProjectile_Ballistic (entry 0x49CDE0), burnblow weapons only:
	//   EBP = MulCos(slot pitch, weaponvelocity)   (0x49CE99)
	//   end time = GameTime + hypot / EBP           (idiv ebp at 0x49CF19)
	// MulCos is 0 for every speed when the pitch is in 0x3FE0-0x405F or 0xBFE0-0xC05F (its table's
	// zero entries). weaponvelocity 0 faults earlier, at 0x49CE6A. BallisticDivZeroGuard prevents
	// this fault where its switch is on; this report covers the builds where it is off.
	else if (ExceptionInfo->ExceptionRecord->ExceptionCode == EXCEPTION_INT_DIVIDE_BY_ZERO &&
		(uintptr_t)ExceptionInfo->ExceptionRecord->ExceptionAddress == 0x49CF19u)
	{
		FILE* f = fopen("Errorlog.txt", "a");
		if (f)
		{
			const CONTEXT* ctx = ExceptionInfo->ContextRecord;
			fprintf(f, "\n===== CRASH AT 0x49CF19: IDIV EBP=0 in UNITS_FireProjectile_Ballistic =====\n");
			fprintf(f, "Registers: EAX=%08X EBX=%08X ECX=%08X EDX=%08X ESI=%08X\n",
				ctx->Eax, ctx->Ebx, ctx->Ecx, ctx->Edx, ctx->Esi);
			fprintf(f, "EAX=horizRange EBX=UnitStruct* ESI=UnitWeapon* EBP=horizSpeedComponent(=0)\n");

			// Firing unit name (EBX = UnitStruct*)
			UnitStruct* pUnit = (UnitStruct*)ctx->Ebx;
			if (pUnit && !SafeIsBadReadPtr(pUnit, 4) &&
				pUnit->UnitType && !SafeIsBadReadPtr(pUnit->UnitType, 4) &&
				pUnit->UnitType->Name && !SafeIsBadReadPtr(pUnit->UnitType->Name, 1))
			{
				fprintf(f, "Firing unit: %s\n", pUnit->UnitType->Name);
			}

			// UnitWeapon fields (ESI = UnitWeapon*)
			uintptr_t pWeaponSlot = (uintptr_t)ctx->Esi;
			if (pWeaponSlot && !SafeIsBadReadPtr((void*)pWeaponSlot, 0x20))
			{
				short elevAngle = *(short*)(pWeaponSlot + 0x18);  // nTrajectoryResult
				fprintf(f, "UnitWeapon.nTrajectoryResult(+0x18) = %d (0x%04X)%s\n",
					(int)elevAngle, (unsigned short)elevAngle,
					(((unsigned short)elevAngle >= 0x3FE0u && (unsigned short)elevAngle <= 0x405Fu) ||
					 ((unsigned short)elevAngle >= 0xBFE0u && (unsigned short)elevAngle <= 0xC05Fu))
						? " <-- in a band where MulCos = 0 (about +/-90deg)"
						: "");

				// Weapon definition (UnitWeapon+0x0C = p_Weapon)
				void* weaponDef = *(void**)(pWeaponSlot + 0x0C);
				if (weaponDef && !SafeIsBadReadPtr(weaponDef, 0x70))
				{
					int muzzleVel = *(int*)((uintptr_t)weaponDef + 0x68);
					fprintf(f, "WeaponDef @%p: muzzleVelocity(+0x68) = %d%s\n",
						weaponDef, muzzleVel,
						muzzleVel == 0
							? " <-- ZERO: weaponvelocity=0 in TDF/FBI (case A)"
							: "");

					// WeaponTypeMask: bit 1 = ballistic, bit 23 = burnblow
					if (!SafeIsBadReadPtr((void*)((uintptr_t)weaponDef + 0x111), 4))
					{
						unsigned flags = *(unsigned*)((uintptr_t)weaponDef + 0x111);
						fprintf(f, "WeaponDef flags(+0x111) = 0x%08X  ballistic(bit1)=%d burnblow(bit23)=%d\n",
							flags, (flags >> 1) & 1, (flags >> 23) & 1);
					}
				}
				else
				{
					fprintf(f, "WeaponDef ptr invalid: %p\n", weaponDef);
				}
			}

			fprintf(f, "===== end crash diagnostics =====\n");
			fclose(f);
		}
	}
	// ---- Generic fallback: any other fatal exception ----
	// Fires once per distinct faulting EIP, skips faults inside our own DLL,
	// and never claims an exception (returns CONTINUE_SEARCH below) so TA's
	// native ErrorLog handler still runs exactly as before.
	else if (IsFatalExceptionCode(code))
	{
		uintptr_t eip = (uintptr_t)ExceptionInfo->ExceptionRecord->ExceptionAddress;
		bool inSelf = (g_selfModBase && eip >= g_selfModBase && eip < g_selfModEnd);
		if (!inSelf && ClaimGenericDump(eip))
		{
			FILE* f = fopen("Errorlog.txt", "a");
			if (f) { WriteGenericCrashReport(f, ExceptionInfo); fclose(f); }
		}
	}

	return EXCEPTION_CONTINUE_SEARCH;
}

// Hook at entry of GAF_GetCurrentFramePtr (0x4B7EE0).
// Engine signature (from Ghidra):
//   GAFFrame* __stdcall GAF_GetCurrentFramePtr(GAFSpriteState* p)
//   - GAFSpriteState: 0x00=CurrentFrame(u16), 0x08=pSequence(GAFSequence*)
//   - returns *(GAFFrame**)((uint8_t*)p->pSequence + 0x28 + p->CurrentFrame*8)
// At function entry (before prolog): [ESP+0]=retaddr, [ESP+4]=GAFSpriteState*.
// (NOTE: an earlier version of this hook treated [ESP+8] as a separate `frame`
// argument — that was wrong; only ONE arg exists. The diagnostic ring was
// recording garbage taken from caller stack noise. Fixed 2026-05-04 after
// crash20260504 where the bogus `frame` value (754) caused the slot deref to
// land on a Wine guard page inside IsBadReadPtr.)
unsigned int GAFGetCurrentFramePtrAddr = 0x4B7EE0;
int __stdcall GAFGetCurrentFramePtrProc(PInlineX86StackBuffer X)
{
	PROFILE_SCOPE("Hook.GAFGetCurrentFramePtr");
	uint8_t* state = *(uint8_t**)(X->Esp + 4);
	if (!state || SafeIsBadReadPtr(state, 0xC))
		return 0;

	int               frame = *(unsigned short*)(state + 0);
	uint8_t*          seq   = *(uint8_t**)      (state + 8);

	if (!seq)
		return 0;

	int frameCount = -1;
	const char* seqName = nullptr;
	if (!SafeIsBadReadPtr(seq, 0x30))
	{
		// GAFSequence: 0x00=Frames(u16), 0x08=Name[32], 0x28=PtrFrameAry[]
		frameCount = *(unsigned short*)(seq + 0);
		seqName    = (const char*)(seq + 8);
	}

	bool oobFrame = (frameCount >= 0 && frame >= frameCount);

	uintptr_t slotAddr = (uintptr_t)seq + 0x28 + (uintptr_t)(unsigned)frame * 8;
	if (SafeIsBadReadPtr((void*)slotAddr, 4))
		return 0;

	// Slot value is GAFFrame* (NOT a pixel buffer pointer — that's at GAFFrame->PtrFrameBits).
	void* framePtr = *(void**)slotAddr;

	// Sentinel values (<= 0xFFFF) — RLE-compressed frames not yet decompressed.
	// CopyGafToContext dispatches to UncompressFrameBits_Gaf instead of blitting.
	if ((uintptr_t)framePtr <= 0xFFFF)
		return 0;

	bool badFramePtr  = SafeIsBadReadPtr(framePtr, sizeof(GAFFrame));
	void* pixelBits   = nullptr;
	bool  badPixelBits = false;
	if (!badFramePtr)
	{
		// GAFFrame->PtrFrameBits at offset 0x10 (per Gaf.h _GAFFrame layout).
		pixelBits = *(void**)((uint8_t*)framePtr + 0x10);
		if (pixelBits && (uintptr_t)pixelBits > 0xFFFF)
			badPixelBits = SafeIsBadReadPtr(pixelBits, 1);
	}

	// Record every entry where framePtr is a real-looking heap value, even when
	// nothing looks bad — gives us the last-good ring history when a crash hits.
	LONG slot = InterlockedIncrement(&g_gafRingHead) - 1;
	GafRingEntry& e = g_gafRing[slot % GAF_RING_SIZE];
	e.statePtr     = (uintptr_t)state;
	e.seqPtr       = (uintptr_t)seq;
	e.frame        = frame;
	e.frameCount   = frameCount;
	e.framePtr     = framePtr;
	e.pixelBits    = pixelBits;
	e.oobFrame     = oobFrame;
	e.badFramePtr  = badFramePtr;
	e.badPixelBits = badPixelBits;
	if (seqName)
	{
		strncpy(e.seqName, seqName, sizeof(e.seqName) - 1);
		e.seqName[sizeof(e.seqName) - 1] = '\0';
	}
	else
	{
		e.seqName[0] = '\0';
	}

	// Bad pointers are captured in the ring buffer above and will be dumped
	// by VectoredHandler if/when a crash actually occurs.  No per-frame log
	// write here — same (state, frame) tuple is hit every render frame and
	// would spam ErrorLog.txt thousands of times before any crash.

	return 0;
}

// Hook at 0x458B87 inside DrawCompsiteBuf_Unit, just before the composite GAFFrame
// header is written with the computed AABB dimensions.
//
// Replaced bytes: 8B 4B 10  = MOV ECX,[EBX+0x10]  (load CompositeBuffer* into ECX)
//                 F7 D8     = NEG EAX              (negate new_left for header storage)
//
// Registers at hook point:
//   SI (low 16 of ESI) = new_width  (right_x - left_x, in screen pixels)
//   DX (low 16 of EDX) = new_height (right_y - top_y,  in screen pixels)
//   EBX = ModelLayer* ; [EBX+0x10] = composite GAFFrame* (allocation is
//     IncreaseCompositeBuf->CurtX * CurtY, originally 600x600 in vanilla TA)
//   EAX = new_left (about to be negated)
//
// The composite pixel+depth buffer is allocated as width*height*2+0x18 bytes
// (allocation site is patched by IncreaseCompositeBuf at 0x458195).  Writing
// new_width/new_height > buffer dimensions into the header causes
// CopyScreenContext to compute row offsets past the end of the allocation → crash.
//
// DEFENSIVE FIX: clamp to the live IncreaseCompositeBuf->CurtX/CurtY so the
// allocation is never overrun.
// REAL FIX (implement when the clamp ring confirms this unit/path):
//   Option A — hook UNITS_BroadcastUnitBuildFinished (0x41B8D0): after it returns,
//     if builtUnit->+0x86 (BeingTransportedByUnit) != 0, call
//     AttachUnitToUnitByPieceIdx(builtUnit, 0, 0xFF, 1) to force-detach.
//   Option B — 2-byte patch at 0x41B957: extend controller-type switch to handle
//     type 3 (Player_RemoteHuman), routing to existing detach code at 0x41B990.
// Original game allocation is 600x600; IncreaseCompositeBuf raises it via
// the X_CompositeBuf / Y_CompositeBuf INI keys (default 1280x1280).  Read
// the live values so the clamp matches the actual buffer rather than
// over-clamping at the original 600.
static const int COMPOSITE_BUF_FALLBACK = 600;
unsigned int CompositeAABBClampAddr = 0x458B87;

// Minimal guard at the SetSessionDesc call site inside HAPINET_updategameinfo.
// Hooks 0x004c98fd (the PUSH before the vtable call). EAX already holds
// &hapi->sessionDesc here, so we simply zero offset +0x34 (lpszPassword).
// The only dplay-related hook left after full revert of the larger experiments.
unsigned int NullLpszPasswordInUpdateGameInfoAddr = 0x004c98fd;

int __stdcall CompositeAABBClampProc(PInlineX86StackBuffer X)
{
	PROFILE_SCOPE("Hook.CompositeAABBClamp");
	int origWidth  = (int)(X->Esi & 0xFFFF);
	int origHeight = (int)(X->Edx & 0xFFFF);

	int widthLimit  = COMPOSITE_BUF_FALLBACK;
	int heightLimit = COMPOSITE_BUF_FALLBACK;
	if (NowCrackLimit && NowCrackLimit->NowIncreaseCompositeBuf)
	{
		widthLimit  = (int)NowCrackLimit->NowIncreaseCompositeBuf->CurtX;
		heightLimit = (int)NowCrackLimit->NowIncreaseCompositeBuf->CurtY;
	}

	bool clamped = false;
	if (origWidth > widthLimit)
	{
		X->Esi = (X->Esi & 0xFFFF0000u) | (unsigned)widthLimit;
		clamped = true;
	}
	if (origHeight > heightLimit)
	{
		X->Edx = (X->Edx & 0xFFFF0000u) | (unsigned)heightLimit;
		clamped = true;
	}

	if (clamped)
	{
		LONG slot = InterlockedIncrement(&g_clampRingHead) - 1;
		ClampRingEntry& e = g_clampRing[slot % CLAMP_RING_SIZE];
		e.origWidth  = origWidth;
		e.origHeight = origHeight;
		e.unitName[0] = '\0';

		// Best-effort unit name lookup.
		// Object3do* is the first arg of DrawCompsiteBuf_Unit, sitting at
		// [ESP+0x8C] or [ESP+0x98] from this point (offset varies by whether
		// the sub-unit loop ran at least one iteration due to a SUB ESP,0xC
		// at 0x458A3B that is not balanced before 0x458B87).
		// Object3do+0x0C = UnitStruct* ; UnitStruct->UnitType->Name = unit name.
		for (int spOff : { 0x8C, 0x98 })
		{
			void** obj3doSlot = (void**)(X->Esp + spOff);
			if (SafeIsBadReadPtr(obj3doSlot, 4)) continue;
			void* obj3do = *obj3doSlot;
			if (!obj3do || SafeIsBadReadPtr(obj3do, 0x10)) continue;

			UnitStruct** unitSlot = (UnitStruct**)((uintptr_t)obj3do + 0x0C);
			if (SafeIsBadReadPtr(unitSlot, 4)) continue;
			UnitStruct* unit = *unitSlot;
			if (!unit || SafeIsBadReadPtr(unit, 4)) continue;
			if (!unit->UnitType || SafeIsBadReadPtr(unit->UnitType, 4)) continue;
			const char* name = unit->UnitType->Name;
			if (!name || SafeIsBadReadPtr(name, 1)) continue;

			strncpy(e.unitName, name, sizeof(e.unitName) - 1);
			e.unitName[sizeof(e.unitName) - 1] = '\0';
			break;
		}
	}

	return 0;
}

// Force lpszPassword = NULL in the desc passed to SetSessionDesc.
// (EAX = &hapi->sessionDesc at the hook point.)
int __stdcall NullLpszPasswordInUpdateGameInfoProc(PInlineX86StackBuffer X)
{
	if (X->Eax)
		*(uintptr_t*)(X->Eax + 0x34) = 0;   // lpszPassword
	return 0;
}


// ---------------------------------------------------------------------------
// MultiplayerPlayerLost @ 0x00450380 reads one slot PAST the end of Player_Ary.
//
// It looks the dying player up by DirectPlayID twice. The first result is
// guarded (index 10 -> NULL); the second is not:
//
//   0045046e  MOV byte ptr [ESP+0xc],0xa       ; not found -> index = 10
//   00450488  LEA ESI,[EDX + ECX*2 + 0x1b63]   ; Player_Ary + 10*0x14B
//   0045048f  TEST ESI,ESI                     ; only catches NULL - never true
//   004504a9  LEA EAX,[ESI + 0x2b]             ; ->Name, out of bounds
//   004504b7  CALL sprintf                     ; "%s %s", garbage name, phrase
//   004504bc  MOV DL,byte ptr [ESI + 0x146]    ; ->colour index, also garbage
//
// So when the owner is already out of the table it announces a departure with a
// name and colour read from whatever follows the array - which is dplayIds, and
// prints as a junk chat line right after "X has been eliminated".
//
// Reachable whenever the player is removed before their last unit deaths are
// dispatched. '.take' now rejects on transfer completion, which makes that the
// normal case rather than a rarity.
//
// __stdcall, arg at [Esp+4] with the prologue not yet run; epilogue is RET 4.
static unsigned int MultiplayerPlayerLostAddr = 0x00450380;

__declspec(naked) void MultiplayerPlayerLostSuppressStub()
{
    __asm { ret 4 }
}

int __stdcall MultiplayerPlayerLostProc(PInlineX86StackBuffer X86StrackBuffer)
{
    const unsigned dpid = *(unsigned*)(X86StrackBuffer->Esp + 4);
    TAdynmemStruct* ta = *(TAdynmemStruct**)0x00511de8;
    if (ta)
    {
        // Same test TA uses: a slot with Controller 0 is not a player.
        for (int i = 0; i < 10; ++i)
            if (ta->Players[i].My_PlayerType != 0 &&
                (unsigned)ta->Players[i].DirectPlayID == dpid)
                return 0;                       // found: let TA announce it
    }
    IDDrawSurface::OutptFmtTxt(
        "[TABugFix] suppressed MultiplayerPlayerLost for unknown dpid %08x"
        " (would have read Player_Ary[10])", dpid);
    X86StrackBuffer->rtnAddr_Pvoid = (LPVOID)&MultiplayerPlayerLostSuppressStub;
    return X86STRACKBUFFERCHANGE;
}


// ---------------------------------------------------------------------------
// Guard: never let TA print a chat line from a packet that is not a chat packet.
//
// Packet_Dispatcher's chat branch prints from PACKET_DATA + 1. PACKET_DATA is a
// fixed staging buffer refilled by getNextPacket(), so that is normally exactly
// the chat subpacket being handled. It stops being true if anything refills the
// buffer between the switch and the call at 0x00455250 - which is what happens
// when one of our own packet handlers sends, re-entering TA's network stack. TA
// then prints the packet that replaced ours, as text.
//
// The handlers no longer send (TakeClaim::OnClaimPacket, VoteReject::OnReceive),
// so this should never fire. It logs when it does: that junk line was the only
// symptom that led us to the re-entrancy, and silently swallowing the next one
// would be worse than printing it.
//
// Tests the STRUCTURE, not the content - the residue is sometimes printable.
static unsigned int NewChatTextGuardAddr = 0x00463ca0;

// NewChatText is __stdcall with four args; skipping it means RET 0x10.
__declspec(naked) void NewChatTextSuppressStub()
{
    __asm { ret 0x10 }
}

int __stdcall NewChatTextGuardProc(PInlineX86StackBuffer X86StrackBuffer)
{
    const DWORD* sp   = (const DWORD*)X86StrackBuffer->Esp;
    const DWORD  ret  = sp[0];
    const char*  text = (const char*)sp[1];

    if (ret != 0x00455255)              // only TA's received-chat branch
        return 0;

    TAdynmemStruct* ta = *(TAdynmemStruct**)0x00511de8;
    const unsigned char* base = ta ? (const unsigned char*)ta->PacketBuffer_p : 0;
    if (!base || IsBadReadPtr(base, 1) ||
        (const void*)text != (const void*)(base + 1) || base[0] == 0x05)
        return 0;

    IDDrawSurface::OutptFmtTxt(
        "[TABugFix] suppressed chat printed from a non-chat packet (base code %02x)",
        base[0]);
    X86StrackBuffer->rtnAddr_Pvoid = (LPVOID)&NewChatTextSuppressStub;
    return X86STRACKBUFFERCHANGE;
}

static const unsigned int ReserveLoopingSoundSlotAddr = 0x004CF5B2;
static const BYTE ReserveLoopingSoundSlotBytes[] = { 0x8B, 0x46, 0x30, 0x8B, 0x4E, 0x2C };
static const DWORD SoundBufferSlotCount = 32; // pBufferSlots_32 has 32 entries.
static const DWORD DSoundPlayLoopingAddr = 0x0051FF48; // Used for DSBPLAY_LOOPING at 0x004CF766.

static int __stdcall ReserveLoopingSoundSlotProc(PInlineX86StackBuffer X86StrackBuffer)
{
	if (!*reinterpret_cast<const DWORD*>(DSoundPlayLoopingAddr))
		return 0;

	const DWORD self = X86StrackBuffer->Esi;
	X86StrackBuffer->Eax = *reinterpret_cast<const DWORD*>(self + 0x30);
	const DWORD maxChannels = *reinterpret_cast<const DWORD*>(self + 0x2C);
	X86StrackBuffer->Ecx = maxChannels > SoundBufferSlotCount
		? SoundBufferSlotCount : maxChannels;
	X86StrackBuffer->rtnAddr_Pvoid = reinterpret_cast<LPVOID>(0x004CF5B8);
	return X86STRACKBUFFERCHANGE;
}

bool SmallMapCameraEnabled()
{
    return SmallMapHooksInstalled;
}

#if LUA_WIDGETS_ENABLE
bool CameraSeesPastMap(const TAdynmemStruct* ta)
{
    return SmallMapHooksInstalled && HasSmallMap(ta);
}
#endif

TABugFixing::TABugFixing ()
{
    // Camera, bounded terrain, fog edges, margins, minimap and input are one guarded
    // installation. A centred origin must never reach the unbounded stock pass.
    bool cameraBoundsMatch = true;
    for (const auto& site : CameraBounds::Sites)
    {
        cameraBoundsMatch = cameraBoundsMatch && CameraBounds::Matches(site,
            reinterpret_cast<const void*>(site.calculation))
            && CameraBounds::MatchesContinuation(site,reinterpret_cast<const void*>(site.continuation));
    }
    for (const auto& site : SmallMapCalls)
        cameraBoundsMatch = cameraBoundsMatch
            && memcmp(reinterpret_cast<const void*>(site.address), site.expected, sizeof(site.expected)) == 0;
    cameraBoundsMatch = cameraBoundsMatch
        && memcmp(reinterpret_cast<const void*>(0x0041CA10u), SmallMapPhaseExpected, sizeof(SmallMapPhaseExpected)) == 0;
    if (cameraBoundsMatch)
    {
        for (unsigned i = 0; i < sizeof(CameraBounds::Sites) / sizeof(CameraBounds::Sites[0]); ++i)
        {
            const auto& site = CameraBounds::Sites[i];
            CameraBounds::BuildTrampoline(CameraBoundsCode[i],
                reinterpret_cast<DWORD>(site.current ? &ClampCurrentCamera : &ClampDesiredCamera),
                site.continuation);
        }
        DWORD oldProtection;
        CameraBounds::BuildTrampoline(SmallMapPhaseCode, reinterpret_cast<DWORD>(&NormalizeSmallMapState),
            0x0041CA16u, SmallMapPhaseExpected, sizeof(SmallMapPhaseExpected));
        if (VirtualProtect(CameraBoundsCode, sizeof(CameraBoundsCode), PAGE_EXECUTE_READWRITE,
            &oldProtection) && VirtualProtect(SmallMapPhaseCode, sizeof(SmallMapPhaseCode),
            PAGE_EXECUTE_READWRITE, &oldProtection))
        {
            const size_t firstCameraHook=m_hooks.size();
            FlushInstructionCache(GetCurrentProcess(), CameraBoundsCode, sizeof(CameraBoundsCode));
            FlushInstructionCache(GetCurrentProcess(), SmallMapPhaseCode, sizeof(SmallMapPhaseCode));
            for (unsigned i = 0; i < sizeof(CameraBounds::Sites) / sizeof(CameraBounds::Sites[0]); ++i)
            {
                const auto& site = CameraBounds::Sites[i];
                const DWORD address = site.calculation;
                m_hooks.push_back(std::make_unique<SingleHook>(address, 6,
                    INLINE_SINGLEJMP, CameraBoundsCode[i]));
                FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(address), 6);
            }
            for (auto& site : SmallMapCalls)
            {
                site.patch[0] = 0xE8;
                const DWORD displacement = reinterpret_cast<DWORD>(site.replacement) - (site.address + 5);
                memcpy(site.patch + 1, &displacement, sizeof(displacement));
                m_hooks.push_back(std::make_unique<SingleHook>(site.address, sizeof(site.patch),
                    INLINE_UNPROTECTEVINMENT, site.patch));
                FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(site.address), sizeof(site.patch));
            }
            m_hooks.push_back(std::make_unique<SingleHook>(0x0041CA10u, sizeof(SmallMapPhaseExpected),
                INLINE_SINGLEJMP, SmallMapPhaseCode));
            FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(0x0041CA10u), sizeof(SmallMapPhaseExpected));
            bool installed=true;
            for(size_t i=firstCameraHook;i<m_hooks.size();++i)
            {
                const SingleHook* hook=m_hooks[i].get();
                installed = installed && memcmp(hook->m_AddrToHook,hook->m_NewBytes_Pbyte,hook->m_LenToModify_Dw)==0;
            }
            if(installed) SmallMapHooksInstalled=true;
            else
            {
                m_hooks.resize(firstCameraHook); // restore every original site on a failed write
                FlushInstructionCache(GetCurrentProcess(),NULL,0);
            }
        }
    }

#if MEX_UPGRADE_ENABLE
    MexUpgrade::SetHooksReady(false);
    if (MexUpgrade::Configured())
    {
        const auto installCall = [this](SmallMapCall& site) {
            const auto* address = reinterpret_cast<const void*>(site.address);
            if (memcmp(address, site.expected, sizeof(site.expected)) != 0) return false;
            site.patch[0] = 0xE8;
            const DWORD displacement = reinterpret_cast<DWORD>(site.replacement) - (site.address + 5);
            memcpy(site.patch + 1, &displacement, sizeof(displacement));
            m_hooks.push_back(std::make_unique<SingleHook>(site.address, sizeof(site.patch),
                INLINE_UNPROTECTEVINMENT, site.patch));
            FlushInstructionCache(GetCurrentProcess(), address, sizeof(site.patch));
            if (memcmp(address, site.patch, sizeof(site.patch)) == 0) return true;
            m_hooks.pop_back();
            FlushInstructionCache(GetCurrentProcess(), address, sizeof(site.patch));
            return false;
        };
        // Both halves are required: never show an upgrade-valid native
        // build preview without the matching reclaim/build dispatcher.
        const size_t firstPreparedHook = m_hooks.size();
        const bool prepared =
            memcmp(reinterpret_cast<const void*>(0x00498F9Du),
                MexPreparedSuccessBytes, sizeof(MexPreparedSuccessBytes)) == 0
            && memcmp(reinterpret_cast<const void*>(0x004990F6u),
                MexPreparedExitBytes, sizeof(MexPreparedExitBytes)) == 0
            && memcmp(reinterpret_cast<const void*>(MexPreparedPreview.address),
                MexPreparedPreview.expected, sizeof(MexPreparedPreview.expected)) == 0
            && memcmp(reinterpret_cast<const void*>(MexPreparedCommand.address),
                MexPreparedCommand.expected, sizeof(MexPreparedCommand.expected)) == 0
            && installCall(MexPreparedPreview) && installCall(MexPreparedCommand);
        if (!prepared)
        {
            m_hooks.resize(firstPreparedHook);
            FlushInstructionCache(GetCurrentProcess(), NULL, 0);
        }
        const bool ready = prepared;
        MexUpgrade::SetHooksReady(ready);
        IDDrawSurface::OutptFmtTxt("[MexUpgrade] hooks prepared=%d", prepared);
        if (!ready)
            IDDrawSurface::OutptTxt("[MexUpgrade] disabled: required native input hooks unavailable");
    }
#endif

    if (memcmp(reinterpret_cast<const void*>(SpacebarTimerCheckAddr),
        SpacebarTimerExpected, sizeof(SpacebarTimerExpected)) == 0)
    {
        *reinterpret_cast<DWORD*>(SpacebarTimerTickAddr) =
            reinterpret_cast<DWORD (__stdcall*)()>(SpacebarTimerClockAddr)();
        m_hooks.push_back(std::make_unique<SingleHook>(SpacebarTimerPatchAddr,
            sizeof(SpacebarTimerPatch), INLINE_UNPROTECTEVINMENT, SpacebarTimerPatch));
        FlushInstructionCache(GetCurrentProcess(),
            reinterpret_cast<const void*>(SpacebarTimerPatchAddr), sizeof(SpacebarTimerPatch));
    }

    if (memcmp(reinterpret_cast<const void*>(MapPreviewCopyCallAddr - 10u),
        MapPreviewCopyContext, sizeof(MapPreviewCopyContext)) == 0)
    {
        MapPreviewCopyCallPatch[0] = 0xE8;
        *reinterpret_cast<DWORD*>(MapPreviewCopyCallPatch + 1) =
            reinterpret_cast<DWORD>(&CopyMapPreviewFrame) - (MapPreviewCopyCallAddr + 5u);
        m_hooks.push_back(std::make_unique<SingleHook>(MapPreviewCopyCallAddr,
            sizeof(MapPreviewCopyCallPatch), INLINE_UNPROTECTEVINMENT, MapPreviewCopyCallPatch));
    }

	MaxUnitID= 0;
	// Unlimited mixing deliberately allows untracked one-shots, but a looping
	// sound needs a tracked slot so TA's stop-all can find it. The old hook at
	// 0x004CF5B8 covered the eviction loop's back-edge target at 0x004CF5BC.
	// This site ends before the comparison and leaves that target untouched.
	// The earlier looping-sound check at 0x004CF590 rules out pinned slots,
	// so TA's existing eviction path still has a non-looping slot to remove.
#if MENU_HUM_TRACKED_LOOPING
	if (memcmp(reinterpret_cast<const void*>(ReserveLoopingSoundSlotAddr),
		ReserveLoopingSoundSlotBytes, sizeof(ReserveLoopingSoundSlotBytes)) == 0)
	{
		m_hooks.push_back(std::make_unique<InlineSingleHook>(ReserveLoopingSoundSlotAddr,
			sizeof(ReserveLoopingSoundSlotBytes), INLINE_5BYTESLAGGERJMP,
			ReserveLoopingSoundSlotProc));
	}
	else
	{
		IDDrawSurface::OutptFmtTxt(
			"[MenuHum] SKIPPED sound hook: bytes at 0x%08X not stock",
			ReserveLoopingSoundSlotAddr);
	}
#endif

	NullUnitDeathVictim= NULL;
	CircleRadius= NULL;
	CrackCd= NULL;
	CrackCd2= NULL;
	CrackCd3= NULL;
	BadModelHunter_ISH= NULL;
	for (int i= 0; i<GUIERRORCOUNT; i++)
	{
		GUIErrorLengthHookAry[i]= NULL;
	}


	CDMusic_TAB= NULL;

	CDMusic_Menu_Pause= NULL;
	CDMusic_Victory_Pause= NULL;

	CDMusic_StopButton= NULL;

	UnitVolumeYequZero= NULL;

	UnitIDOutRange= NULL;

	UnitDeath_BeforeUpdateUI= NULL;

	if (MyConfig->GetIniBool("DisplayModeMinHeight768", FALSE))
	{
		DisplayModeMinHeight768Enum.reset(new SingleHook(DisplayModeMinHeight768EnumAddr, sizeof(DisplayModeMinHeight768EnumBits), INLINE_UNPROTECTEVINMENT, DisplayModeMinHeight768EnumBits));
		DisplayModeMinHeight768Def.reset(new SingleHook(DisplayModeMinHeight768DefAddr, sizeof(DisplayModeMinHeight768DefBits), INLINE_UNPROTECTEVINMENT, DisplayModeMinHeight768DefBits));
		DisplayModeMinHeight768Reg.reset(new InlineSingleHook(DisplayModeMinHeight768RegAddr, 5, INLINE_5BYTESLAGGERJMP, CheckDisplayModeHeightReg));

		DisplayModeMinWidth1024Def.reset(new SingleHook(DisplayModeMinWidth1024DefAddr, sizeof(DisplayModeMinWidth1024DefBits), INLINE_UNPROTECTEVINMENT, DisplayModeMinWidth1024DefBits));
		DisplayModeMinWidth1024Reg.reset(new InlineSingleHook(DisplayModeMinWidth1024RegAddr, 5, INLINE_5BYTESLAGGERJMP, CheckDisplayModeWidthReg));
	}

	SinglePlayerStartButton.reset(new SingleHook(SinglePlayerStartButtonAddr, sizeof(SinglePlayerStartButtonBits), INLINE_UNPROTECTEVINMENT, SinglePlayerStartButtonBits));

	//new SingleHook(EnableClickSnapAddr, sizeof(EnableClickSnapBits), INLINE_UNPROTECTEVINMENT, EnableClickSnapBits);

#if VISIBLE_MAP_DTS
	DrawPlayer11DT.reset(new InlineSingleHook(DrawPlayer11DTAddr, 5, INLINE_5BYTESLAGGERJMP, DrawPlayer11DTProc));
#endif
	//DrawPlayer11DTEnable[0].reset(new SingleHook(DrawPlayer11DTEnableAddrs[0], sizeof(DrawPlayer11DTEnableBits), INLINE_UNPROTECTEVINMENT, DrawPlayer11DTEnableBits));
	//DrawPlayer11DTEnable[1].reset(new SingleHook(DrawPlayer11DTEnableAddrs[1], sizeof(DrawPlayer11DTEnableBits), INLINE_UNPROTECTEVINMENT, DrawPlayer11DTEnableBits));
	//DrawPlayer11DTEnable[2].reset(new SingleHook(DrawPlayer11DTEnableAddrs[2], sizeof(DrawPlayer11DTEnableBits), INLINE_UNPROTECTEVINMENT, DrawPlayer11DTEnableBits));

	NullUnitDeathVictim.reset(new SingleHook ( NullUnitDeathVictimAddr, sizeof(NullUnitDeathVictimBits), INLINE_UNPROTECTEVINMENT, NullUnitDeathVictimBits));

	CircleRadius.reset(new SingleHook ( CircleRadiusAddr, sizeof(CircleRadiusBits), INLINE_UNPROTECTEVINMENT, CircleRadiusBits));

	BadModelHunter_ISH.reset(new InlineSingleHook ( BadModelHunterAddr, 5, INLINE_5BYTESLAGGERJMP, BadModelHunter));

	CrackCd.reset(new SingleHook ( CrackCdAddr, sizeof(CrackCDBits), INLINE_UNPROTECTEVINMENT, CrackCDBits));

	CrackCd2.reset(new SingleHook ( CrackCd2Addr, sizeof(CrackCD2Bits), INLINE_UNPROTECTEVINMENT, CrackCD2Bits));

	CrackCd3.reset(new SingleHook ( CrackCd3Addr, sizeof(CrackCD3Bits), INLINE_UNPROTECTEVINMENT, CrackCD3Bits));
	for (int i= 0; i<GUIERRORCOUNT; i++)
	{
		GUIErrorLengthHookAry[i].reset(new SingleHook ( GUIErrorLengthAry[i], sizeof(GUIErrorLengthBits), INLINE_UNPROTECTEVINMENT, GUIErrorLengthBits));
	}

    LosTypeShouldBeACheatCode.reset(new SingleHook(LosTypeShouldBeACheatCodeAddr, sizeof(LosTypeShouldBeACheatCodeBits), INLINE_UNPROTECTEVINMENT, LosTypeShouldBeACheatCodeBits));

	HMODULE Audiere_hm= GetModuleHandleA ( "audiere.dll");
	CDMusic_TAB= NULL;
	CDMusic_Menu_Pause= NULL;
	CDMusic_Victory_Pause= NULL;
	CDMusic_StopButton= NULL;
	if (NULL!=Audiere_hm)
	{// install music cd hook

		CDMusic_TAB.reset(new SingleHook ( CDMusic_TABAddr, sizeof(CDMusic_TABBits), INLINE_UNPROTECTEVINMENT, CDMusic_TABBits));
		CDMusic_Menu_Pause.reset(new InlineSingleHook ( CDMusic_Menu_PauseAddr, 5, INLINE_5BYTESLAGGERJMP, CDMusic_MenuProc));
		CDMusic_Victory_Pause.reset(new InlineSingleHook ( CDMusic_Victory_PauseAddr, 5, INLINE_5BYTESLAGGERJMP, CDMusic_VictoryProc));

	}

    SavePlayerColor.reset(new InlineSingleHook(SavePlayerColorHookAddr, 5, INLINE_5BYTESLAGGERJMP, SavePlayerColorProc));
    // 6 bytes: the whole MOV EDX,[0x00511de8] - a 5-byte cut would split it.
    MultiplayerPlayerLostGuard.reset(new InlineSingleHook(MultiplayerPlayerLostAddr, 6, INLINE_5BYTESLAGGERJMP, MultiplayerPlayerLostProc));
    // 6 bytes: PUSH EBP / PUSH ESI / MOV ESI,[ESP+0xc]
    // 6 bytes: PUSH EBP / PUSH ESI / MOV ESI,[ESP+0xc]
    NewChatTextGuard.reset(new InlineSingleHook(NewChatTextGuardAddr, 6, INLINE_5BYTESLAGGERJMP, NewChatTextGuardProc));
    RestorePlayerColor.reset(new InlineSingleHook(RestorePlayerColorHookAddr, 5, INLINE_5BYTESLAGGERJMP, RestorePlayerColorProc));
	UnitDeath_BeforeUpdateUI.reset(new InlineSingleHook ( UnitDeath_BeforeUpdateUIAddr, 5, INLINE_5BYTESLAGGERJMP, UnitDeath_BeforeUpdateUI_Proc));
	ResourceStripHeightFix.reset(new InlineSingleHook(ResourceStripHeightFixAddr, 5, INLINE_5BYTESLAGGERJMP, ResourceStripHeightFixProc));

#if PATROLING_CONS_RECLAIM_OR_ASSIST_ENABLE
	PatrolDisableBuildRepair.reset(new InlineSingleHook(PatrolDisableBuildRepairAddr, 5, INLINE_5BYTESLAGGERJMP, PatrolDisableBuildRepairProc));
	PatrolDisableReclaim.reset(new InlineSingleHook(PatrolDisableReclaimAddr, 5, INLINE_5BYTESLAGGERJMP, PatrolDisableReclaimProc));
	VTOLPatrolDisableBuildRepair.reset(new InlineSingleHook(VTOLPatrolDisableBuildRepairAddr, 5, INLINE_5BYTESLAGGERJMP, VTOLPatrolDisableBuildRepairProc));
	VTOLPatrolDisableReclaim.reset(new InlineSingleHook(VTOLPatrolDisableReclaimAddr, 5, INLINE_5BYTESLAGGERJMP, VTOLPatrolDisableReclaimProc));
#endif

	JammingOwnRadar.reset(new InlineSingleHook(JammingOwnRadarAddr, 5, INLINE_5BYTESLAGGERJMP, JammingOwnRadarProc));
	KeepOnReclaimPreparedOrder.reset(new InlineSingleHook(KeepOnReclaimPreparedOrderAddr, 5, INLINE_5BYTESLAGGERJMP, KeepOnReclaimPreparedOrderProc));
#if !COMMANDER_INITIAL_SYNC_ENABLE
	GhostComFix.reset(new InlineSingleHook(GhostComFixAddr, 5, INLINE_5BYTESLAGGERJMP, GhostComFixProc));
	GhostComFixAssist.reset(new InlineSingleHook(GhostComFixAssistAddr, 5, INLINE_5BYTESLAGGERJMP, GhostComFixAssistProc));
#endif
	FixFactoryExplosionsAssignUnitId.reset(new InlineSingleHook(FixFactoryExplosionsAssignUnitIdAddr, 5, INLINE_5BYTESLAGGERJMP, FixFactoryExplosionsAssignUnitIdProc));
	FixFactoryExplosionsRecycleUnitId.reset(new InlineSingleHook(FixFactoryExplosionsRecycleUnitIdAddr, 5, INLINE_5BYTESLAGGERJMP, FixFactoryExplosionsRecycleUnitIdProc));
	HostDoesntLeave.reset(new InlineSingleHook(PutDeadHostInWatchModeAddr, 5, INLINE_5BYTESLAGGERJMP, PutDeadHostInWatchModeProc));
	JunkYardmapFix.reset(new InlineSingleHook(JunkYardmapFixAddr, 5, INLINE_5BYTESLAGGERJMP, JunkYardmapFixProc));
	// 6 bytes each: MOV ECX/EDX,[0x00512344] -- a whole instruction, and it sits
	// before the dispatch's argument pushes so the bail-out is stack-correct.
	OrderDispatchGuardMain.reset(new InlineSingleHook(
		OrderDispatchGuardMainAddr, 6, INLINE_5BYTESLAGGERJMP, OrderDispatchGuardMainProc));
	OrderDispatchGuardBackground.reset(new InlineSingleHook(
		OrderDispatchGuardBgAddr, 6, INLINE_5BYTESLAGGERJMP, OrderDispatchGuardBgProc));
	// Same 6-byte MOV ECX,[0x00512344]; nothing branches into those bytes (the
	// JZ at 0x0043A200 targets 0x0043A21E, past the end of the patch).
	OrderDispatchGuardTeardown.reset(new InlineSingleHook(
		OrderDispatchGuardTeardownAddr, 6, INLINE_5BYTESLAGGERJMP, OrderDispatchGuardTeardownProc));
#if SOUND_INSTANCE_LIMIT_MS > 0
	if (memcmp((const void*)SoundPlayHookAddr, SoundPlayBytes, SoundPlayHookLen) == 0)
	{
		SoundInstanceLimit.reset(new InlineSingleHook(
			SoundPlayHookAddr, SoundPlayHookLen, INLINE_5BYTESLAGGERJMP, SoundInstanceLimitProc));
	}
	else
	{
		IDDrawSurface::OutptFmtTxt("[SoundLimit] SKIPPED play hook: bytes at 0x%08X not stock", SoundPlayHookAddr);
	}
#endif
#if SOUND_INSTANCE_LIMIT_MS > 0
	IDDrawSurface::OutptFmtTxt("[SoundLimit] installed: playback=%dms", SOUND_INSTANCE_LIMIT_MS);
#endif

	IDDrawSurface::OutptFmtTxt(
		"[OrderDispatchGuard] installed at 0x%08X (main), 0x%08X (background) and "
		"0x%08X (teardown): COBHandler_index + handler_fn checked, OBSERVE-ONLY (bailout=%d)",
		OrderDispatchGuardMainAddr, OrderDispatchGuardBgAddr, OrderDispatchGuardTeardownAddr,
		TDRAW_ORDER_DISPATCH_BAILOUT);
	CanBuildArrayBufferOverrunFix.reset(new SingleHook(CanBuildArrayBufferOverrunFixAddr, sizeof(CanBuildArrayBufferOverrunFixBytes), INLINE_UNPROTECTEVINMENT, CanBuildArrayBufferOverrunFixBytes));
	if (memcmp(reinterpret_cast<const void*>(AntiNukeTargetSearchAddr),
		AntiNukeTargetSearchExpected, sizeof(AntiNukeTargetSearchExpected)) == 0)
	{
		AntiNukeTargetSearchPatch[0] = 0xE9;
		*reinterpret_cast<DWORD*>(AntiNukeTargetSearchPatch + 1) =
			reinterpret_cast<DWORD>(&FindAntiNukeTargetCircular) - (AntiNukeTargetSearchAddr + 5u);
		m_hooks.push_back(std::make_unique<SingleHook>(AntiNukeTargetSearchAddr,
			sizeof(AntiNukeTargetSearchPatch), INLINE_UNPROTECTEVINMENT, AntiNukeTargetSearchPatch));
	}
	else
	{
		IDDrawSurface::OutptTxt("[AntiNukeCoverage] target-search entry did not match; circular coverage fix skipped");
	}
	if (memcmp(reinterpret_cast<const void*>(AntiNukeMinimapCoverageAdjustAddr),
		AntiNukeMinimapCoverageAdjustExpected, sizeof(AntiNukeMinimapCoverageAdjustExpected)) == 0)
	{
		m_hooks.push_back(std::make_unique<SingleHook>(AntiNukeMinimapCoverageAdjustAddr,
			sizeof(AntiNukeMinimapCoverageAdjustPatch), INLINE_UNPROTECTEVINMENT,
			AntiNukeMinimapCoverageAdjustPatch));
	}
	else
	{
		IDDrawSurface::OutptTxt("[AntiNukeCoverage] minimap radius adjustment did not match; minimap coverage fix skipped");
	}
#if AI_COMMANDER_KEEPS_ORDERS_ENABLE
	if (memcmp(reinterpret_cast<const void*>(AiCommanderKeepsOrdersCheckAddr),
		AiCommanderKeepsOrdersExpected, sizeof(AiCommanderKeepsOrdersExpected)) == 0)
	{
		m_hooks.push_back(std::make_unique<SingleHook>(AiCommanderKeepsOrdersPatchAddr,
			sizeof(AiCommanderKeepsOrdersPatch), INLINE_UNPROTECTEVINMENT,
			AiCommanderKeepsOrdersPatch));
	}
	else if (memcmp(reinterpret_cast<const void*>(AiCommanderKeepsOrdersPatchAddr),
		AiCommanderKeepsOrdersPatch, sizeof(AiCommanderKeepsOrdersPatch)) != 0)
	{
		IDDrawSurface::OutptFmtTxt("[AiCommanderKeepsOrders] bytes at 0x%08X not stock; patch skipped",
			AiCommanderKeepsOrdersCheckAddr);
	}
#endif
	// Redirect the cmalloc_comt CALL at 0x42dd74 to ZeroingDownloadMenuAlloc (see comment at its definition).
	ZeroDownloadMenuCallPatch[0] = 0xE8;
	*(DWORD*)(ZeroDownloadMenuCallPatch + 1) = (DWORD)((BYTE*)&ZeroingDownloadMenuAlloc - (0x42dd74 + 5));
	m_hooks.push_back(std::make_unique<SingleHook>(0x42dd74u, sizeof(ZeroDownloadMenuCallPatch), INLINE_UNPROTECTEVINMENT, ZeroDownloadMenuCallPatch));

#if WIND_SPEED_SYNC
	WindSpeedSync.reset(new InlineSingleHook(WindSpeedSyncAddr, 5, INLINE_5BYTESLAGGERJMP, WindSpeedSyncProc));
#endif

	//NetworkRawReceiveLog.reset(new InlineSingleHook(NetworkRawReceiveLogAddr, 5, INLINE_5BYTESLAGGERJMP, NetworkRawReceiveLogProc));
	//NetworkDispatchLog.reset(new InlineSingleHook(NetworkDispatchLogAddr, 5, INLINE_5BYTESLAGGERJMP, NetworkDispatchLogProc));
	//m_hooks.push_back(std::make_unique<InlineSingleHook>(LogTrace1Addr, 5, INLINE_5BYTESLAGGERJMP, LogTrace1Proc));
	m_hooks.push_back(std::make_unique<InlineSingleHook>(RemoveSharedResourcesFromTotalAddr, 5, INLINE_5BYTESLAGGERJMP, RemoveSharedResourcesFromTotalProc));
	m_hooks.push_back(std::make_unique<InlineSingleHook>(MultiplayerVictorySoundAddr, 5, INLINE_5BYTESLAGGERJMP, MultiplayerVictorySoundProc));

#if FIXED_POSN_GUARDING_CONS_ENABLE
	m_hooks.push_back(std::make_unique<InlineSingleHook>(FixedPositionGuardingConsAddr, 5, INLINE_5BYTESLAGGERJMP, FixedPositionGuardingConsProc));
#endif

	m_hooks.push_back(std::make_unique<InlineSingleHook>(CrashFix004cbed5Addr, 5, INLINE_5BYTESLAGGERJMP, CrashFix004cbed5Proc));
	m_hooks.push_back(std::make_unique<InlineSingleHook>(GAFGetCurrentFramePtrAddr, 5, INLINE_5BYTESLAGGERJMP, GAFGetCurrentFramePtrProc));
	gafFrameDiagnostic = m_hooks.back().get();
	m_hooks.push_back(std::make_unique<InlineSingleHook>(CompositeAABBClampAddr, 5, INLINE_5BYTESLAGGERJMP, CompositeAABBClampProc));

	// Minimal SetSessionDesc guard (see comment on NullLpszPasswordInUpdateGameInfoAddr).
	m_hooks.push_back(std::make_unique<InlineSingleHook>(NullLpszPasswordInUpdateGameInfoAddr, 5, INLINE_5BYTESLAGGERJMP, NullLpszPasswordInUpdateGameInfoProc));

	// Start the crash-report clock here rather than in InstallCrashTrace():
	// the VEH goes live now, so a report can be written before that runs.
	g_crashTraceInstallTick = GetTickCount();
	AddVectoredExceptionHandler ( TRUE, VectoredHandler );
}

TABugFixing::~TABugFixing ()
{
	RemoveVectoredExceptionHandler  ( VectoredHandler);
}


BOOL TABugFixing::AntiCheat (void)
{
	// Sync "+now Film Chris Include Reload Assert" back-door (which flips
	// SoftwareDebugMode bit 2 unilaterally at TotalA.exe:0x00416e90) with
	// the canonical IsCheating flag so the cross-player ChallengeResponse
	// hash sees a single source of truth across all game modes.
	//
	// Single-player campaign: force IsCheating on so every developer cheat
	// is available. Campaign has no ChallengeResponse partner so there's
	// nothing to desync.

	TAdynmemStruct* taPtr = *TAmainStruct_PtrPtr;
	GameingState* gameingState = taPtr->GameingState_Ptr;
	if (gameingState && gameingState->State == gameingstate::CAMPAIGN)
	{
		*IsCheating = TRUE;
	}

	if (TRUE==*IsCheating)
	{
		taPtr->SoftwareDebugMode|= 2;
	}
	else
	{
		taPtr->SoftwareDebugMode= (taPtr->SoftwareDebugMode)& (~ 2);
	}

	return TRUE;
}



// ============================================================================
// Crash-trace diagnostics.
//
// Targets the "instant return to desktop" failure mode where:
//   - WER doesn't write a dump (no unhandled exception escaped the process)
//   - TA's own crash logger never runs (no ErrorLog.txt entry is appended)
//   - The process simply vanishes from the desktop.
//
// The only paths that can produce that signature on Win32 are:
//   1. ExitProcess / RtlExitUserProcess called explicitly from any DLL.
//   2. TerminateProcess(GetCurrentProcess(), …) from any thread.
//   3. CRT _invalid_parameter_handler killing the process before TA's
//      top-level filter sees the exception.
//   4. abort()/SIGABRT taking the default action and calling ExitProcess.
// We instrument all four to land breadcrumbs in tdrawlog.txt before the
// process dies. Combined with the first-chance AV trace at the top of
// VectoredHandler, that covers basically every termination path.
// ============================================================================

static std::unique_ptr<InlineSingleHook> s_exitProcessHook;
static std::unique_ptr<InlineSingleHook> s_terminateProcessHook;

static void DumpStackForCrashTrace(DWORD ebp, DWORD esp)
{
	int frames = 0;
	DWORD curEbp = ebp;
	for (int i = 0; i < 8 && curEbp; ++i)
	{
		if (SafeIsBadReadPtr((void*)curEbp, 8)) break;
		DWORD retAddr = *(DWORD*)(curEbp + 4);
		IDDrawSurface::OutptFmtTxt("[CrashTrace]   frame[%d] ret=0x%08X ebp=0x%08X",
			i, retAddr, curEbp);
		DWORD nextEbp = *(DWORD*)curEbp;
		if (nextEbp <= curEbp) break;  // sanity: x86 stack grows down
		curEbp = nextEbp;
		++frames;
	}
	if (frames == 0)
	{
		IDDrawSurface::OutptFmtTxt("[CrashTrace]   (no walkable frames; ESP=0x%08X EBP=0x%08X)",
			esp, ebp);
	}
}

// Close the bracket opened by any CRASHTRACE block written this run, so
// Errorlog.txt answers "did the process survive it?" on its own. Only emitted
// when a report was actually written — otherwise every launch would append a
// line to a file that already carries the VerCheck hash dumps.
static void NoteProcessExitInErrorlog(const char* how, UINT exitCode)
{
	if (g_crashReportCount <= 0) return;
	static volatile LONG s_noted = 0;
	if (InterlockedExchange(&s_noted, 1)) return;   // first exit path wins

	FILE* f = fopen("Errorlog.txt", "a");
	if (!f) return;
	char when[40];
	FormatLocalTime(when, sizeof(when));
	DWORD ms = CrashTraceUptimeMs();
	fprintf(f, "\n===== CRASHTRACE: process exiting via %s(0x%X) at %s local, "
		"%u.%03us after CrashTrace install; %ld report(s) written this run =====\n",
		how, exitCode, when, ms / 1000, ms % 1000, (long)g_crashReportCount);
	fclose(f);
}

// __stdcall ExitProcess(UINT exitCode). At entry: [ESP]=retaddr, [ESP+4]=exitCode.
static int __stdcall ExitProcessHookProc(PInlineX86StackBuffer X)
{
	if (!X) return 0;
	UINT  exitCode = *(UINT*)(X->Esp + 4);
	DWORD retAddr  = *(DWORD*)X->Esp;
	IDDrawSurface::OutptFmtTxt("[CrashTrace] ExitProcess(0x%X) called from 0x%08X",
		exitCode, retAddr);
	DumpStackForCrashTrace(X->Ebp, X->Esp);
	NoteProcessExitInErrorlog("ExitProcess", exitCode);
	return 0;
}

// __stdcall TerminateProcess(HANDLE hProcess, UINT exitCode).
// Self-termination is the dangerous case; cross-process Terminate is benign
// for our diagnostic purposes but we log it too to keep things simple.
static int __stdcall TerminateProcessHookProc(PInlineX86StackBuffer X)
{
	if (!X) return 0;
	HANDLE hProc    = *(HANDLE*)(X->Esp + 4);
	UINT   exitCode = *(UINT*)(X->Esp + 8);
	DWORD  retAddr  = *(DWORD*)X->Esp;
	const bool isSelf = (hProc == GetCurrentProcess()
		|| hProc == (HANDLE)(LONG_PTR)-1);
	IDDrawSurface::OutptFmtTxt("[CrashTrace] TerminateProcess(hProc=%p%s, code=0x%X) from 0x%08X",
		hProc, isSelf ? " [SELF]" : "", exitCode, retAddr);
	if (isSelf)
	{
		DumpStackForCrashTrace(X->Ebp, X->Esp);
		NoteProcessExitInErrorlog("TerminateProcess", exitCode);
	}
	return 0;
}

static void __cdecl OurInvalidParameterHandler(
	const wchar_t* expression, const wchar_t* function,
	const wchar_t* file, unsigned int line, uintptr_t)
{
	char expBuf[128] = "(null)";
	char funBuf[128] = "(null)";
	char fileBuf[260] = "(null)";
	if (expression) wcstombs_s(NULL, expBuf, expression, _TRUNCATE);
	if (function)   wcstombs_s(NULL, funBuf, function,   _TRUNCATE);
	if (file)       wcstombs_s(NULL, fileBuf, file,      _TRUNCATE);
	IDDrawSurface::OutptFmtTxt("[CrashTrace] _invalid_parameter_handler: '%s' in %s @ %s:%u",
		expBuf, funBuf, fileBuf, line);
	// Don't terminate. CRT default would call abort()/_exit which we
	// hook below — let the trail accumulate naturally.
}

static void __cdecl OurAbortHandler(int sig)
{
	IDDrawSurface::OutptFmtTxt("[CrashTrace] SIGABRT received (sig=%d)", sig);
	// Re-raise with the default handler so CRT's normal abort behaviour
	// proceeds and our ExitProcess hook picks it up.
	signal(SIGABRT, SIG_DFL);
	raise(SIGABRT);
}

// Walk the process module list at install time and log each DLL's base +
// size. Lets us match an ExitProcess "called from 0xADDR" line back to a
// specific module after the fact — the address itself is otherwise just
// a number from a process that's already gone by the time we look.
static void LogLoadedModules()
{
	HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, GetCurrentProcessId());
	if (snap == INVALID_HANDLE_VALUE) return;
	MODULEENTRY32 me;
	me.dwSize = sizeof(me);
	if (Module32First(snap, &me))
	{
		do {
			IDDrawSurface::OutptFmtTxt("[CrashTrace] module 0x%08X-0x%08X %s",
				(unsigned)(uintptr_t)me.modBaseAddr,
				(unsigned)(uintptr_t)me.modBaseAddr + me.modBaseSize,
				me.szModule);
		} while (Module32Next(snap, &me));
	}
	CloseHandle(snap);
}

void InstallCrashTrace()
{
	// Normally already set by the TABugFixing ctor (which arms the VEH); this
	// covers the case where InstallCrashTrace is reached without it.
	if (!g_crashTraceInstallTick) g_crashTraceInstallTick = GetTickCount();
	LogLoadedModules();
	CaptureSelfModuleRange();

	HMODULE kernel32 = GetModuleHandleA("kernel32.dll");
	if (kernel32)
	{
		FARPROC exitProc = GetProcAddress(kernel32, "ExitProcess");
		FARPROC termProc = GetProcAddress(kernel32, "TerminateProcess");
		if (exitProc)
		{
			s_exitProcessHook.reset(new InlineSingleHook(
				(unsigned)(uintptr_t)exitProc, 5, INLINE_5BYTESLAGGERJMP,
				ExitProcessHookProc));
		}
		if (termProc)
		{
			s_terminateProcessHook.reset(new InlineSingleHook(
				(unsigned)(uintptr_t)termProc, 5, INLINE_5BYTESLAGGERJMP,
				TerminateProcessHookProc));
		}
	}

	_set_invalid_parameter_handler(OurInvalidParameterHandler);
	signal(SIGABRT, OurAbortHandler);

	// tdrawlog.txt has no clock of its own; this one line anchors the whole
	// file to wall time, and every later CrashTrace line carries t=+<elapsed>.
	{
		char when[40];
		FormatLocalTime(when, sizeof(when));
		IDDrawSurface::OutptFmtTxt(
			"[CrashTrace] installed (ExitProcess + TerminateProcess + CRT + first-chance AV) at %s local",
			when);
	}
}

void LogToErrorlog (LPSTR Str)
{
	HANDLE file = CreateFileA("ErrorLog.txt", GENERIC_WRITE, 0, NULL, OPEN_ALWAYS	, 0, NULL);
	DWORD tempWritten;
	SetFilePointer ( file, 0, 0, FILE_END);
	WriteFile ( file, Str, strlen(Str), &tempWritten, NULL);
	WriteFile ( file, "\r\n", 2, &tempWritten, NULL);

	CloseHandle ( file);
}
/*
.text:00458C5A 078 C1 E9 02                                                        shr     ecx, 2          ; let's add a check in here, if  ecx is bigger than 600*600
	.text:00458C5D 078 F3 AB                                                           rep stosd               ; init the CompositeBuffer as background*/

int __stdcall BadModelHunter (PInlineX86StackBuffer X86StrackBuffer)
{
	OFFSCREEN * Offscreen_p= (OFFSCREEN *)(X86StrackBuffer->Esp+ 0x48);
	if ((600<(Offscreen_p->Width))
		||(600<(Offscreen_p->Height)))
	{// record thsi shit.
		Object3doStruct * Obj_ptr=  *(Object3doStruct * *)(X86StrackBuffer->Esp+ 0x68+ 0x10+ 0x8);

		LogToErrorlog ( "\r\n===============================\r\n");
		LogToErrorlog ( "Erroneous unit model :");
		LogToErrorlog ( "Bad Unit ID:");
		LogToErrorlog ( Obj_ptr->ThisUnit->UnitType->Name);
		LogToErrorlog ( "Bad Unit Name:");
		LogToErrorlog ( Obj_ptr->ThisUnit->UnitType->UnitName);
		LogToErrorlog ( "Bad Unit Description:");
		LogToErrorlog ( Obj_ptr->ThisUnit->UnitType->UnitDescription);
		LogToErrorlog ( "Bad Unit ObjectName:");
		LogToErrorlog ( Obj_ptr->ThisUnit->UnitType->ObjectName);

		LogToErrorlog ( "\r\n===============================\r\n");

		SendText("Warning! Error detected and posted to ErrorLog.txt (in your TA Path).\r\nPlease forward along with your game's recording to Report-Bugs via our Discord site.\r\nNote units on screen and click OK to remove this message", 1);

		X86StrackBuffer->Edi= *(DWORD *)(X86StrackBuffer->Esp);

		X86StrackBuffer->Esi= *(DWORD *)(X86StrackBuffer->Esp+ 4);

		X86StrackBuffer->Ebp= *(DWORD *)(X86StrackBuffer->Esp+ 8);

		X86StrackBuffer->Ebx= *(DWORD *)(X86StrackBuffer->Esp+ 0xc);

		X86StrackBuffer->Esp= X86StrackBuffer->Esp+ 4+ 4+ 4+ 4+ 0x68+ 4+ 8;

		X86StrackBuffer->rtnAddr_Pvoid= (LPVOID)SafeModelAddr;

		return X86STRACKBUFFERCHANGE;
		//rtn to 	
	}
	return 0;
}

int __stdcall CDMusic_MenuProc (PInlineX86StackBuffer X86StrackBuffer)
{
	if (1==*(DWORD * )(X86StrackBuffer->Esp+ 4))
	{
		PauseCDMusic ( );
	}

	return 0;
}

int __stdcall CDMusic_VictoryProc (PInlineX86StackBuffer X86StrackBuffer)
{
	PauseCDMusic ( );
	return 0;
}


int __stdcall UnitVolumeYequZero_Proc (PInlineX86StackBuffer X86StrackBuffer)
{
	if (0==((UnitStruct *)X86StrackBuffer->Edx)->Turn.Y)
	{
		//CalcUnitTurn ( (UnitStruct *)X86StrackBuffer->Edx);
		((UnitStruct *)X86StrackBuffer->Edx)->Turn.Y= 1;
	}

	return 0;
}



int __stdcall UnitIDOutRange_Proc (PInlineX86StackBuffer X86StrackBuffer)
{
	if (((DWORD)X86StrackBuffer->myInlineHookClass_Pish->ParamOfHook)<(0xffff& X86StrackBuffer->Eax))
	{
		X86StrackBuffer->rtnAddr_Pvoid= (LPVOID)UnitIDOutRangeRtn;

		return X86STRACKBUFFERCHANGE;
	}
	return 0;
}


int __stdcall UnitDeath_BeforeUpdateUI_Proc  (PInlineX86StackBuffer X86StrackBuffer)
{
	if (ordertype::STOP!=(*TAmainStruct_PtrPtr)->PrepareOrder_Type)
	{//
		(*TAmainStruct_PtrPtr)->PrepareOrder_Type= ordertype::STOP;
	}

	return 0;
}


int __stdcall EnterProc  (PInlineX86StackBuffer X86StrackBuffer)
{
	EnterCriticalSection ((LPCRITICAL_SECTION)X86StrackBuffer->myInlineHookClass_Pish->ParamOfHook);
	return 0;
}
int __stdcall LeaveProc  (PInlineX86StackBuffer X86StrackBuffer)
{
	LeaveCriticalSection ((LPCRITICAL_SECTION)X86StrackBuffer->myInlineHookClass_Pish->ParamOfHook);
	return 0;
}

static PlayerInfoStruct* SavePlayerColorPtr[10] = { NULL };
static char SavePlayerColor[10] = { 0 };
int __stdcall SavePlayerColorProc(PInlineX86StackBuffer X86StrackBuffer)
{
	unsigned char playerNumber = *(unsigned char*)(X86StrackBuffer->Esp + 0x44);
	if (playerNumber < 10) {
		SavePlayerColorPtr[playerNumber] = (PlayerInfoStruct*)(*(unsigned*)(X86StrackBuffer->Eax + 0x1b8a));
		SavePlayerColor[playerNumber] = SavePlayerColorPtr[playerNumber]->PlayerLogoColor;
	}
	return 0;
}

int __stdcall RestorePlayerColorProc(PInlineX86StackBuffer X86StrackBuffer)
{
	if (DataShare->TAProgress == TAInGame && SavePlayerColorPtr != NULL) {
		unsigned char playerNumber = *(unsigned char*)(X86StrackBuffer->Esp + 0x44);
		if (playerNumber < 10) {
			SavePlayerColorPtr[playerNumber]->PlayerLogoColor = SavePlayerColor[playerNumber];
		}
	}
	return 0;
}

int __stdcall CheckDisplayModeHeightReg(PInlineX86StackBuffer X86StrackBuffer)
{
	if (X86StrackBuffer->Eax < 768)
	{
		X86StrackBuffer->Eax = 768;
	}

	return 0;
}

int __stdcall CheckDisplayModeWidthReg(PInlineX86StackBuffer X86StrackBuffer)
{
	if (X86StrackBuffer->Eax < 1024)
	{
		X86StrackBuffer->Eax = 1024;
	}

	return 0;
}
