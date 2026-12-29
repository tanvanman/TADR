#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "config.h"
#include "FactoryPrequeue.h"

#if FACTORY_PREQUEUE_ENABLE
#include "oddraw.h"
#include "tamem.h"
#include "tafunctions.h"
#include "iddrawsurface.h"
#include "hook/hook.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>

static_assert(sizeof(UnitStruct) == 0x118, "Native unit stride");
static_assert(offsetof(UnitStruct, IsUnit) == 0x00, "Native mover");
static_assert(offsetof(UnitStruct, UnitType) == 0x92, "Native definition");
static_assert(offsetof(UnitStruct, Owner_PlayerPtr0) == 0x96, "Native owner");
static_assert(offsetof(UnitStruct, UnitID) == 0xa6, "Native type ID");
static_assert(offsetof(UnitStruct, UnitInGameIndex) == 0xa8, "Native slot");
static_assert(offsetof(UnitStruct, cOwnerID) == 0xff, "Native owner ID");
static_assert(offsetof(UnitStruct, Nanoframe) == 0x104, "Remaining build fraction");
static_assert(offsetof(UnitStruct, Health) == 0x108, "Native health");
static_assert(offsetof(UnitStruct, UnitSelected) == 0x110, "Native unit state");
static_assert(offsetof(UnitDefStruct, GUINum) == 0x22e, "Native GUI count");
static_assert(offsetof(UnitDefStruct, bmcode) == 0x22f, "Native builder kind");
static_assert(offsetof(UnitDefStruct, UnitTypeMask_0) == 0x241, "Native definition flags");

namespace
{
    constexpr unsigned kMaximumSlots = 65535u;
    constexpr unsigned kHookCount = 12u;
    bool g_installed = false;
    std::unique_ptr<InlineSingleHook> g_hooks[kHookCount];

    std::uint32_t RemainingBits(const UnitStruct& unit)
    {
        // UI callbacks run immediately after x87 comparisons. Integer IEEE-754
        // inspection leaves the native comparison and exception state intact.
        std::uint32_t bits = 0;
        std::memcpy(&bits, &unit.Nanoframe, sizeof(bits));
        return bits;
    }

    // Two orders would give an advantage before construction finishes, as neither
    // tests the remaining work: BuildWeapon (0x402B70) runs from the secondary
    // queue, so a silo would stockpile missiles while it is still being built, and
    // Cloak_On (0x403070) would hide the frame. Types with either stay unselectable.
    bool ActsBeforeCompletion(const UnitDefStruct& definition)
    {
        if (definition.UnitTypeMask_1 & cancloak) return true;
        for (const WeaponStruct* weapon : {definition.weapon1, definition.weapon2, definition.weapon3})
            if (weapon && (weapon->WeaponTypeMask & WTM_Stockpile)) return true;
        return false;
    }

