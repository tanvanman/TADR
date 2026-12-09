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
#include <map>
#include <mutex>

static_assert(sizeof(UnitStruct) == 0x118, "Native unit stride");
static_assert(offsetof(UnitStruct, IsUnit) == 0x00, "Native mover");
static_assert(offsetof(UnitStruct, UnitOrders) == 0x5c, "Native order queue");
static_assert(offsetof(UnitStruct, UnkPTR2) == 0x9a, "Native script identity");
static_assert(offsetof(UnitStruct, Object3do) == 0x9e, "Native object identity");
static_assert(offsetof(UnitStruct, TransporterUnit_p) == 0x86, "Native factory attachment");
static_assert(offsetof(UnitStruct, TransferCooldown) == 0xfb, "Native transfer timer");
static_assert(sizeof(UnitOrdersStruct) == 0x56, "Native order stride");
static_assert(offsetof(UnitOrdersStruct, COBHandler_index) == 0x04, "Native order action");
static_assert(offsetof(UnitOrdersStruct, Unit_ptr) == 0x0e, "Native order owner");
static_assert(offsetof(UnitOrdersStruct, AttackTargat) == 0x16, "Native factory/product link");
static_assert(offsetof(UnitOrdersStruct, Order_State) == 0x42, "Native protected-order flags");
static_assert(offsetof(UnitOrdersStruct, StartTime) == 0x46, "Native order identity time");
static_assert(sizeof(COBHandle) == 0x19, "Native action-table stride");
static_assert(offsetof(COBHandle, technicalName) == 0x15, "Native action name");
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
    constexpr unsigned kHookCount = 29u;
    bool g_installed = false;
    std::unique_ptr<InlineSingleHook> g_hooks[kHookCount];

    bool LocalContext(TAdynmemStruct*& ta, const PlayerStruct*& owner, unsigned& local)
    {
        if (!g_installed || !DataShare || DataShare->TAProgress != TAInGame
            || DataShare->PlayingDemo || DataShare->ehaOff == 1) return false;
        ta = *TAmainStruct_PtrPtr;
        if (!ta || !ta->BeginUnitsArray_p || !ta->EndOfUnitsArray_p || !ta->UnitDef
            || ta->UNITINFOCount < 2 || ta->UNITINFOCount > kMaximumSlots
            || ta->GameTime < 0) return false;
        local = static_cast<unsigned char>(ta->LocalHumanPlayer_PlayerID);
        if (local >= 10) return false;
        owner = &ta->Players[local];
        return owner->PlayerActive && owner->My_PlayerType == Player_LocalHuman && owner->PlayerInfo
            && !(owner->PlayerInfo->PropertyMask & WATCH);
    }

    bool OwnedLiveUnit(const TAdynmemStruct& ta, const PlayerStruct& owner,
        unsigned local, const UnitStruct* unit)
    {
        if (!unit) return false;
        const auto begin = reinterpret_cast<std::uintptr_t>(ta.BeginUnitsArray_p);
        const auto end = reinterpret_cast<std::uintptr_t>(ta.EndOfUnitsArray_p);
        const auto value = reinterpret_cast<std::uintptr_t>(unit);
        // The engine's end pointer is inclusive. Slot zero is reserved.
        if (end < begin || (end-begin)%sizeof(UnitStruct)
            || (end-begin)/sizeof(UnitStruct) >= kMaximumSlots
            || value < begin || value > end || (value-begin)%sizeof(UnitStruct)) return false;
        const unsigned slot = static_cast<unsigned>((value-begin)/sizeof(UnitStruct));
        if (!slot || static_cast<unsigned short>(unit->UnitInGameIndex) != slot) return false;
        const unsigned type = static_cast<unsigned short>(unit->UnitID);
        return type && type < ta.UNITINFOCount && unit->UnitType == &ta.UnitDef[type]
            && unit->Owner_PlayerPtr0 == &owner && unit->cOwnerID == local
            && (unit->UnitSelected & 0x10000000u) && !(unit->UnitSelected & 0x4000u)
            && static_cast<unsigned short>(unit->Health);
    }

    std::uint32_t RemainingBits(const UnitStruct& unit)
    {
        // UI callbacks run immediately after x87 comparisons. Integer IEEE-754
        // inspection leaves the native comparison and exception state intact.
        std::uint32_t bits = 0;
        std::memcpy(&bits, &unit.Nanoframe, sizeof(bits));
        return bits;
    }

    bool Factory(const UnitStruct& unit)
    {
        const UnitDefStruct& definition = *unit.UnitType;
        return (unit.UnitSelected & 0x20000000u) && !unit.IsUnit && definition.bmcode == 0
            && (definition.UnitTypeMask_0 & builder) && definition.GUINum > 0;
    }

    bool SameName(const char* actual, const char* expected)
    {
        if (!actual) return false;
        for (unsigned i = 0; i < 32; ++i)
        {
            unsigned char a = static_cast<unsigned char>(actual[i]);
            unsigned char b = static_cast<unsigned char>(expected[i]);
            if (a >= 'A' && a <= 'Z') a += 'a' - 'A';
            if (b >= 'A' && b <= 'Z') b += 'a' - 'A';
            if (a != b) return false;
            if (!b) return true;
        }
        return false;
    }

    const char* ActionName(const UnitOrdersStruct& order)
    {
        if (!COBSciptHandler_Begin || !COBSciptHandler_End) return nullptr;
        const COBHandle* begin = *COBSciptHandler_Begin;
        const COBHandle* end = *COBSciptHandler_End;
        const auto first = reinterpret_cast<std::uintptr_t>(begin);
        const auto last = reinterpret_cast<std::uintptr_t>(end);
        if (!begin || !end || last <= first || (last-first)%sizeof(COBHandle)
            || (last-first)/sizeof(COBHandle) > 256u
            || order.COBHandler_index >= (last-first)/sizeof(COBHandle)) return nullptr;
        return begin[order.COBHandler_index].technicalName;
    }

    bool ImmediatePrefix(const UnitOrdersStruct& order, const char* name)
    {
        // These native immediate actions can be inserted before GetBuilt.
        // Keep the product selectable until they have changed its settings.
        if (!(order.Order_State & 0x20u) || (order.Order_State & 0x40000u)) return false;
        return SameName(name, "Activate") || SameName(name, "Deactivate")
            || SameName(name, "Cloak_On") || SameName(name, "Cloak_Off")
            || SameName(name, "Standing_MoveOrder") || SameName(name, "Standing_FireOrder")
            || SameName(name, "Paralyze");
    }

    UnitOrdersStruct* FindOrder(UnitStruct& unit, const char* wanted, unsigned requiredFlags)
    {
        UnitOrdersStruct* order = unit.UnitOrders;
        for (unsigned i = 0; order && i < 32; ++i)
        {
            if (order->Unit_ptr != &unit || (order->Order_State & 0x40000u)) return nullptr;
            const char* name = ActionName(*order);
            if (SameName(name, wanted))
                return (order->Order_State & requiredFlags) == requiredFlags
                    && order->NextOrder != order ? order : nullptr;
            if (!ImmediatePrefix(*order, name)) return nullptr;
            order = order->NextOrder;
        }
        return nullptr; // Malformed/cyclic or excessive immediate-order prefixes.
    }

    UnitOrdersStruct* FactoryProductOrderImpl(UnitStruct* unit, bool allowCompleted)
    {
        TAdynmemStruct* ta = nullptr;
        const PlayerStruct* owner = nullptr;
        unsigned local = 0;
        if (!LocalContext(ta, owner, local) || !OwnedLiveUnit(*ta, *owner, local, unit)) return nullptr;
        const std::uint32_t remaining = RemainingBits(*unit);
        if ((!remaining && !allowCompleted) || remaining > 0x3f800000u
            || unit->TransferCooldown || unit->UnitType->bmcode != 1 || !unit->IsUnit
            || (unit->UnitSelected & 0x20000000u)) return nullptr;
        UnitOrdersStruct* order = FindOrder(*unit, "GetBuilt", 4u);
        if (!order) return nullptr;
        UnitStruct* parent = order->AttackTargat;
        if (parent == unit || !OwnedLiveUnit(*ta, *owner, local, parent)
            || !Factory(*parent) || RemainingBits(*parent) != 0
            || (unit->TransporterUnit_p && unit->TransporterUnit_p != parent)) return nullptr;
        if (remaining)
        {
            UnitOrdersStruct* production = FindOrder(*parent, "BuildingBuild", 0u);
            if (!production || production->AttackTargat != unit) return nullptr;
        }
        // Completion releases the attachment and clears the parent's product
        // target before GetBuilt runs again. Its own observed parent link lasts
        // until the native order completes, so it also identifies that phase.
        return order;
    }

    bool CanSelectImpl(UnitStruct* unit, bool* product = nullptr)
    {
        if (product) *product = false;
        TAdynmemStruct* ta = nullptr;
        const PlayerStruct* owner = nullptr;
        unsigned local = 0;
        if (!LocalContext(ta, owner, local) || !OwnedLiveUnit(*ta, *owner, local, unit)) return false;
        const std::uint32_t remaining = RemainingBits(*unit);
        if (!remaining || remaining > 0x3f800000u) return false;
        if (Factory(*unit)) return true;
        if (!FactoryProductOrderImpl(unit, false)) return false;
        if (product) *product = true;
        return true;
    }

    enum ExplicitSetting : unsigned { ExplicitMove = 1u, ExplicitFire = 2u, ExplicitSquad = 4u };

    struct SettingWorld
    {
        TAdynmemStruct* ta = nullptr;
        UnitStruct* begin = nullptr;
        UnitStruct* end = nullptr;
        UnitDefStruct* definitions = nullptr;
        const void* map = nullptr;
    };

    struct SettingIdentity
    {
        UnitStruct* unit = nullptr;
        UnitOrdersStruct* construction = nullptr;
        UnitStruct* factory = nullptr;
        UnitDefStruct* definition = nullptr;
        const PlayerStruct* owner = nullptr;
        const void* script = nullptr;
        const void* object = nullptr;
        unsigned slot = 0, type = 0, started = 0;
    };

    struct SettingSnapshot
    {
        SettingWorld world;
        SettingIdentity identity;
    };

    struct SettingEntry { SettingIdentity identity; unsigned mask = 0; };
    std::mutex g_settingsMutex;
    std::map<UnitStruct*, SettingEntry> g_explicitSettings;
    SettingWorld g_settingsWorld;
    bool g_settingsFailureLogged = false;

    bool SameSettingWorld(const SettingWorld& a, const SettingWorld& b)
    {
        return a.ta == b.ta && a.begin == b.begin && a.end == b.end
            && a.definitions == b.definitions && a.map == b.map;
    }

    bool SameSettingIdentity(const SettingIdentity& a, const SettingIdentity& b)
    {
        return a.unit == b.unit && a.construction == b.construction && a.factory == b.factory
            && a.definition == b.definition && a.owner == b.owner && a.script == b.script
            && a.object == b.object && a.slot == b.slot && a.type == b.type && a.started == b.started;
    }

    bool SnapshotSetting(UnitStruct* unit, bool allowCompleted, SettingSnapshot& snapshot)
    {
        UnitOrdersStruct* construction = FactoryPrequeue::GetFactoryProductOrder(unit, allowCompleted);
        if (!construction) return false;
        TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
        // All native pointer reads finish before taking the metadata mutex.
        // An invalid/freed native object is caught by the router's outer SEH;
        // it must never unwind across a held C++ lock.
        snapshot.world = {ta, ta->BeginUnitsArray_p, ta->EndOfUnitsArray_p, ta->UnitDef, ta->FeatureMap};
        snapshot.identity = {unit, construction, construction->AttackTargat, unit->UnitType,
            unit->Owner_PlayerPtr0, unit->UnkPTR2, unit->Object3do,
            static_cast<unsigned short>(unit->UnitInGameIndex), static_cast<unsigned short>(unit->UnitID),
            construction->StartTime};
        return true;
    }

    void ObserveSettingWorldLocked(const SettingSnapshot& snapshot)
    {
        // UI and simulation callbacks can arrive in a different order from
        // their captured game ticks. Never treat an older snapshot as a new
        // game: explicit birth/load/shutdown hooks handle those lifecycles.
        if (!SameSettingWorld(g_settingsWorld, snapshot.world))
        {
            g_explicitSettings.clear();
            g_settingsWorld = snapshot.world;
            g_settingsFailureLogged = false;
        }
    }

    void ReportSettingFailure()
    {
        bool log = false;
        try
        {
            const std::lock_guard<std::mutex> lock(g_settingsMutex);
            if (!g_settingsFailureLogged) { g_settingsFailureLogged = true; log = true; }
        }
        catch (...) { return; }
        if (log) IDDrawSurface::OutptTxt("[FactoryPrequeue] cannot retain individual factory-product setting; native inheritance remains");
    }

    void RememberExplicitSetting(UnitStruct* unit, unsigned mask)
    {
        SettingSnapshot snapshot;
        if (!SnapshotSetting(unit, false, snapshot)) return;
        bool failed = false;
        try
        {
            const std::lock_guard<std::mutex> lock(g_settingsMutex);
            ObserveSettingWorldLocked(snapshot);
            auto found = g_explicitSettings.find(unit);
            if (found != g_explicitSettings.end())
            {
                if (!SameSettingIdentity(found->second.identity, snapshot.identity))
                    found->second = {snapshot.identity, 0};
                found->second.mask |= mask;
            }
            else if (g_explicitSettings.size() < kMaximumSlots)
                g_explicitSettings.emplace(unit, SettingEntry{snapshot.identity, mask});
            else failed = true;
        }
        catch (...) { failed = true; }
        if (failed) ReportSettingFailure();
    }

    unsigned ExplicitSettingsFor(UnitStruct* unit, UnitOrdersStruct* construction)
    {
        SettingSnapshot snapshot;
        if (!SnapshotSetting(unit, true, snapshot) || snapshot.identity.construction != construction) return 0;
        try
        {
            const std::lock_guard<std::mutex> lock(g_settingsMutex);
            ObserveSettingWorldLocked(snapshot);
            const auto found = g_explicitSettings.find(unit);
            if (found != g_explicitSettings.end())
            {
                if (SameSettingIdentity(found->second.identity, snapshot.identity)) return found->second.mask;
                g_explicitSettings.erase(found);
            }
        }
        catch (...) { return 0; }
        return 0;
    }

    void ForgetExplicitSettings(UnitStruct* unit)
    {
        try
        {
            const std::lock_guard<std::mutex> lock(g_settingsMutex);
            g_explicitSettings.erase(unit);
        }
        catch (...) {}
    }

    void ResetExplicitSettings()
    {
        try
        {
            const std::lock_guard<std::mutex> lock(g_settingsMutex);
            g_explicitSettings.clear();
            g_settingsWorld = {};
            g_settingsFailureLogged = false;
        }
        catch (...) {}
    }

    int RememberSettingFromStack(PInlineX86StackBuffer buffer, unsigned mask)
    {
        if (!buffer) return 0;
        __try
        {
            UnitStruct* unit = *reinterpret_cast<UnitStruct* const*>(buffer->Esp + sizeof(void*));
            RememberExplicitSetting(unit, mask);
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {}
        return 0; // The original handler performs its own native state change.
    }

    int __stdcall ProductMoveSettingProc(PInlineX86StackBuffer buffer)
    { return RememberSettingFromStack(buffer, ExplicitMove); }
    int __stdcall ProductFireSettingProc(PInlineX86StackBuffer buffer)
    { return RememberSettingFromStack(buffer, ExplicitFire); }
    int __stdcall ProductSquadSettingProc(PInlineX86StackBuffer buffer)
    { return RememberSettingFromStack(buffer, ExplicitSquad); }

    int __stdcall ProductBirthProc(PInlineX86StackBuffer buffer)
    {
        if (!buffer) return 0;
        __try
        {
            // Before this CALL: action, shift, child, factory, position, p1, p2.
            // Erase even if the allocator reused the previous child's slot and
            // every identity pointer: no intent can leak to a later product.
            UnitStruct* child = *reinterpret_cast<UnitStruct* const*>(buffer->Esp + 2 * sizeof(void*));
            ForgetExplicitSettings(child);
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {}
        return 0;
    }

    int __stdcall ProductInheritMoveProc(PInlineX86StackBuffer buffer)
    {
        if (!buffer) return 0;
        __try
        {
            if (!(ExplicitSettingsFor(reinterpret_cast<UnitStruct*>(buffer->Edi),
                reinterpret_cast<UnitOrdersStruct*>(buffer->Ebp)) & ExplicitMove)) return 0;
            buffer->Eax = buffer->Ecx; // Fire inheritance expects the resulting child state in EAX.
            buffer->rtnAddr_Pvoid = reinterpret_cast<LPVOID>(0x00402ea9u);
            return X86STRACKBUFFERCHANGE;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    }

    int __stdcall ProductInheritFireProc(PInlineX86StackBuffer buffer)
    {
        if (!buffer) return 0;
        __try
        {
            UnitStruct* unit = reinterpret_cast<UnitStruct*>(buffer->Edi);
            if (!(ExplicitSettingsFor(unit, reinterpret_cast<UnitOrdersStruct*>(buffer->Ebp)) & ExplicitFire)) return 0;
            buffer->Eax = reinterpret_cast<std::uintptr_t>(unit->Owner_PlayerPtr0);
            buffer->Ecx = unit->UnitSelected;
            buffer->rtnAddr_Pvoid = reinterpret_cast<LPVOID>(0x00402ec8u);
            return X86STRACKBUFFERCHANGE;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    }

    int __stdcall ProductInheritSquadProc(PInlineX86StackBuffer buffer)
    {
        if (!buffer) return 0;
        __try
        {
            if (!(ExplicitSettingsFor(reinterpret_cast<UnitStruct*>(buffer->Edi),
                reinterpret_cast<UnitOrdersStruct*>(buffer->Ebp)) & ExplicitSquad)) return 0;
            buffer->rtnAddr_Pvoid = reinterpret_cast<LPVOID>(0x00402ee2u);
            return X86STRACKBUFFERCHANGE;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    }

    int __stdcall ProductSettingsEndProc(PInlineX86StackBuffer buffer)
    {
        if (buffer) ForgetExplicitSettings(reinterpret_cast<UnitStruct*>(buffer->Edi));
        return 0;
    }

    int __stdcall ProductSettingsLoadProc(PInlineX86StackBuffer buffer)
    {
        // The TDF saved-order constructor is separate from command insertion
        // and packet decoding. Intent metadata is local to this live game and
        // must not attach to restored objects at reused native addresses.
        if (buffer) ResetExplicitSettings();
        return 0;
    }

    bool ProductHasIndividualOrders(UnitStruct* unit, UnitOrdersStruct* construction)
    {
        __try
        {
            if (!unit || !construction || RemainingBits(*unit) != 0
                || FactoryPrequeue::GetFactoryProductOrder(unit, true) != construction) return false;
            const UnitOrdersStruct* pending = construction->NextOrder;
            const UnitOrdersStruct* internal[32] = {};
            for (unsigned i = 0; pending && i < 32; ++i)
            {
                if (pending == construction || pending->Unit_ptr != unit
                    || (pending->Order_State & 0x40000u)) return false;
                for (unsigned j = 0; j < i; ++j)
                    if (internal[j] == pending) return false;
                const char* name = ActionName(*pending);
                if (!name) return false;
                if (!SameName(name, "BeCarried"))
                    return !(pending->Order_State & 4u) && !ImmediatePrefix(*pending, name)
                        && pending->NextOrder != pending;
                // Attaching a factory product installs native BeCarried before
                // GetBuilt is front-inserted. It is construction bookkeeping,
                // not an individual command. Keep native rally/default Park
                // when this is the only tail; Shift orders can follow it.
                // BeCarried has no native target-reference flag (0x200), so
                // the order constructor clears its target even though the
                // attachment installer supplied the factory. Accept that
                // cleared reference; any retained link must match the parent.
                if (!(pending->Order_State & 4u) || (pending->AttackTargat
                    && pending->AttackTargat != construction->AttackTargat)) return false;
                internal[i] = pending;
                pending = pending->NextOrder;
            }
            return false; // No individual work, or a malformed internal prefix.
        }
        __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    }

    int __stdcall ProductRallyProc(PInlineX86StackBuffer buffer)
    {
        if (!buffer || !ProductHasIndividualOrders(reinterpret_cast<UnitStruct*>(buffer->Edi),
            reinterpret_cast<UnitOrdersStruct*>(buffer->Ebp))) return 0;
        // GetBuilt already issued the native completion/UI refresh. Keep its
        // activation, settings inheritance and return path, but don't append
        // factory rally orders or the default Park after individual orders.
        // EBX is the native "a rally command was supplied" flag.
        buffer->Ebx = 1;
        buffer->rtnAddr_Pvoid = reinterpret_cast<LPVOID>(0x00402e6fu);
        return X86STRACKBUFFERCHANGE;
    }

    int OverrideGate(PInlineX86StackBuffer buffer, std::uintptr_t unitAddress,
        unsigned continuation, unsigned productContinuation = 0)
    {
        if (!buffer) return 0;
        __try
        {
            UnitStruct* unit = reinterpret_cast<UnitStruct*>(unitAddress);
            bool product = false;
            if (!CanSelectImpl(unit, &product)) return 0;
            if (product && unit->TransporterUnit_p && productContinuation)
            {
                // A factory's active product is attached using the engine's
                // transport link. Treat only that verified relationship as
                // selectable, without changing either unit's transport flags.
                // Eligibility has checked the transfer timer already. The
                // complete skipped guard is preflighted below; native filters
                // after it still decide membership and additive selection.
                buffer->Eax = reinterpret_cast<std::uintptr_t>(unit->TransporterUnit_p);
                continuation = productContinuation;
            }
            buffer->rtnAddr_Pvoid = reinterpret_cast<LPVOID>(continuation);
            return X86STRACKBUFFERCHANGE;
        }
        __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
    }

    int __stdcall CursorProc(PInlineX86StackBuffer buffer)
    {
        return buffer ? OverrideGate(buffer, buffer->Ebp, 0x0048d353u, 0x0048d373u) : 0;
    }

    int __stdcall SelectProc(PInlineX86StackBuffer buffer)
    {
        return buffer ? OverrideGate(buffer, buffer->Ebp, 0x0048c864u, 0x0048c88cu) : 0;
    }

    int __stdcall MenuProc(PInlineX86StackBuffer buffer)
    {
        return buffer ? OverrideGate(buffer, buffer->Ebp, 0x0041ad08u) : 0;
    }

    int __stdcall SanitizeProc(PInlineX86StackBuffer buffer)
    {
        return buffer ? OverrideGate(buffer, buffer->Edx, 0x0048c9d7u, 0x0048ca1au) : 0;
    }

    int __stdcall RectangleProc(PInlineX86StackBuffer buffer)
    {
        return buffer ? OverrideGate(buffer, buffer->Ecx, 0x0048c4cdu, 0x0048c4f5u) : 0;
    }

    int __stdcall TickSelectProc(PInlineX86StackBuffer buffer)
    {
        return buffer ? OverrideGate(buffer, buffer->Esi, 0x0048ae36u, 0x0048ae5fu) : 0;
    }

    // Native keyboard selectors combine selection and deselection behind
    // these completion gates. Let eligible factories participate immediately;
    // a later tick cleanup would still allow an intervening army order to
    // reach a factory that the player had meant to deselect. The native code
    // continues to decide category/squad membership, Shift, screen filtering,
    // transfer cooldown and transport eligibility.
    int __stdcall AllSelectProc(PInlineX86StackBuffer buffer)
    {
        return buffer ? OverrideGate(buffer, buffer->Ecx, 0x0048bda7u, 0x0048bdc1u) : 0;
    }

    int __stdcall SameTypeProc(PInlineX86StackBuffer buffer)
    {
        return buffer ? OverrideGate(buffer, buffer->Edx, 0x0048bea7u, 0x0048bec3u) : 0;
    }

    int __stdcall CategoryProc(PInlineX86StackBuffer buffer)
    {
        return buffer ? OverrideGate(buffer, buffer->Edx, 0x0048bf93u, 0x0048bfb3u) : 0;
    }

    int __stdcall ListSelectProc(PInlineX86StackBuffer buffer)
    {
        return buffer ? OverrideGate(buffer, buffer->Ecx, 0x0048c0c9u, 0x0048c0e6u) : 0;
    }

    int __stdcall NamedUnitProc(PInlineX86StackBuffer buffer)
    {
        return buffer ? OverrideGate(buffer, buffer->Edi, 0x0048d6a0u, 0x0048d6c0u) : 0;
    }

    int __stdcall CycleFindProc(PInlineX86StackBuffer buffer)
    {
        return buffer ? OverrideGate(buffer, buffer->Esi, 0x0048d7edu, 0x0048d80au) : 0;
    }

    int __stdcall CycleNextProc(PInlineX86StackBuffer buffer)
    {
        return buffer ? OverrideGate(buffer, buffer->Esi, 0x0048d89au, 0x0048d8c6u) : 0;
    }

    int __stdcall SquadFindProc(PInlineX86StackBuffer buffer)
    {
        return buffer ? OverrideGate(buffer, buffer->Edx, 0x0048da3fu, 0x0048da5fu) : 0;
    }

    int __stdcall SquadFilterProc(PInlineX86StackBuffer buffer)
    {
        return buffer ? OverrideGate(buffer, buffer->Ecx, 0x0048dac6u, 0x0048dae6u) : 0;
    }

    int __stdcall SquadSelectProc(PInlineX86StackBuffer buffer)
    {
        return buffer ? OverrideGate(buffer, buffer->Esi, 0x0048db4eu, 0x0048db6eu) : 0;
    }

    int __stdcall SquadQueryProc(PInlineX86StackBuffer buffer)
    {
        return buffer ? OverrideGate(buffer, buffer->Edx, 0x0048dc97u, 0x0048dcb7u) : 0;
    }

    int __stdcall SquadFilterQueryProc(PInlineX86StackBuffer buffer)
    {
        return buffer ? OverrideGate(buffer, buffer->Ecx, 0x0048dd69u, 0x0048dd85u) : 0;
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
    constexpr unsigned char kListSelectBytes[] = {0xf6,0xc4,0x40,0x74,0x3f};
    constexpr unsigned char kNamedUnitBytes[] = {0xf6,0xc4,0x40,0x74,0x58};
    constexpr unsigned char kCycleFindBytes[] = {0xf6,0xc4,0x40,0x74,0x2b};
    constexpr unsigned char kCycleNextBytes[] = {0xf6,0xc4,0x40,0x74,0x20};
    constexpr unsigned char kSquadFindBytes[] = {0xf6,0xc4,0x40,0x74,0x53};
    constexpr unsigned char kSquadFilterBytes[] = {0xf6,0xc4,0x40,0x74,0x3a};
    constexpr unsigned char kSquadSelectBytes[] = {0x0f,0x84,0x83,0x00,0x00,0x00};
    constexpr unsigned char kSquadQueryBytes[] = {0xf6,0xc4,0x40,0x74,0x48};
    constexpr unsigned char kSquadFilterQueryBytes[] = {0xf6,0xc4,0x40,0x74,0x2c};
    constexpr unsigned char kProductMoveSettingBytes[] = {0x8b,0x4c,0x24,0x08,0x8b,0x44,0x24,0x04};
    constexpr unsigned char kProductFireSettingBytes[] = {0x8b,0x44,0x24,0x08,0x53};
    constexpr unsigned char kProductSquadSettingBytes[] = {0x51,0x8b,0x54,0x24,0x08};
    constexpr unsigned char kProductBirthBytes[] = {0xe8,0x16,0x84,0x03,0x00};
    constexpr unsigned char kProductInheritMoveBytes[] = {0x8b,0xc2,0x33,0xc1,0x25,0x00,0x00,0x0c,0x00};
    constexpr unsigned char kProductInheritFireBytes[] = {0x8b,0x89,0x10,0x01,0x00,0x00};
    constexpr unsigned char kProductInheritSquadBytes[] = {0x8b,0x45,0x16,0x8b,0x90,0xac,0x00,0x00,0x00};
    constexpr unsigned char kProductSettingsEndBytes[] = {0xb8,0x05,0x00,0x00,0x00};
    constexpr unsigned char kProductSettingsLoadBytes[] = {0x81,0xec,0x64,0x01,0x00,0x00};
    constexpr unsigned char kProductRallyBytes[] = {0x33,0xdb,0x8b,0x45,0x16};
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
        {0x0048c0c4u, kListSelectBytes, sizeof(kListSelectBytes), ListSelectProc},
        {0x0048d69bu, kNamedUnitBytes, sizeof(kNamedUnitBytes), NamedUnitProc},
        {0x0048d7e8u, kCycleFindBytes, sizeof(kCycleFindBytes), CycleFindProc},
        {0x0048d895u, kCycleNextBytes, sizeof(kCycleNextBytes), CycleNextProc},
        {0x0048da3au, kSquadFindBytes, sizeof(kSquadFindBytes), SquadFindProc},
        {0x0048dac1u, kSquadFilterBytes, sizeof(kSquadFilterBytes), SquadFilterProc},
        {0x0048db48u, kSquadSelectBytes, sizeof(kSquadSelectBytes), SquadSelectProc},
        {0x0048dc92u, kSquadQueryBytes, sizeof(kSquadQueryBytes), SquadQueryProc},
        {0x0048dd64u, kSquadFilterQueryBytes, sizeof(kSquadFilterQueryBytes), SquadFilterQueryProc},
        {0x004030d0u, kProductMoveSettingBytes, sizeof(kProductMoveSettingBytes), ProductMoveSettingProc},
        {0x00403100u, kProductFireSettingBytes, sizeof(kProductFireSettingBytes), ProductFireSettingProc},
        {0x00480250u, kProductSquadSettingBytes, sizeof(kProductSquadSettingBytes), ProductSquadSettingProc},
        {0x004029a5u, kProductBirthBytes, sizeof(kProductBirthBytes), ProductBirthProc},
        {0x00402e98u, kProductInheritMoveBytes, sizeof(kProductInheritMoveBytes), ProductInheritMoveProc},
        {0x00402eacu, kProductInheritFireBytes, sizeof(kProductInheritFireBytes), ProductInheritFireProc},
        {0x00402ed3u, kProductInheritSquadBytes, sizeof(kProductInheritSquadBytes), ProductInheritSquadProc},
        {0x00402effu, kProductSettingsEndBytes, sizeof(kProductSettingsEndBytes), ProductSettingsEndProc},
        {0x00402dd5u, kProductRallyBytes, sizeof(kProductRallyBytes), ProductRallyProc},
        {0x0043a420u, kProductSettingsLoadBytes, sizeof(kProductSettingsLoadBytes), ProductSettingsLoadProc},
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
    constexpr unsigned char kCompareEdi[] =
        {0xd9,0x87,0x04,0x01,0x00,0x00,0xd8,0x1d,0x58,0xd7,0x4f,0x00,0xdf,0xe0};
    constexpr unsigned char kCompareMenu[] =
        {0xd9,0x85,0x04,0x01,0x00,0x00,0xd8,0x1d,0x88,0xcc,0x4f,0x00,0xdf,0xe0};
    constexpr unsigned char kCompareTickSelect[] =
        {0xd9,0x86,0x04,0x01,0x00,0x00,0xd8,0x1d,0x48,0xd7,0x4f,0x00,0xdf,0xe0};
    constexpr unsigned char kStatusTest[] = {0xf6,0xc4,0x40};
    constexpr unsigned char kZero[] = {0x00,0x00,0x00,0x00};

    // Child continuations also bypass the native carried-unit refusal. Each
    // exact transfer/transport span is checked, including the sanitizer's
    // skipped clear branch. Existing factory continuations are unchanged.
    constexpr unsigned char kProductCursorGuard[] = {0x8b,0x85,0xfb,0x00,0x00,0x00,0x85,0xc0,0x75,0x3d,0x8b,0x85,0x86,0x00,0x00,0x00,0x85,0xc0,0x74,0x0c,0xf7,0x80,0x10,0x01,0x00,0x00,0x00,0x00,0x00,0x40,0x74,0x27};
    constexpr unsigned char kProductSelectGuard[] = {0x8b,0x85,0xfb,0x00,0x00,0x00,0x85,0xc0,0x0f,0x85,0x36,0x01,0x00,0x00,0x8b,0x85,0x86,0x00,0x00,0x00,0x85,0xc0,0x74,0x10,0xf7,0x80,0x10,0x01,0x00,0x00,0x00,0x00,0x00,0x40,0x0f,0x84,0x1c,0x01,0x00,0x00};
    constexpr unsigned char kProductSanitizeGuard[] = {0x8b,0x82,0xfb,0x00,0x00,0x00,0x85,0xc0,0x75,0x16,0x8b,0x82,0x86,0x00,0x00,0x00,0x85,0xc0,0x74,0x2f,0xf7,0x80,0x10,0x01,0x00,0x00,0x00,0x00,0x00,0x40,0x75,0x23,0x83,0xe1,0xef,0x89,0x8a,0x10,0x01,0x00,0x00,0xa1,0xe8,0x1d,0x51,0x00,0x66,0xc7,0x80,0x9c,0x7e,0x03,0x00,0x00,0x00,0xa1,0xe8,0x1d,0x51,0x00,0x80,0x88,0xbe,0x7e,0x03,0x00,0x10};
    constexpr unsigned char kProductRectangleGuard[] = {0x8b,0x81,0xfb,0x00,0x00,0x00,0x85,0xc0,0x0f,0x85,0xa7,0x00,0x00,0x00,0x8b,0x81,0x86,0x00,0x00,0x00,0x85,0xc0,0x74,0x10,0xf7,0x80,0x10,0x01,0x00,0x00,0x00,0x00,0x00,0x40,0x0f,0x84,0x8d,0x00,0x00,0x00};
    constexpr unsigned char kProductTickSelectGuard[] = {0x8b,0x86,0xfb,0x00,0x00,0x00,0x85,0xc0,0x75,0x16,0x8b,0x86,0x86,0x00,0x00,0x00,0x85,0xc0,0x74,0x15,0xf7,0x80,0x10,0x01,0x00,0x00,0x00,0x00,0x00,0x40,0x75,0x09,0x83,0xe1,0xef,0x89,0x8e,0x10,0x01,0x00,0x00};
    constexpr unsigned char kProductAllSelectGuard[] = {0x39,0xb9,0xfb,0x00,0x00,0x00,0x75,0x28,0x8b,0x81,0x86,0x00,0x00,0x00,0x3b,0xc7,0x74,0x08,0x85,0x98,0x10,0x01,0x00,0x00,0x74,0x16};
    constexpr unsigned char kProductSameTypeGuard[] = {0x8b,0x82,0xfb,0x00,0x00,0x00,0x85,0xc0,0x75,0x3c,0x8b,0x82,0x86,0x00,0x00,0x00,0x85,0xc0,0x74,0x08,0x85,0xb0,0x10,0x01,0x00,0x00,0x74,0x2a};
    constexpr unsigned char kProductCategoryGuard[] = {0x8b,0x82,0xfb,0x00,0x00,0x00,0x85,0xc0,0x75,0x4c,0x8b,0x82,0x86,0x00,0x00,0x00,0x85,0xc0,0x74,0x0c,0xf7,0x80,0x10,0x01,0x00,0x00,0x00,0x00,0x00,0x40,0x74,0x36};
    constexpr unsigned char kProductListSelectGuard[] = {0x8b,0x81,0xfb,0x00,0x00,0x00,0x85,0xc0,0x75,0x35,0x8b,0x81,0x86,0x00,0x00,0x00,0x85,0xc0,0x74,0x09,0xf6,0x80,0x13,0x01,0x00,0x00,0x40,0x74,0x22};
    constexpr unsigned char kProductNamedUnitGuard[] = {0x8b,0x87,0xfb,0x00,0x00,0x00,0x85,0xc0,0x75,0x4e,0x8b,0x87,0x86,0x00,0x00,0x00,0x85,0xc0,0x74,0x0c,0xf7,0x80,0x10,0x01,0x00,0x00,0x00,0x00,0x00,0x40,0x74,0x38};
    constexpr unsigned char kProductCycleFindGuard[] = {0x8b,0x86,0xfb,0x00,0x00,0x00,0x85,0xc0,0x75,0x21,0x8b,0x86,0x86,0x00,0x00,0x00,0x85,0xc0,0x74,0x09,0xf6,0x80,0x13,0x01,0x00,0x00,0x40,0x74,0x0e};
    constexpr unsigned char kProductCycleNextGuard[] = {0x8b,0x86,0xfb,0x00,0x00,0x00,0x85,0xc0,0x75,0x16,0x8b,0x86,0x86,0x00,0x00,0x00,0x85,0xc0,0x74,0x18,0xf7,0x80,0x10,0x01,0x00,0x00,0x00,0x00,0x00,0x40,0x75,0x0c,0x81,0xc6,0x18,0x01,0x00,0x00,0x3b,0xf1,0x77,0x30,0xeb,0xb8};
    constexpr unsigned char kProductSquadFindGuard[] = {0x8b,0x82,0xfb,0x00,0x00,0x00,0x85,0xc0,0x75,0x49,0x8b,0x82,0x86,0x00,0x00,0x00,0x85,0xc0,0x74,0x0c,0xf7,0x80,0x10,0x01,0x00,0x00,0x00,0x00,0x00,0x40,0x74,0x33};
    constexpr unsigned char kProductSquadFilterGuard[] = {0x8b,0x81,0xfb,0x00,0x00,0x00,0x85,0xc0,0x75,0x30,0x8b,0x81,0x86,0x00,0x00,0x00,0x85,0xc0,0x74,0x0c,0xf7,0x80,0x10,0x01,0x00,0x00,0x00,0x00,0x00,0x40,0x74,0x1a};
    constexpr unsigned char kProductSquadSelectGuard[] = {0x8b,0x86,0xfb,0x00,0x00,0x00,0x85,0xc0,0x75,0x79,0x8b,0x86,0x86,0x00,0x00,0x00,0x85,0xc0,0x74,0x0c,0xf7,0x80,0x10,0x01,0x00,0x00,0x00,0x00,0x00,0x40,0x74,0x63};
    constexpr unsigned char kProductSquadQueryGuard[] = {0x8b,0x82,0xfb,0x00,0x00,0x00,0x85,0xc0,0x75,0x3e,0x8b,0x82,0x86,0x00,0x00,0x00,0x85,0xc0,0x74,0x0c,0xf7,0x80,0x10,0x01,0x00,0x00,0x00,0x00,0x00,0x40,0x74,0x28};
    constexpr unsigned char kProductSquadFilterQueryGuard[] = {0x8b,0x81,0xfb,0x00,0x00,0x00,0x85,0xc0,0x75,0x22,0x8b,0x81,0x86,0x00,0x00,0x00,0x85,0xc0,0x74,0x08,0x85,0x98,0x10,0x01,0x00,0x00,0x74,0x10};
    struct GuardSpan
    {
        unsigned address;
        const unsigned char* bytes;
        std::size_t length;
    };
    const GuardSpan kProductGuardSpans[] =
    {
        {0x0048d353u, kProductCursorGuard, sizeof(kProductCursorGuard)},
        {0x0048c864u, kProductSelectGuard, sizeof(kProductSelectGuard)},
        {0x0048c9d7u, kProductSanitizeGuard, sizeof(kProductSanitizeGuard)},
        {0x0048c4cdu, kProductRectangleGuard, sizeof(kProductRectangleGuard)},
        {0x0048ae36u, kProductTickSelectGuard, sizeof(kProductTickSelectGuard)},
        {0x0048bda7u, kProductAllSelectGuard, sizeof(kProductAllSelectGuard)},
        {0x0048bea7u, kProductSameTypeGuard, sizeof(kProductSameTypeGuard)},
        {0x0048bf93u, kProductCategoryGuard, sizeof(kProductCategoryGuard)},
        {0x0048c0c9u, kProductListSelectGuard, sizeof(kProductListSelectGuard)},
        {0x0048d6a0u, kProductNamedUnitGuard, sizeof(kProductNamedUnitGuard)},
        {0x0048d7edu, kProductCycleFindGuard, sizeof(kProductCycleFindGuard)},
        {0x0048d89au, kProductCycleNextGuard, sizeof(kProductCycleNextGuard)},
        {0x0048da3fu, kProductSquadFindGuard, sizeof(kProductSquadFindGuard)},
        {0x0048dac6u, kProductSquadFilterGuard, sizeof(kProductSquadFilterGuard)},
        {0x0048db4eu, kProductSquadSelectGuard, sizeof(kProductSquadSelectGuard)},
        {0x0048dc97u, kProductSquadQueryGuard, sizeof(kProductSquadQueryGuard)},
        {0x0048dd69u, kProductSquadFilterQueryGuard, sizeof(kProductSquadFilterQueryGuard)},
    };

    constexpr unsigned char kProductBirthContext[] = {0x8b,0x46,0x16,0x50,0x6a,0x01,0x51,0x8b,0xcc,0x68,0xec,0x12,0x50,0x00,0xe8,0xbb,0x5d,0x03,0x00,0xe8,0x16,0x84,0x03,0x00};
    constexpr unsigned char kProductMoveSettingContext[] = {0x8b,0x4c,0x24,0x08,0x8b,0x44,0x24,0x04,0x8b,0x51,0x36,0x8b,0x88,0x10,0x01,0x00,0x00,0x83,0xe2,0x03,0x81,0xe1,0xff,0xff,0xf3,0xff,0xc1,0xe2,0x12,0x0b,0xd1,0x89,0x90,0x10,0x01,0x00,0x00};
    constexpr unsigned char kProductFireSettingContext[] = {0x8b,0x44,0x24,0x08,0x53,0x55,0x8b,0x6c,0x24,0x0c,0x8b,0x48,0x36,0x56,0x8b,0x95,0x10,0x01,0x00,0x00,0x83,0xe1,0x03,0xc1,0xe1,0x14,0x81,0xe2,0xff,0xff,0xcf,0xff,0x57,0x0b,0xca,0x89,0x8d,0x10,0x01,0x00,0x00};
    constexpr unsigned char kProductSettingCompletionContext[] = {0x8b,0xc2,0x33,0xc1,0x25,0x00,0x00,0x0c,0x00,0x33,0xc1,0x89,0x87,0x10,0x01,0x00,0x00,0x8b,0x4d,0x16,0x8b,0x89,0x10,0x01,0x00,0x00,0x33,0xc8,0x81,0xe1,0x00,0x00,0x30,0x00,0x33,0xc8,0x8b,0x87,0x96,0x00,0x00,0x00,0x89,0x8f,0x10,0x01,0x00,0x00,0x83,0x38,0x00,0x74,0x15,0x80,0x78,0x73,0x01,0x75,0x0f,0x8b,0x45,0x16,0x8b,0x90,0xac,0x00,0x00,0x00,0x89,0x97,0xac,0x00,0x00,0x00};
    constexpr unsigned char kProductRallyContext[] = {0x8b,0x6c,0x24,0x20,0x33,0xdb,0x8b,0x45,0x16};
    constexpr unsigned char kProductRallyContinue[] = {0x8b,0x8f,0x10,0x01,0x00,0x00};
    constexpr unsigned char kProductSettingsLoadCaller[] = {0x8d,0x94,0x24,0xd0,0x00,0x00,0x00,0x8b,0xc8,0x52,0x57,0x56,0xe8,0x87,0x2e,0xfb,0xff};
    constexpr unsigned char kProductSettingsLoadTdf[] = {0x56,0x8b,0xcb,0xe8,0xfa,0xa6,0x07,0x00,0x6a,0x00,0x8b,0xcb,0xe8,0x61,0xa7,0x07,0x00,0x8d,0x54,0x24,0x18,0x6a,0x3a,0x52,0x8b,0xcb,0xe8,0xc3,0xa7,0x07,0x00,0x83,0xf8,0x3a,0x0f,0x85,0x3b,0x04,0x00,0x00};
    constexpr unsigned char kShareLoopContinue[] = {0x8b,0x44,0x24,0x18,0x83,0xc6,0x04,0x3b,0xf0,0x75,0xa9};
    const GuardSpan kProductSettingSpans[] =
    {
        {0x00402992u, kProductBirthContext, sizeof(kProductBirthContext)},
        {0x004030d0u, kProductMoveSettingContext, sizeof(kProductMoveSettingContext)},
        {0x00403100u, kProductFireSettingContext, sizeof(kProductFireSettingContext)},
        {0x00402e98u, kProductSettingCompletionContext, sizeof(kProductSettingCompletionContext)},
        {0x00402dd1u, kProductRallyContext, sizeof(kProductRallyContext)},
        {0x00402e6fu, kProductRallyContinue, sizeof(kProductRallyContinue)},
        {0x00487588u, kProductSettingsLoadCaller, sizeof(kProductSettingsLoadCaller)},
        {0x0043a49eu, kProductSettingsLoadTdf, sizeof(kProductSettingsLoadTdf)},
        {0x0049348bu, kShareLoopContinue, sizeof(kShareLoopContinue)}
    };

    bool Bytes(unsigned address, const unsigned char* expected, std::size_t size)
    {
        unsigned char actual[80] = {};
        SIZE_T read = 0;
        return size <= sizeof(actual) && ReadProcessMemory(GetCurrentProcess(),
            reinterpret_cast<const void*>(address), actual, size, &read) && read == size
            && std::memcmp(actual, expected, size) == 0;
    }

    bool Compatible()
    {
        for (unsigned i = 0; i < kHookCount; ++i)
            if (!Bytes(kSites[i].address, kSites[i].bytes, kSites[i].length)) return false;
        for (const GuardSpan& span : kProductGuardSpans)
            if (!Bytes(span.address, span.bytes, span.length)) return false;
        for (const GuardSpan& span : kProductSettingSpans)
            if (!Bytes(span.address, span.bytes, span.length)) return false;
        return Bytes(0x0048d340u, kCompareEbp, sizeof(kCompareEbp))
            && Bytes(0x0048c84du, kCompareEbp, sizeof(kCompareEbp))
            && Bytes(0x0041acf1u, kCompareMenu, sizeof(kCompareMenu))
            && Bytes(0x0048c9c4u, kCompareEdx, sizeof(kCompareEdx))
            && Bytes(0x0048c4b6u, kCompareEcx, sizeof(kCompareEcx))
            && Bytes(0x0048ae23u, kCompareTickSelect, sizeof(kCompareTickSelect))
            && Bytes(0x0048bd94u, kCompareEcx, sizeof(kCompareEcx))
            && Bytes(0x0048be94u, kCompareEdx, sizeof(kCompareEdx))
            && Bytes(0x0048bf80u, kCompareEdx, sizeof(kCompareEdx))
            && Bytes(0x0048c0b6u, kCompareEcx, sizeof(kCompareEcx))
            && Bytes(0x0048d68du, kCompareEdi, sizeof(kCompareEdi))
            && Bytes(0x0048d7dau, kCompareEsi, sizeof(kCompareEsi))
            && Bytes(0x0048d887u, kCompareEsi, sizeof(kCompareEsi))
            && Bytes(0x0048da2cu, kCompareEdx, sizeof(kCompareEdx))
            && Bytes(0x0048dab3u, kCompareEcx, sizeof(kCompareEcx))
            && Bytes(0x0048db37u, kCompareEsi, sizeof(kCompareEsi))
            && Bytes(0x0048dc84u, kCompareEdx, sizeof(kCompareEdx))
            && Bytes(0x0048dd56u, kCompareEcx, sizeof(kCompareEcx))
            && Bytes(0x0048db45u, kStatusTest, sizeof(kStatusTest))
            && Bytes(0x0048c85bu, kStatusTest, sizeof(kStatusTest))
            && Bytes(0x0041acffu, kStatusTest, sizeof(kStatusTest))
            && Bytes(0x0048c4c4u, kStatusTest, sizeof(kStatusTest))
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

    UnitOrdersStruct* GetFactoryProductOrder(UnitStruct* unit, bool allowCompleted)
    {
        __try { return FactoryProductOrderImpl(unit, allowCompleted); }
        __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
    }

    bool IsFactoryProduct(UnitStruct* unit, bool allowCompleted)
    {
        return GetFactoryProductOrder(unit, allowCompleted) != nullptr;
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
        IDDrawSurface::OutptTxt("[FactoryPrequeue] build=native-prequeue-v7");
    }

    void Shutdown()
    {
        g_installed = false;
        for (unsigned i = kHookCount; i > 0; --i) g_hooks[i-1].reset();
        ResetExplicitSettings();
    }
}
#else
namespace FactoryPrequeue
{
    void Install() {}
    void Shutdown() {}
    bool CanSelect(UnitStruct*) { return false; }
    UnitOrdersStruct* GetFactoryProductOrder(UnitStruct*, bool) { return nullptr; }
    bool IsFactoryProduct(UnitStruct*, bool) { return false; }
}
#endif