    // Only stationary factories. A mobile unit being built inside a factory is
    // never selectable: next to its factory it would hide the build menu.
    bool CanSelectImpl(UnitStruct* unit)
    {
        if (!g_installed || !unit || !DataShare || DataShare->TAProgress != TAInGame
            || DataShare->PlayingDemo || DataShare->ehaOff == 1) return false;
        TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
        if (!ta || !ta->BeginUnitsArray_p || !ta->EndOfUnitsArray_p || !ta->UnitDef
            || ta->UNITINFOCount < 2 || ta->UNITINFOCount > kMaximumSlots
            || ta->GameTime < 0) return false;

        const auto begin = reinterpret_cast<std::uintptr_t>(ta->BeginUnitsArray_p);
        const auto end = reinterpret_cast<std::uintptr_t>(ta->EndOfUnitsArray_p);
        const auto value = reinterpret_cast<std::uintptr_t>(unit);
        // The engine's end pointer is inclusive. Slot zero is reserved.
        if (end < begin || (end-begin)%sizeof(UnitStruct)
            || (end-begin)/sizeof(UnitStruct) >= kMaximumSlots
            || value < begin || value > end || (value-begin)%sizeof(UnitStruct)) return false;
        const unsigned slot = static_cast<unsigned>((value-begin)/sizeof(UnitStruct));
        if (!slot || static_cast<unsigned short>(unit->UnitInGameIndex) != slot) return false;

        const unsigned local = static_cast<unsigned char>(ta->LocalHumanPlayer_PlayerID);
        if (local >= 10) return false;
        const PlayerStruct& owner = ta->Players[local];
        if (!owner.PlayerActive || owner.My_PlayerType != Player_LocalHuman || !owner.PlayerInfo
            || (owner.PlayerInfo->PropertyMask & WATCH)) return false;
        const unsigned type = static_cast<unsigned short>(unit->UnitID);
        if (!type || type >= ta->UNITINFOCount || unit->UnitType != &ta->UnitDef[type]
            || unit->Owner_PlayerPtr0 != &owner || unit->cOwnerID != local
            || !(unit->UnitSelected & 0x10000000u) || !(unit->UnitSelected & 0x20000000u)
            || (unit->UnitSelected & 0x4000u) || !static_cast<unsigned short>(unit->Health)
            || unit->IsUnit != 0) return false;

        // Positive bits only (0 < remaining <= 1). Negative values, infinities
        // and NaNs all lie outside this range.
        const std::uint32_t remaining = RemainingBits(*unit);
        if (!remaining || remaining > 0x3f800000u) return false;
        const UnitDefStruct& definition = *unit->UnitType;
        return definition.bmcode == 0 && (definition.UnitTypeMask_0 & builder)
            && definition.GUINum > 0 && !ActsBeforeCompletion(definition);
    }

    int OverrideGate(PInlineX86StackBuffer buffer, std::uintptr_t unitAddress, unsigned continuation)
    {
        if (!buffer || !FactoryPrequeue::CanSelect(reinterpret_cast<UnitStruct*>(unitAddress)))
            return 0; // Re-execute the original test/branch for every other unit.
        buffer->rtnAddr_Pvoid = reinterpret_cast<LPVOID>(continuation);
        return X86STRACKBUFFERCHANGE;
    }

    int __stdcall CursorProc(PInlineX86StackBuffer buffer)
    {
        return buffer ? OverrideGate(buffer, buffer->Ebp, 0x0048d353u) : 0;
    }

    int __stdcall SelectProc(PInlineX86StackBuffer buffer)
    {
        return buffer ? OverrideGate(buffer, buffer->Ebp, 0x0048c864u) : 0;
    }

    int __stdcall MenuProc(PInlineX86StackBuffer buffer)
    {
        return buffer ? OverrideGate(buffer, buffer->Ebp, 0x0041ad08u) : 0;
    }

    int __stdcall SanitizeProc(PInlineX86StackBuffer buffer)
    {
        return buffer ? OverrideGate(buffer, buffer->Edx, 0x0048c9d7u) : 0;
    }

    // A box never picks up an unfinished factory: beside its constructor or a
    // finished factory it would replace their build menu with the group menu.
    // Without Shift the native code has already cleared the old selection. A
    // factory still selected here was clicked before a Shift box, so it keeps
    // the native Shift rules (toggled inside the box, kept outside).
    int __stdcall RectangleProc(PInlineX86StackBuffer buffer)
    {
        if (!buffer) return 0;
        UnitStruct* unit = reinterpret_cast<UnitStruct*>(buffer->Ecx);
        if (!FactoryPrequeue::CanSelect(unit) || !(unit->UnitSelected & UnitSelected_State)) return 0;
        return OverrideGate(buffer, buffer->Ecx, 0x0048c4cdu);
    }

    int __stdcall TickSelectProc(PInlineX86StackBuffer buffer)
    {
        return buffer ? OverrideGate(buffer, buffer->Esi, 0x0048ae36u) : 0;
    }

    // Native group selectors skip every unfinished unit, for selection and for
    // deselection alike. The first half is wanted: an unfinished factory is
    // selected only by clicking it. The second would leave a clicked factory
    // mixed into the new group, where the next order would change its rally
    // point or destroy it. Deselect it, then take the native branch. Select all
    // resets the shown unit only when it selects one, so reset it here too, or
    // the factory's menu stays open if nothing else is left to select.
    int LeaveGroup(std::uintptr_t unitAddress)
    {
        UnitStruct* unit = reinterpret_cast<UnitStruct*>(unitAddress);
        if (FactoryPrequeue::CanSelect(unit) && (unit->UnitSelected & UnitSelected_State))
        {
            unit->UnitSelected &= ~UnitSelected_State;
            (*TAmainStruct_PtrPtr)->ShowRangeUnitIndex = 0;
        }
        return 0;
    }

    int __stdcall AllSelectProc(PInlineX86StackBuffer buffer)
    {
        return buffer ? LeaveGroup(buffer->Ecx) : 0;
    }

    int __stdcall SameTypeProc(PInlineX86StackBuffer buffer)
    {
        return buffer ? LeaveGroup(buffer->Edx) : 0;
    }

    int __stdcall CategoryProc(PInlineX86StackBuffer buffer)
    {
        return buffer ? LeaveGroup(buffer->Edx) : 0;
    }

    // The camera-track mode selects the next finished unit every 90 ticks. It
    // clears the old selection and its menu only when its walk meets a selected
    // unit that passes this test, so let a clicked factory pass. Dropping the
    // factory here instead would leave its menu over the next unit.
    int __stdcall CycleProc(PInlineX86StackBuffer buffer)
    {
        if (!buffer) return 0;
        UnitStruct* unit = reinterpret_cast<UnitStruct*>(buffer->Esi);
        if (!FactoryPrequeue::CanSelect(unit) || !(unit->UnitSelected & UnitSelected_State)) return 0;
        return OverrideGate(buffer, buffer->Esi, 0x0048d7edu);
    }

    int __stdcall SquadSelectProc(PInlineX86StackBuffer buffer)
    {
        return buffer ? LeaveGroup(buffer->Esi) : 0;
    }

    int __stdcall ShareUnitProc(PInlineX86StackBuffer buffer)
    {
        if (!buffer || !buffer->Edx) return 0;
        __try
        {
            const auto* unit = reinterpret_cast<const UnitStruct*>(buffer->Edx);
            // Native remote sharing truncates the remaining fraction to an
            // integer. A partial nanoframe would arrive complete. Filter each
            // unfinished entry without clearing selection or changing its
            // queue; finished entries retain every native sharing restriction.
            // Integer inspection also preserves the caller's x87 state.
            if (RemainingBits(*unit) & 0x7fffffffu)
            {
                buffer->rtnAddr_Pvoid = reinterpret_cast<void*>(0x0049348bu);
                return X86STRACKBUFFERCHANGE;
            }
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {}
        return 0;
    }

    // Only bypass the completion test. Owner/state checks before these sites
    // and the native transfer/transport checks after them continue unchanged.
    // Construction/production dispatch, build fraction, health and definitions
    // are unchanged. The native GUI and its 0x41AA00 command handler are used.
    constexpr unsigned char kCursorBytes[] = {0xf6,0xc4,0x40,0x74,0x47};
    constexpr unsigned char kSelectBytes[] = {0x0f,0x84,0x44,0x01,0x00,0x00};
    constexpr unsigned char kMenuBytes[] = {0x0f,0x84,0xd1,0x03,0x00,0x00};
    constexpr unsigned char kSanitizeBytes[] = {0xf6,0xc4,0x40,0x74,0x20};
    constexpr unsigned char kRectangleBytes[] = {0x0f,0x84,0xb5,0x00,0x00,0x00};
    constexpr unsigned char kTickSelectBytes[] = {0xf6,0xc4,0x40,0x74,0x20};
    constexpr unsigned char kAllSelectBytes[] = {0xf6,0xc4,0x40,0x74,0x30};
    constexpr unsigned char kSameTypeBytes[] = {0xf6,0xc4,0x40,0x74,0x46};
    constexpr unsigned char kCategoryBytes[] = {0xf6,0xc4,0x40,0x74,0x56};
    constexpr unsigned char kCycleBytes[] = {0xf6,0xc4,0x40,0x74,0x2b};
    constexpr unsigned char kSquadSelectBytes[] = {0x0f,0x84,0x83,0x00,0x00,0x00};
    constexpr unsigned char kShareBytes[] = {0x8b,0x82,0x10,0x01,0x00,0x00};

    struct HookSite
    {
        unsigned address;
        const unsigned char* bytes;
        std::size_t length;
        InlineX86HookRouter router;
    };

    const HookSite kSites[kHookCount] =
    {
        {0x0048d34eu, kCursorBytes, sizeof(kCursorBytes), CursorProc},
        {0x0048c85eu, kSelectBytes, sizeof(kSelectBytes), SelectProc},
        {0x0041ad02u, kMenuBytes, sizeof(kMenuBytes), MenuProc},
        {0x0048c9d2u, kSanitizeBytes, sizeof(kSanitizeBytes), SanitizeProc},
        {0x0048c4c7u, kRectangleBytes, sizeof(kRectangleBytes), RectangleProc},
        // The main per-unit tick has its own selection sanitizer, separate
        // from the transport sanitizer above. Keep selection through normal
        // construction ticks, preserving its later transfer/transport guards.
        {0x0048ae31u, kTickSelectBytes, sizeof(kTickSelectBytes), TickSelectProc},
        {0x0048bda2u, kAllSelectBytes, sizeof(kAllSelectBytes), AllSelectProc},
        {0x0048bea2u, kSameTypeBytes, sizeof(kSameTypeBytes), SameTypeProc},
        {0x0048bf8eu, kCategoryBytes, sizeof(kCategoryBytes), CategoryProc},
        {0x0048d7e8u, kCycleBytes, sizeof(kCycleBytes), CycleProc},
        {0x0048db48u, kSquadSelectBytes, sizeof(kSquadSelectBytes), SquadSelectProc},
        // After ShareGuard's entry hook, before the native per-unit filters.
        {0x00493441u, kShareBytes, sizeof(kShareBytes), ShareUnitProc}
    };

    // Check each preceding comparison too: the branch must still be testing
    // the unit's remaining fraction against the expected read-only zero.
    constexpr unsigned char kCompareEbp[] =
        {0xd9,0x85,0x04,0x01,0x00,0x00,0xd8,0x1d,0x58,0xd7,0x4f,0x00,0xdf,0xe0};
    constexpr unsigned char kCompareEdx[] =
        {0xd9,0x82,0x04,0x01,0x00,0x00,0xd8,0x1d,0x58,0xd7,0x4f,0x00,0xdf,0xe0};
    constexpr unsigned char kCompareEcx[] =
        {0xd9,0x81,0x04,0x01,0x00,0x00,0xd8,0x1d,0x58,0xd7,0x4f,0x00,0xdf,0xe0};
    constexpr unsigned char kCompareEsi[] =
        {0xd9,0x86,0x04,0x01,0x00,0x00,0xd8,0x1d,0x58,0xd7,0x4f,0x00,0xdf,0xe0};
    constexpr unsigned char kCompareMenu[] =
        {0xd9,0x85,0x04,0x01,0x00,0x00,0xd8,0x1d,0x88,0xcc,0x4f,0x00,0xdf,0xe0};
    constexpr unsigned char kCompareTickSelect[] =
        {0xd9,0x86,0x04,0x01,0x00,0x00,0xd8,0x1d,0x48,0xd7,0x4f,0x00,0xdf,0xe0};
    constexpr unsigned char kStatusTest[] = {0xf6,0xc4,0x40};
    constexpr unsigned char kZero[] = {0x00,0x00,0x00,0x00};
    constexpr unsigned char kShareLoopContinue[] = {0x8b,0x44,0x24,0x18,0x83,0xc6,0x04,0x3b,0xf0,0x75,0xa9};

    bool Bytes(unsigned address, const unsigned char* expected, std::size_t size)
    {
        unsigned char actual[16] = {};
        SIZE_T read = 0;
        return size <= sizeof(actual) && ReadProcessMemory(GetCurrentProcess(),
            reinterpret_cast<const void*>(address), actual, size, &read) && read == size
            && std::memcmp(actual, expected, size) == 0;
    }

    bool Compatible()
    {
        for (unsigned i = 0; i < kHookCount; ++i)
            if (!Bytes(kSites[i].address, kSites[i].bytes, kSites[i].length)) return false;
        return Bytes(0x0048d340u, kCompareEbp, sizeof(kCompareEbp))
            && Bytes(0x0048c84du, kCompareEbp, sizeof(kCompareEbp))
            && Bytes(0x0041acf1u, kCompareMenu, sizeof(kCompareMenu))
            && Bytes(0x0048c9c4u, kCompareEdx, sizeof(kCompareEdx))
            && Bytes(0x0048c4b6u, kCompareEcx, sizeof(kCompareEcx))
            && Bytes(0x0048ae23u, kCompareTickSelect, sizeof(kCompareTickSelect))
            && Bytes(0x0048bd94u, kCompareEcx, sizeof(kCompareEcx))
            && Bytes(0x0048be94u, kCompareEdx, sizeof(kCompareEdx))
            && Bytes(0x0048bf80u, kCompareEdx, sizeof(kCompareEdx))
            && Bytes(0x0048d7dau, kCompareEsi, sizeof(kCompareEsi))
            && Bytes(0x0048db37u, kCompareEsi, sizeof(kCompareEsi))
            && Bytes(0x0048db45u, kStatusTest, sizeof(kStatusTest))
            && Bytes(0x0048c85bu, kStatusTest, sizeof(kStatusTest))
            && Bytes(0x0041acffu, kStatusTest, sizeof(kStatusTest))
            && Bytes(0x0048c4c4u, kStatusTest, sizeof(kStatusTest))
            && Bytes(0x0049348bu, kShareLoopContinue, sizeof(kShareLoopContinue))
            && Bytes(0x004fd758u, kZero, sizeof(kZero))
            && Bytes(0x004fd748u, kZero, sizeof(kZero))
            && Bytes(0x004fcc88u, kZero, sizeof(kZero));
    }
}

namespace FactoryPrequeue
{
    bool CanSelect(UnitStruct* unit)
    {
        __try { return CanSelectImpl(unit); }
        __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }

    void Install()
    {
        if (g_installed) return;
        if (!Compatible())
        {
            IDDrawSurface::OutptTxt("[FactoryPrequeue] incompatible engine; left disabled");
            return;
        }
        try
        {
            // All signatures have passed before the first native byte changes.
            for (unsigned i = 0; i < kHookCount; ++i)
            {
                g_hooks[i].reset(new InlineSingleHook(kSites[i].address,
                    static_cast<DWORD>(kSites[i].length), INLINE_5BYTESLAGGERJMP, kSites[i].router));
                // InlineSingleHook does not report failed memory writes. Do
                // not enable eligibility until every JMP has been read back.
                if (!g_hooks[i]->m_NewBytes_Pbyte
                    || !Bytes(kSites[i].address, g_hooks[i]->m_NewBytes_Pbyte, 5))
                {
                    Shutdown();
                    IDDrawSurface::OutptTxt("[FactoryPrequeue] hook write failed; left disabled");
                    return;
                }
            }
            g_installed = true;
        }
        catch (...)
        {
            Shutdown();
            IDDrawSurface::OutptTxt("[FactoryPrequeue] installation failed; left disabled");
            return;
        }
        IDDrawSurface::OutptTxt("[FactoryPrequeue] build=native-prequeue-v8");
    }

    void Shutdown()
    {
        g_installed = false;
        for (unsigned i = kHookCount; i > 0; --i) g_hooks[i-1].reset();
    }
}
#else
namespace FactoryPrequeue
{
    void Install() {}
    void Shutdown() {}
    bool CanSelect(UnitStruct*) { return false; }
}
#endif
