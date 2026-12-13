#include "config.h"
#include "MexUpgrade.h"

#if MEX_UPGRADE_ENABLE
#include "MexUpgradeMenu.h"
#include "oddraw.h"
#include "iddrawsurface.h"
#include "tamem.h"
#include "tafunctions.h"
#include "taHPI.h"
#include "TAConfig.h"
#include "unitrotate.h"
#if CONSTRUCTION_KICKOUT_ENABLE
#include "ConstructionKickout.h"
#endif

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace
{
    constexpr unsigned kDefinitionEnabled = 0x00800000;
    constexpr unsigned kMaxOrders = 8192;
    constexpr int kMaxUpgradeFootprint = 32;
    constexpr unsigned kFeedbackTicks = 45;
    // Cursor probes and build input run on TA's main thread.
    static bool checkingSite = false;
    static bool hooksReady = false;

    struct SiteProbe
    {
        // Input probes preserve native placement scratch. A probe made
        // by the native build preview publishes its normal height/metal result.
        DWORD* const scratch = reinterpret_cast<DWORD*>(0x0051E684u);
        const DWORD height = scratch[0];
        const DWORD flags = scratch[1];
        const bool previous = checkingSite;
        const bool restoreScratch;

        explicit SiteProbe(bool restore = true) : restoreScratch(restore) { checkingSite = true; }
        ~SiteProbe()
        {
            if (restoreScratch)
            {
                scratch[0] = height;
                scratch[1] = flags;
            }
            checkingSite = previous;
        }
    };

    struct Upgrade
    {
        UnitStruct* constructor;
        UnitStruct* target;
        const char* replacement;
        int type;
        Position_Dword buildPos;
        std::vector<UnitStruct*> clearance;
    };

    // Keep a description of the order, not a pointer to an engine allocation.
    struct Feedback
    {
        const TAdynmemStruct* world;
        unsigned constructorSlot;
        short constructorType;
        unsigned action;
        unsigned start;
        int type;
        Position_Dword position;
    } feedback = {};

    struct UpgradePair
    {
        const char* from;
        const char* to;
    };
    constexpr UpgradePair kUpgrades[] = {
        {"ARMMEX", "ARMMOHO"}, {"CORMEX", "CORMOHO"},
        {"ARMUWMEX", "ARMUWMOHO"}, {"CORUWMEX", "CORUWMOHO"},
        {"ARMMOHO", "ARMMAS"}, {"CORMOHO", "CORMAS"},
        {"ARMUWMOHO", "ARMUWMAS"}, {"CORUWMOHO", "CORUWMAS"},
        {"ARMMEX", "ARMMAS"}, {"CORMEX", "CORMAS"},
        {"ARMUWMEX", "ARMUWMAS"}, {"CORUWMEX", "CORUWMAS"},
        {"ARMMEX", "CORMOHO"}, {"CORMEX", "ARMMOHO"},
        {"ARMUWMEX", "CORUWMOHO"}, {"CORUWMEX", "ARMUWMOHO"},
        {"ARMMOHO", "CORMAS"}, {"CORMOHO", "ARMMAS"},
        {"ARMUWMOHO", "CORUWMAS"}, {"CORUWMOHO", "ARMUWMAS"},
        {"ARMMEX", "CORMAS"}, {"CORMEX", "ARMMAS"},
        {"ARMUWMEX", "CORUWMAS"}, {"CORUWMEX", "ARMUWMAS"},
    };

    bool LiveOwned(const UnitStruct& unit, const PlayerStruct& owner)
    {
        // IsUnit is the movement object pointer. Buildings can be live without it.
        return unit.UnitID && unit.UnitType && unit.Owner_PlayerPtr0 == &owner
            && (unit.UnitSelected & 0x10000000) && !(unit.UnitSelected & 0x4000);
    }

    UnitStruct* SingleSelectedUnit(PlayerStruct& owner)
    {
        UnitStruct* selected = nullptr;
        for (UnitStruct* unit = owner.Units; unit <= owner.UnitsAry_End; ++unit)
        {
            if (!(unit->UnitSelected & UnitSelected_State) || !LiveOwned(*unit, owner)) continue;
            if (selected) return nullptr;
            selected = unit;
        }
        return selected;
    }

    const char* ReplacementName(const UnitDefStruct& oldDef)
    {
        for (const auto& pair : kUpgrades)
            if (_strnicmp(oldDef.UnitName, pair.from, sizeof(oldDef.UnitName)) == 0)
                return pair.to;
        return nullptr;
    }

    bool IsUpgradeReplacement(const UnitDefStruct& oldDef, const UnitDefStruct& replacement)
    {
        if (replacement.bmcode != 0 || replacement.extractsmetal <= oldDef.extractsmetal) return false;
        for (const auto& pair : kUpgrades)
            if (_strnicmp(oldDef.UnitName, pair.from, sizeof(oldDef.UnitName)) == 0
                && _strnicmp(replacement.UnitName, pair.to, sizeof(replacement.UnitName)) == 0) return true;
        return false;
    }

    const char* BuildMenuDirectory(const TAdynmemStruct& ta)
    {
        // GUI initialization (0x4914C2 -> 0x49FBA0) stores the mod's directory
        // here, with a trailing slash; GUI_Load reads it at 0x4AA989.
        static_assert(offsetof(GUIInfo, BuildMenuDirectory) == 0x9B6, "GUI directory layout changed");
        static_assert(sizeof(ta.desktopGUI.BuildMenuDirectory) == 256, "GUI directory size changed");
        return ta.desktopGUI.BuildMenuDirectory;
    }

    bool MenuFileContains(const std::string& path, const char* name)
    {
        char filename[260];
        if (path.size() >= sizeof(filename)) return false;
        std::memcpy(filename, path.c_str(), path.size() + 1);
        unsigned size = 0;
        char* data = readfile_HPI(filename, &size);
        if (!data) return false;
        const bool found = size <= 1024 * 1024
            && MexUpgradeMenu::ContainsBuildButton(data, size, name);
        freeTAMem(data);
        return found;
    }

    bool HasBuildMenuEntry(const TAdynmemStruct& ta, const UnitDefStruct& constructor,
        const char* name)
    {
        const char* directory = BuildMenuDirectory(ta);
        if (!directory || !constructor.GUINum) return false;
        size_t directoryLength = 0;
        while (directoryLength < 256 && directory[directoryLength]) ++directoryLength;
        if (!directoryLength || directoryLength == 256) return false;
        char unitName[sizeof(constructor.UnitName) + 1] = {};
        std::memcpy(unitName, constructor.UnitName, sizeof(constructor.UnitName));
        if (!unitName[0]) return false;

        // Cache only file names and answers, never live unit pointers. These
        // menus are immutable during a match; invalidate when its definitions
        // or world change, or the game clock restarts after returning to menu.
        static const TAdynmemStruct* world = nullptr;
        static const UnitDefStruct* definitions = nullptr;
        static unsigned lastTick = 0;
        static std::map<std::string, bool> menus;
        const unsigned tick = static_cast<unsigned>(ta.GameTime);
        if (world != &ta || definitions != ta.UnitDef || tick < lastTick)
        {
            menus.clear();
            world = &ta;
            definitions = ta.UnitDef;
        }
        lastTick = tick;
        std::string prefix(directory, directoryLength);
        if (prefix.back() != '\\' && prefix.back() != '/') prefix += '\\';
        prefix += unitName;
        const std::string key = prefix + ":" + std::to_string(constructor.GUINum)
            + ":" + std::to_string(constructor.UnitTypeMask_0 >> 31) + ":" + name;
        const auto cached = menus.find(key);
        if (cached != menus.end()) return cached->second;

        // The engine probes UnitName0.GUI separately, then records the first
        // missing numbered page in GUINum (0x42D80E through 0x42D8CB).
        // Its page-zero flag is also required by GUI selection (0x41B794).
        bool found = false;
        for (unsigned page = 0; page < constructor.GUINum && !found; ++page)
            if (page || (constructor.UnitTypeMask_0 & 0x80000000u))
                found = MenuFileContains(prefix + std::to_string(page) + ".GUI", name);
        if (menus.size() >= 512) menus.clear();
        menus.emplace(key, found);
        return found;
    }

    bool UnderBuildLimit(const PlayerStruct& owner, int type, int limit)
    {
        if (limit == -1) return true;
        if (limit <= 0) return false;
        // Native unit creation counts all occupied slots of this type, including nanoframes.
        for (const UnitStruct* unit = owner.Units; unit <= owner.UnitsAry_End; ++unit)
            if (unit->UnitID == type && --limit == 0) return false;
        return true;
    }

    bool ReplacementIntersectsTarget(const UnitStruct& old, const UnitDefStruct& def, int left, int top)
    {
        return def.FootX > 0 && def.FootY > 0
            && def.FootX <= kMaxUpgradeFootprint && def.FootY <= kMaxUpgradeFootprint
            && old.SizeFootX > 0 && old.SizeFootZ > 0 && old.XGridPos >= 0 && old.YGridPos >= 0
            && left < old.XGridPos + old.SizeFootX && left + def.FootX > old.XGridPos
            && top < old.YGridPos + old.SizeFootZ && top + def.FootY > old.YGridPos;
    }

    bool CanReclaim(UnitStruct* constructor, UnitStruct* target);

    UnitStruct* ClearanceExtractor(const TAdynmemStruct& ta, PlayerStruct& owner,
        UnitStruct& constructor, unsigned slot, int tileX, int tileY)
    {
        if (!slot || !ta.BeginUnitsArray_p || !ta.EndOfUnitsArray_p
            || ta.EndOfUnitsArray_p < ta.BeginUnitsArray_p
            || slot > static_cast<size_t>(ta.EndOfUnitsArray_p - ta.BeginUnitsArray_p)) return nullptr;
        auto& unit = ta.BeginUnitsArray_p[slot];
        if (&unit == &constructor || !LiveOwned(unit, owner) || unit.UnitType->bmcode != 0
            || unit.Nanoframe != 0.0f || unit.UnitType->extractsmetal <= 0
            || static_cast<unsigned short>(unit.UnitInGameIndex) != slot
            || unit.SizeFootX <= 0 || unit.SizeFootZ <= 0
            || tileX < unit.XGridPos || tileX >= unit.XGridPos + unit.SizeFootX
            || tileY < unit.YGridPos || tileY >= unit.YGridPos + unit.SizeFootZ
            || !CanReclaim(&constructor, &unit)) return nullptr;
        return &unit;
    }

    bool EvacuatesForBuild(const TAdynmemStruct& ta, const PlayerStruct& owner,
        unsigned slot, int tileX, int tileY)
    {
#if CONSTRUCTION_KICKOUT_ENABLE
        (void)tileX; (void)tileY;
        if (!slot || !ta.BeginUnitsArray_p || !ta.EndOfUnitsArray_p
            || ta.EndOfUnitsArray_p < ta.BeginUnitsArray_p
            || slot > static_cast<size_t>(ta.EndOfUnitsArray_p - ta.BeginUnitsArray_p)) return false;
        const auto& unit = ta.BeginUnitsArray_p[slot];
        // Match the existing construction kickout path, rather than infer
        // mobility from definition flags or movement speed. IsUnit is the
        // native movement object and the occupied map cell identifies it.
        return LiveOwned(unit, owner)
            && static_cast<unsigned short>(unit.UnitInGameIndex) == slot
            && ConstructionKickout::CanEvacuate(&unit, ta.LocalHumanPlayer_PlayerID);
#else
        (void)ta; (void)owner; (void)slot; (void)tileX; (void)tileY;
        return false;
#endif
    }

    bool CheckReplacementTile(const TAdynmemStruct& ta, PlayerStruct& owner,
        const UnitStruct& old, unsigned slot, const UnitDefStruct& def, int left, int top,
        Position_Dword& position, unsigned& blocker, UnitStruct& constructor,
        std::vector<UnitStruct*>& clearance, bool publishScratch = false)
    {
        clearance.clear();
        const SiteProbe probe(!publishScratch);
        if (publishScratch)
        {
            probe.scratch[0] = 0;
            probe.scratch[1] = 0;
        }
        if (!def.YardMap || !ta.FeatureMap || def.FootX <= 0 || def.FootY <= 0
            || def.FootX > kMaxUpgradeFootprint || def.FootY > kMaxUpgradeFootprint
            || left < 0 || top < 0
            || left + def.FootX > ta.FeatureMapSizeX || top + def.FootY > ta.FeatureMapSizeY)
            return false;

        char yard[kMaxUpgradeFootprint * kMaxUpgradeFootprint] = {};
        const size_t yardSize = static_cast<size_t>(def.FootX) * def.FootY;
        std::memcpy(yard, def.YardMap, yardSize);
        for (int row = 0; row < def.FootY; ++row)
        {
            for (int column = 0; column < def.FootX; ++column)
            {
                const int tileX = left + column, tileY = top + row;
                const unsigned occupant = ta.FeatureMap[tileY * ta.FeatureMapSizeX + tileX].occupyingUnitNumber;
                if (!occupant) continue;
                if (occupant == slot)
                {
                    if (tileX < old.XGridPos || tileX >= old.XGridPos + old.SizeFootX
                        || tileY < old.YGridPos || tileY >= old.YGridPos + old.SizeFootZ) return false;
                }
                else
                {
                    // Foreign/unknown occupants retain the native yard mask.
                    // TestGridSpot applies its current-sight rule before using
                    // occupancy; inspecting them here would expose fogged units.
                    if (!ta.BeginUnitsArray_p || !ta.EndOfUnitsArray_p
                        || ta.EndOfUnitsArray_p < ta.BeginUnitsArray_p
                        || occupant > static_cast<size_t>(ta.EndOfUnitsArray_p - ta.BeginUnitsArray_p)
                        || ta.BeginUnitsArray_p[occupant].Owner_PlayerPtr0 != &owner) continue;
                    if (EvacuatesForBuild(ta, owner, occupant, tileX, tileY))
                    {
                        // Match normal construction under movable own units.
                        // The existing MOBILEBUILD/VTOL blocked-area handlers
                        // perform evacuation later; a preview issues no orders
                        // and never turns a mobile occupant into a reclaim.
                        // Keep yard reservations and all terrain checks intact.
                        yard[row * def.FootX + column] &= ~0x06;
                        continue;
                    }
                    UnitStruct* building = ClearanceExtractor(ta, owner, constructor, occupant, tileX, tileY);
                    if (!building) { blocker = occupant; return false; }
                    // Only completed lower-tier extractors may be reclaimed.
                    // Every other building blocks the entire footprint,
                    // independently of the unit under the mouse pointer.
                    if (!IsUpgradeReplacement(*building->UnitType, def))
                    { blocker = occupant; return false; }
                    if (std::find(clearance.begin(), clearance.end(), building) == clearance.end())
                        clearance.push_back(building);
                }
                // Only the private preview mask changes. Native CanBuildAt
                // uses bits 0x07 for yard/occupancy checks; terrain, features,
                // water and slope checks retain their original mask bits.
                yard[row * def.FootX + column] &= ~0x07;
            }
        }
        UnitDefStruct preview = def;
        preview.YardMap = yard;
        const unsigned packed = (static_cast<unsigned>(top) << 16) | static_cast<unsigned>(left);
        if (!TestGridSpot(&preview, packed, slot, &owner)) return false;
        const auto gridHeight = reinterpret_cast<int (__cdecl*)()>(0x0047C780u);
        position.X = static_cast<unsigned short>(left * 16 + def.FootX * 8);
        position.Y = static_cast<unsigned short>(top * 16 + def.FootY * 8);
        position.Z = static_cast<unsigned short>(gridHeight());
        return true;
    }

    bool CanReclaim(UnitStruct* constructor, UnitStruct* target)
    {
        const auto canReclaim = reinterpret_cast<int (__thiscall*)(UnitStruct*, UnitStruct*)>(0x00489960u);
        return canReclaim(constructor, target) != 0;
    }

    UnitStruct* OwnedExtractor(TAdynmemStruct& ta, PlayerStruct& owner, unsigned slot)
    {
        if (!slot || slot > static_cast<size_t>(ta.EndOfUnitsArray_p - ta.BeginUnitsArray_p)) return nullptr;
        auto& unit = ta.BeginUnitsArray_p[slot];
        return LiveOwned(unit, owner) && static_cast<unsigned short>(unit.UnitInGameIndex) == slot
            && unit.Nanoframe == 0.0f && unit.UnitType->bmcode == 0 && unit.UnitType->extractsmetal > 0
            && ReplacementName(*unit.UnitType) ? &unit : nullptr;
    }

    // MEX_UPGRADE_PREPARED_STATE_BEGIN
    UnitStruct* SelectedPreparedConstructor(TAdynmemStruct* ta)
    {
        if (!ta || !DataShare || DataShare->TAProgress != TAInGame || DataShare->PlayingDemo
            || ta->PrepareOrder_Type != ordertype::BUILD || !ta->UnitDef || !ta->FeatureMap
            || !ta->BeginUnitsArray_p || !ta->EndOfUnitsArray_p
            || ta->EndOfUnitsArray_p < ta->BeginUnitsArray_p
            || ta->BuildUnitID <= 0 || static_cast<unsigned>(ta->BuildUnitID) >= ta->UNITINFOCount)
            return nullptr;
        const int player = ta->LocalHumanPlayer_PlayerID;
        if (player < 0 || player >= 10) return nullptr;
        auto& owner = ta->Players[player];
        if (!owner.PlayerInfo || (owner.PlayerInfo->PropertyMask & WATCH) || owner.My_PlayerType != Player_LocalHuman
            || !owner.Units || !owner.UnitsAry_End || owner.Units < ta->BeginUnitsArray_p
            || owner.UnitsAry_End > ta->EndOfUnitsArray_p || owner.UnitsAry_End < owner.Units)
            return nullptr;
        auto* constructor = SingleSelectedUnit(owner);
        if (!constructor || !constructor->IsUnit || constructor->Nanoframe != 0.0f
            || !(constructor->UnitType->UnitTypeMask_0 & builder) || constructor->UnitType->bmcode == 0)
            return nullptr;
        const unsigned slot = static_cast<unsigned short>(constructor->UnitInGameIndex);
        if (!slot || slot > static_cast<size_t>(ta->EndOfUnitsArray_p - ta->BeginUnitsArray_p)
            || &ta->BeginUnitsArray_p[slot] != constructor) return nullptr;
        const auto& definition = ta->UnitDef[ta->BuildUnitID];
        if (definition.bmcode != 0 || definition.extractsmetal <= 0
            || !(definition.UnitTypeMask_0 & kDefinitionEnabled)
            || !HasBuildMenuEntry(*ta, *constructor->UnitType, definition.UnitName)) return nullptr;
        return constructor;
    }

    bool PreparedBuildPosition(const UnitDefStruct& definition, int left, int top, Position_Dword& position)
    {
        if (definition.FootX <= 0 || definition.FootY <= 0
            || definition.FootX > kMaxUpgradeFootprint || definition.FootY > kMaxUpgradeFootprint) return false;
        const int x = left * 16 + definition.FootX * 8;
        const int y = top * 16 + definition.FootY * 8;
        if (x < 0 || x > 65535 || y < 0 || y > 65535) return false;
        position = {};
        position.X = static_cast<unsigned short>(x);
        position.Y = static_cast<unsigned short>(y);
        return true;
    }

    bool PreparedBuildCell(const UnitDefStruct& definition, const Position_Dword& pointer,
        int& left, int& top, Position_Dword& position)
    {
        if (definition.FootX <= 0 || definition.FootY <= 0
            || definition.FootX > kMaxUpgradeFootprint || definition.FootY > kMaxUpgradeFootprint) return false;
        const int x = static_cast<int>(pointer.X) + 8 - definition.FootX * 8;
        const int y = static_cast<int>(pointer.Y) + 8 - definition.FootY * 8;
        left = x >= 0 ? x / 16 : -((15 - x) / 16);
        top = y >= 0 ? y / 16 : -((15 - y) / 16);
        return PreparedBuildPosition(definition, left, top, position);
    }

    bool FindPreparedUpgrade(TAdynmemStruct& ta, UnitStruct& constructor, int left, int top, Upgrade& upgrade)
    {
        upgrade = {};
        const int type = ta.BuildUnitID;
        const auto& definition = ta.UnitDef[type];
        Position_Dword position = {};
        if (!PreparedBuildPosition(definition, left, top, position)) return false;
        auto& owner = ta.Players[ta.LocalHumanPlayer_PlayerID];
        const int firstX = (std::max)(0, left), firstY = (std::max)(0, top);
        const int lastX = (std::min)(ta.FeatureMapSizeX, left + definition.FootX);
        const int lastY = (std::min)(ta.FeatureMapSizeY, top + definition.FootY);
        // Only the requested footprint is authoritative. Hovered units,
        // cursor latches and faction inference never choose an explicit build.
        for (int y = firstY; y < lastY; ++y)
            for (int x = firstX; x < lastX; ++x)
                if (auto* anchor = OwnedExtractor(ta, owner,
                    ta.FeatureMap[y * ta.FeatureMapSizeX + x].occupyingUnitNumber))
                    if (IsUpgradeReplacement(*anchor->UnitType, definition)
                        && ReplacementIntersectsTarget(*anchor, definition, left, top))
                    {
                        upgrade = {&constructor, anchor, definition.UnitName, type, position, {}};
                        return true;
                    }
        return false;
    }

    bool FootprintHasBlockingBuilding(const TAdynmemStruct& ta, const PlayerStruct& owner,
        const UnitDefStruct& definition, int left, int top)
    {
        if (!ta.FeatureMap || !ta.BeginUnitsArray_p || !ta.EndOfUnitsArray_p
            || ta.EndOfUnitsArray_p < ta.BeginUnitsArray_p) return false;
        if (definition.FootX <= 0 || definition.FootY <= 0
            || definition.FootX > kMaxUpgradeFootprint || definition.FootY > kMaxUpgradeFootprint
            || left < 0 || top < 0 || left + definition.FootX > ta.FeatureMapSizeX
            || top + definition.FootY > ta.FeatureMapSizeY) return true;
        for (int y = top; y < top + definition.FootY; ++y)
            for (int x = left; x < left + definition.FootX; ++x)
            {
                const unsigned slot = ta.FeatureMap[y * ta.FeatureMapSizeX + x].occupyingUnitNumber;
                if (!slot) continue;
                // Only our own buildings are unconditionally known. Native
                // TestGridSpot decides other players' occupancy using sight.
                if (slot > static_cast<size_t>(ta.EndOfUnitsArray_p - ta.BeginUnitsArray_p)) continue;
                const auto& unit = ta.BeginUnitsArray_p[slot];
                if (unit.Owner_PlayerPtr0 != &owner) continue;
                if (EvacuatesForBuild(ta, owner, slot, x, y)) continue;
                if (!unit.UnitType) return true;
                if (unit.UnitType->bmcode != 0) continue;
                if (!LiveOwned(unit, owner) || unit.Nanoframe != 0.0f
                    || static_cast<unsigned short>(unit.UnitInGameIndex) != slot
                    || !IsUpgradeReplacement(*unit.UnitType, definition)) return true;
            }
        return false;
    }

    bool PreparePreparedUpgrade(TAdynmemStruct& ta, Upgrade& upgrade, int left, int top, bool publishScratch)
    {
        auto& constructor = *upgrade.constructor;
        auto& target = *upgrade.target;
        auto& owner = *target.Owner_PlayerPtr0;
        const auto& definition = ta.UnitDef[upgrade.type];
        if (!IsUpgradeReplacement(*target.UnitType, definition)
            || !CanReclaim(&constructor, &target)
            || !UnderBuildLimit(owner, upgrade.type, definition.buildLimit))
        {
            if (publishScratch)
            {
                const SiteProbe probe(false);
                probe.scratch[0] = 0; probe.scratch[1] = 0;
            }
            return false;
        }
        unsigned blocker = 0;
        const bool valid = CheckReplacementTile(ta, owner, target,
            static_cast<unsigned short>(target.UnitInGameIndex), definition, left, top,
            upgrade.buildPos, blocker, constructor, upgrade.clearance, publishScratch);
        return valid;
    }
    // MEX_UPGRADE_PREPARED_STATE_END

    unsigned char ActionIndex(const char* name)
    {
        const auto lookup = reinterpret_cast<unsigned char* (__thiscall*)(unsigned char*, const char*)>(0x00438760u);
        unsigned char index = 0;
        lookup(&index, name);
        return index;
    }

    // ORDERS_NewMainOrder2Unit, also used by native GUI_IssueMobileBuildOrder.
    using Dispatch = void (__stdcall*)(unsigned, int, UnitStruct*, UnitStruct*, const Position_Dword*, int, int);
    const auto Send = reinterpret_cast<Dispatch>(0x0043AFC0u);
    // IssueOrCancelOrder (0x43AFC0) does only its duplicate-toggle scan before
    // calling this same native AddOrder helper with all seven args unchanged.
    // Append bypasses that toggle, not the native order/replication path.
    const auto Append = reinterpret_cast<Dispatch>(0x0043ADC0u);
    const auto Remove = reinterpret_cast<void (__stdcall*)(UnitStruct*, UnitOrdersStruct*)>(0x00439F80u);

    struct Actions { unsigned reclaim, build; };

    Actions UpgradeActions(const UnitStruct& constructor)
    {
        const bool air = (constructor.UnitType->UnitTypeMask_0 & canfly) != 0;
        return {ActionIndex(air ? "VTOL_RECLAIMUNIT" : "RECLAIMUNIT"),
            ActionIndex(air ? "VTOL_MOBILEBUILD" : "MOBILEBUILD")};
    }

    bool IsBuildAt(const UnitOrdersStruct* order, unsigned action, int type, const Position_Dword& position)
    {
        return order && order->COBHandler_index == action && order->BuildUnitID == static_cast<unsigned>(type)
            && order->Pos.X == position.X && order->Pos.Y == position.Y && order->Pos.Z == position.Z;
    }

    bool IsReplacementBuild(const TAdynmemStruct& ta, const UnitOrdersStruct& build,
        const UnitStruct& target, const char* replacement)
    {
        if (!ta.UnitDef || !build.BuildUnitID || build.BuildUnitID >= ta.UNITINFOCount
            || build.State != 0 || build.AttackTargat) return false;
        const auto& def = ta.UnitDef[build.BuildUnitID];
        (void)replacement; // The actual queued definition may skip a tier or change faction.
        if (!target.UnitType || !IsUpgradeReplacement(*target.UnitType, def)) return false;
        const int x = static_cast<int>(build.Pos.X) - def.FootX * 8;
        const int y = static_cast<int>(build.Pos.Y) - def.FootY * 8;
        if (x < 0 || y < 0 || x % 16 || y % 16 || build.Pos.x_ || build.Pos.y_) return false;
        const int left = x / 16, top = y / 16;
        return ReplacementIntersectsTarget(target, def, left, top)
            && left + def.FootX <= ta.FeatureMapSizeX && top + def.FootY <= ta.FeatureMapSizeY;
    }

    // MEX_UPGRADE_BATCH_STATE_BEGIN
    // Non-owning addresses are compared against freshly walked native lists;
    // no retained order pointer is dereferenced after a native queue mutation.
    struct OrderIdentity
    {
        std::uintptr_t address = 0, target = 0;
        unsigned action = 0, start = 0, type = 0;
        Position_Dword position = {};
    };
    struct UpgradeBatch
    {
        unsigned constructorSlot = 0, targetSlot = 0;
        short constructorType = 0, targetType = 0;
        const UnitDefStruct* constructorDef = nullptr;
        const UnitDefStruct* targetDef = nullptr;
        std::vector<OrderIdentity> orders;
    };
    constexpr size_t kMaxUpgradeBatches = 256;
    static std::vector<UpgradeBatch> upgradeBatches;
    static const TAdynmemStruct* batchWorld = nullptr;
    static const UnitDefStruct* batchDefinitions = nullptr;
    static const UnitStruct* batchUnits = nullptr;
    static unsigned batchTick = 0;
    static int batchPlayer = -1;

    bool SameOrderPosition(const Position_Dword& a, const Position_Dword& b)
    {
        return a.X == b.X && a.Y == b.Y && a.Z == b.Z
            && a.x_ == b.x_ && a.y_ == b.y_ && a.z_ == b.z_;
    }
    OrderIdentity DescribeOrder(const UnitOrdersStruct& order)
    {
        OrderIdentity result;
        result.address = reinterpret_cast<std::uintptr_t>(&order);
        result.target = reinterpret_cast<std::uintptr_t>(order.AttackTargat);
        result.action = order.COBHandler_index; result.start = order.StartTime;
        result.type = order.BuildUnitID; result.position = order.Pos;
        return result;
    }
    bool SameOrderIdentity(const OrderIdentity& a, const OrderIdentity& b)
    {
        return a.address == b.address && a.target == b.target && a.action == b.action
            && a.start == b.start && a.type == b.type && SameOrderPosition(a.position, b.position);
    }
    bool CaptureOrderList(const UnitStruct& constructor, std::vector<OrderIdentity>& orders)
    {
        orders.clear();
        for (auto* order = constructor.UnitOrders; order; order = order->NextOrder)
        {
            if (orders.size() >= kMaxOrders || order->Unit_ptr != &constructor) return false;
            orders.push_back(DescribeOrder(*order));
        }
        return true;
    }
    UnitOrdersStruct* FindOwnedOrder(const UnitStruct& constructor, const OrderIdentity& identity)
    {
        unsigned scanned = 0;
        for (auto* order = constructor.UnitOrders; order && scanned++ < kMaxOrders; order = order->NextOrder)
        {
            if (reinterpret_cast<std::uintptr_t>(order) != identity.address
                || order->Unit_ptr != &constructor || order->COBHandler_index != identity.action
                || order->StartTime != identity.start || order->BuildUnitID != identity.type) continue;
            const auto target = reinterpret_cast<std::uintptr_t>(order->AttackTargat);
            // Native UnitRef clears a reclaim's target when that building dies.
            if (target != identity.target && (target || !identity.target)) continue;
            if (identity.type && !SameOrderPosition(order->Pos, identity.position)) continue;
            return order;
        }
        return nullptr;
    }
    UnitStruct* BatchConstructor(const TAdynmemStruct& ta, const UpgradeBatch& batch)
    {
        if (!ta.BeginUnitsArray_p || !ta.EndOfUnitsArray_p
            || ta.EndOfUnitsArray_p < ta.BeginUnitsArray_p || !batch.constructorSlot
            || batch.constructorSlot > static_cast<size_t>(ta.EndOfUnitsArray_p - ta.BeginUnitsArray_p)
            || ta.LocalHumanPlayer_PlayerID < 0 || ta.LocalHumanPlayer_PlayerID >= 10) return nullptr;
        auto& unit = ta.BeginUnitsArray_p[batch.constructorSlot];
        auto& owner = ta.Players[ta.LocalHumanPlayer_PlayerID];
        return LiveOwned(unit, owner) && unit.UnitID == batch.constructorType
            && unit.UnitType == batch.constructorDef
            && static_cast<unsigned short>(unit.UnitInGameIndex) == batch.constructorSlot ? &unit : nullptr;
    }
    void RefreshUpgradeBatches(TAdynmemStruct& ta)
    {
        const unsigned tick = static_cast<unsigned>(ta.GameTime);
        if (batchWorld != &ta || batchDefinitions != ta.UnitDef || batchUnits != ta.BeginUnitsArray_p
            || batchPlayer != ta.LocalHumanPlayer_PlayerID || tick < batchTick)
            upgradeBatches.clear();
        batchWorld = &ta; batchDefinitions = ta.UnitDef; batchUnits = ta.BeginUnitsArray_p;
        batchPlayer = ta.LocalHumanPlayer_PlayerID; batchTick = tick;
        upgradeBatches.erase(std::remove_if(upgradeBatches.begin(), upgradeBatches.end(),
            [&](const UpgradeBatch& batch) {
                auto* constructor = BatchConstructor(ta, batch);
                auto* build = constructor && !batch.orders.empty()
                    ? FindOwnedOrder(*constructor, batch.orders.back()) : nullptr;
                return !build || build->State != 0;
            }), upgradeBatches.end());
    }
    void RemoveOwnedOrders(UnitStruct& constructor, const std::vector<OrderIdentity>& orders)
    {
        // Remove the build first, then its prerequisites in reverse order.
        for (auto it = orders.rbegin(); it != orders.rend(); ++it)
            if (auto* order = FindOwnedOrder(constructor, *it)) Remove(&constructor, order);
    }
    void SendUpgradeOrder(unsigned action, bool append, UnitStruct& constructor, UnitStruct* target,
        const Position_Dword& position, int type)
    {
        if (append) Append(action, 1, &constructor, target, &position, type, 0);
        else Send(action, append ? 1 : 0, &constructor, target, &position, type, 0);
    }
    UnitOrdersStruct* FindAddedOrder(UnitStruct& constructor, const std::vector<OrderIdentity>& before,
        unsigned action, UnitStruct* target, const Position_Dword& position, int type, bool replace)
    {
        UnitOrdersStruct* reused = nullptr;
        unsigned scanned = 0;
        for (auto* order = constructor.UnitOrders; order && scanned++ < kMaxOrders; order = order->NextOrder)
        {
            if (order->Unit_ptr != &constructor || order->COBHandler_index != action
                || order->AttackTargat != target || order->BuildUnitID != static_cast<unsigned>(type)
                || !SameOrderPosition(order->Pos, position)) continue;
            const auto identity = DescribeOrder(*order);
            if (std::none_of(before.begin(), before.end(), [&](const OrderIdentity& old) {
                return SameOrderIdentity(old, identity);
            })) return order;
            // A plain command may free/reallocate the same node in this tick.
            if (replace) reused = order;
        }
        return reused;
    }
    void RemoveNewRequestOrders(UnitStruct& constructor, const std::vector<OrderIdentity>& before,
        unsigned action, UnitStruct* target, int type, bool replace)
    {
        unsigned removals = 0;
        for (;;)
        {
            UnitOrdersStruct* victim = nullptr;
            unsigned scanned = 0;
            for (auto* order = constructor.UnitOrders; order && scanned++ < kMaxOrders; order = order->NextOrder)
            {
                if (order->Unit_ptr != &constructor || order->COBHandler_index != action
                    || order->AttackTargat != target || order->BuildUnitID != static_cast<unsigned>(type)) continue;
                const auto identity = DescribeOrder(*order);
                if (replace || std::none_of(before.begin(), before.end(), [&](const OrderIdentity& old) {
                    return SameOrderIdentity(old, identity);
                })) { victim = order; break; }
            }
            if (!victim || removals++ >= kMaxOrders) return;
            Remove(&constructor, victim);
        }
    }

    bool CancelPreparedAtPosition(TAdynmemStruct& ta, UnitStruct& constructor, int type,
        const Position_Dword& position, bool* blocked = nullptr)
    {
        if (blocked) *blocked = false;
        RefreshUpgradeBatches(ta);
        for (auto it = upgradeBatches.begin(); it != upgradeBatches.end(); ++it)
        {
            if (BatchConstructor(ta, *it) != &constructor || it->orders.empty()) continue;
            auto* build = FindOwnedOrder(constructor, it->orders.back());
            if (!build || build->BuildUnitID != static_cast<unsigned>(type)
                || build->Pos.X != position.X || build->Pos.Y != position.Y) continue;
            // A foreign building may have appeared since the group was queued.
            // Apply the same native sight/yard probe before cancelling: red
            // placement clicks must leave the complete group untouched. Slot
            // zero masks no anchor, so this also works after the old mex is gone
            // while retaining normal own-mobile move-aside handling.
            const auto& definition = ta.UnitDef[type];
            const int x = static_cast<int>(position.X) - definition.FootX * 8;
            const int y = static_cast<int>(position.Y) - definition.FootY * 8;
            UnitStruct noAnchor = {};
            Position_Dword checked = position;
            unsigned blocker = 0;
            std::vector<UnitStruct*> clearance;
            bool valid = false;
            if (x >= 0 && y >= 0 && x % 16 == 0 && y % 16 == 0)
                try
                {
                    valid = CheckReplacementTile(ta, *constructor.Owner_PlayerPtr0, noAnchor, 0,
                        definition, x / 16, y / 16, checked, blocker, constructor, clearance);
                }
                catch (...) { valid = false; }
            if (!valid)
            {
                if (blocked) *blocked = true;
                return false;
            }
            RemoveOwnedOrders(constructor, it->orders);
            upgradeBatches.erase(it);
            return true;
        }
        return false;
    }
    // MEX_UPGRADE_BATCH_STATE_END

    bool CancelUpgrade(TAdynmemStruct& ta, const Upgrade& upgrade, Actions actions)
    {
        RefreshUpgradeBatches(ta);
        auto& constructor = *upgrade.constructor;
        bool exactBatch = false;
        if (upgrade.type > 0)
            for (auto it = upgradeBatches.begin(); it != upgradeBatches.end(); ++it)
            {
                if (BatchConstructor(ta, *it) != &constructor || it->orders.empty()) continue;
                auto* queued = FindOwnedOrder(constructor, it->orders.back());
                if (!queued || queued->COBHandler_index != actions.build
                    || queued->BuildUnitID != static_cast<unsigned>(upgrade.type)
                    || queued->Pos.X != upgrade.buildPos.X || queued->Pos.Y != upgrade.buildPos.Y
                    || !IsReplacementBuild(ta, *queued, *upgrade.target, upgrade.replacement)) continue;
                RemoveOwnedOrders(constructor, it->orders);
                upgradeBatches.erase(it);
                exactBatch = true;
                break;
            }
        if (!exactBatch)
        {
            UnitOrdersStruct* reclaim = nullptr;
            UnitOrdersStruct* build = nullptr;
            unsigned scanned = 0;
            for (auto* order = constructor.UnitOrders; order && scanned++ < kMaxOrders; order = order->NextOrder)
            {
                auto* next = order->NextOrder;
                if (order->COBHandler_index == actions.reclaim && order->AttackTargat == upgrade.target
                    && next && order->Unit_ptr == &constructor && next->Unit_ptr == &constructor
                    && next->COBHandler_index == actions.build
                    && IsReplacementBuild(ta, *next, *upgrade.target, upgrade.replacement)
                    && (!upgrade.type || (next->BuildUnitID == static_cast<unsigned>(upgrade.type)
                        && next->Pos.X == upgrade.buildPos.X && next->Pos.Y == upgrade.buildPos.Y)))
                { reclaim = order; build = next; break; }
            }
            if (!build) return false;

            bool removedBatch = false;
            for (auto it = upgradeBatches.begin(); it != upgradeBatches.end(); ++it)
            {
                if (BatchConstructor(ta, *it) != &constructor
                    || it->targetSlot != static_cast<unsigned short>(upgrade.target->UnitInGameIndex)
                    || it->targetType != upgrade.target->UnitID || it->targetDef != upgrade.target->UnitType
                    || it->orders.size() < 2 || FindOwnedOrder(constructor, it->orders.back()) != build) continue;
                RemoveOwnedOrders(constructor, it->orders);
                upgradeBatches.erase(it);
                removedBatch = true;
                break;
            }
            if (!removedBatch)
            {
                // Saved queues have no local ownership record for the clearance
                // prefix. Do not remove its build while leaving destructive work
                // behind, or guess that an earlier manual reclaim belongs to it.
                const auto& definition = ta.UnitDef[build->BuildUnitID];
                const int left = (static_cast<int>(build->Pos.X) - definition.FootX * 8) / 16;
                const int top = (static_cast<int>(build->Pos.Y) - definition.FootY * 8) / 16;
                unsigned checked = 0;
                for (auto* earlier = constructor.UnitOrders; earlier && earlier != reclaim
                    && checked++ < kMaxOrders; earlier = earlier->NextOrder)
                {
                    const auto* building = earlier->AttackTargat;
                    if (earlier->COBHandler_index != actions.reclaim || !building
                        || building < ta.BeginUnitsArray_p || building > ta.EndOfUnitsArray_p
                        || !building->UnitType || building->UnitType->bmcode != 0) continue;
                    if (building->XGridPos < left + definition.FootX
                        && building->XGridPos + building->SizeFootX > left
                        && building->YGridPos < top + definition.FootY
                        && building->YGridPos + building->SizeFootZ > top)
                    {
                        IDDrawSurface::OutptTxt("[MexUpgrade] restored clearance queue: use Stop to cancel safely");
                        return true;
                    }
                }
                // Legacy two-command queues remain safe to cancel as a pair.
                Remove(&constructor, build);
                Remove(&constructor, reclaim);
            }
        }
        static unsigned cancelledLogs = 0;
        if (cancelledLogs < 32)
        {
            ++cancelledLogs;
            IDDrawSurface::OutptFmtTxt("[MexUpgrade] cancelled builder=%u extractor=%u",
                static_cast<unsigned short>(constructor.UnitInGameIndex),
                static_cast<unsigned short>(upgrade.target->UnitInGameIndex));
        }
        return true;
    }

    void TagPreparedRotation(UnitOrdersStruct* order, int type)
    {
        if (auto* rotation = CUnitRotate::GetInstance())
        {
            int facing = rotation->GetRotation();
            if (!rotation->IsRotationAllowed(static_cast<unsigned>(type), facing)) facing = 0;
            rotation->TagOrderRotation(order, facing);
        }
    }

    void SortReclaimsFromEdges(const TAdynmemStruct& ta, const UnitStruct& constructor,
        std::vector<UnitStruct*>& targets)
    {
        // This orders only the already validated replacement targets. It does
        // not claim a native path, or reclaim an adjacent building for access.
        const auto distance = [&constructor](const UnitStruct* unit) {
            const std::int64_t x = constructor.XPos, y = constructor.YPos;
            const std::int64_t left = static_cast<std::int64_t>(unit->XGridPos) * 16;
            const std::int64_t top = static_cast<std::int64_t>(unit->YGridPos) * 16;
            const std::int64_t right = left + static_cast<std::int64_t>(unit->SizeFootX) * 16;
            const std::int64_t bottom = top + static_cast<std::int64_t>(unit->SizeFootZ) * 16;
            const std::int64_t dx = x < left ? left - x : x > right ? x - right : 0;
            const std::int64_t dy = y < top ? top - y : y > bottom ? y - bottom : 0;
            return dx * dx + dy * dy;
        };
        std::sort(targets.begin(), targets.end(), [&](const UnitStruct* a, const UnitStruct* b) {
            const auto da = distance(a), db = distance(b);
            return da != db ? da < db : static_cast<unsigned short>(a->UnitInGameIndex)
                < static_cast<unsigned short>(b->UnitInGameIndex);
        });
        if (targets.size() < 2 || !ta.FeatureMap || !ta.BeginUnitsArray_p || !ta.EndOfUnitsArray_p
            || ta.EndOfUnitsArray_p < ta.BeginUnitsArray_p
            || ta.FeatureMapSizeX <= 0 || ta.FeatureMapSizeY <= 0) return;

        int left = ta.FeatureMapSizeX, top = ta.FeatureMapSizeY, right = 0, bottom = 0;
        for (const auto* unit : targets)
        {
            if (unit->XGridPos < 0 || unit->YGridPos < 0 || unit->SizeFootX <= 0 || unit->SizeFootZ <= 0
                || unit->XGridPos + unit->SizeFootX > ta.FeatureMapSizeX
                || unit->YGridPos + unit->SizeFootZ > ta.FeatureMapSizeY) return;
            left = (std::min)(left, static_cast<int>(unit->XGridPos));
            top = (std::min)(top, static_cast<int>(unit->YGridPos));
            right = (std::max)(right, unit->XGridPos + unit->SizeFootX);
            bottom = (std::max)(bottom, unit->YGridPos + unit->SizeFootZ);
        }
        left = (std::max)(0, left - 1); top = (std::max)(0, top - 1);
        right = (std::min)(ta.FeatureMapSizeX, right + 1);
        bottom = (std::min)(ta.FeatureMapSizeY, bottom + 1);
        const int width = right - left, height = bottom - top;
        constexpr int maximumSide = kMaxUpgradeFootprint * 3 + 2;
        if (width <= 0 || height <= 0 || width > maximumSide || height > maximumSide) return;

        // Include owned neighbours outside the replacement footprint. A local
        // group's leftmost mex can still be in the middle of a larger pack.
        // Other players' occupancy must not influence our emitted order through
        // fog. Native placement and pathfinding decide those obstacles later.
        const size_t area = static_cast<size_t>(width) * height;
        std::vector<int> cells(area, 0);
        for (int y = top; y < bottom; ++y)
            for (int x = left; x < right; ++x)
            {
                const unsigned slot = ta.FeatureMap[static_cast<size_t>(y) * ta.FeatureMapSizeX + x].occupyingUnitNumber;
                if (!slot) continue;
                const bool valid = slot <= static_cast<size_t>(ta.EndOfUnitsArray_p - ta.BeginUnitsArray_p);
                if (valid && ta.BeginUnitsArray_p[slot].Owner_PlayerPtr0 == constructor.Owner_PlayerPtr0
                    && &ta.BeginUnitsArray_p[slot] != &constructor && !ta.BeginUnitsArray_p[slot].IsUnit)
                    cells[static_cast<size_t>(y - top) * width + x - left] = -1;
            }
        const auto fillTarget = [&](size_t i, int value) {
            const auto& unit = *targets[i];
            for (int y = unit.YGridPos; y < unit.YGridPos + unit.SizeFootZ; ++y)
                for (int x = unit.XGridPos; x < unit.XGridPos + unit.SizeFootX; ++x)
                    cells[static_cast<size_t>(y - top) * width + x - left] = value;
        };
        for (size_t i = 0; i < targets.size(); ++i) fillTarget(i, static_cast<int>(i + 1));
        std::vector<unsigned char> remaining(targets.size(), 1), reached(area, 0);
        std::vector<size_t> flood;
        std::vector<UnitStruct*> ordered;
        flood.reserve(area); ordered.reserve(targets.size());
        // Bounded work even for malformed or winding arrangements. Any targets
        // without an exposed edge retain the deterministic nearest-first order.
        for (int layer = 0; layer < maximumSide && ordered.size() < targets.size(); ++layer)
        {
            std::fill(reached.begin(), reached.end(), 0); flood.clear();
            const auto visit = [&](int x, int y) {
                if (x < 0 || x >= width || y < 0 || y >= height) return;
                const size_t cell = static_cast<size_t>(y) * width + x;
                if (cells[cell] || reached[cell]) return;
                reached[cell] = 1; flood.push_back(cell);
            };
            for (int x = 0; x < width; ++x) { visit(x, 0); visit(x, height - 1); }
            for (int y = 0; y < height; ++y) { visit(0, y); visit(width - 1, y); }
            visit(constructor.XPos / 16 - left, constructor.YPos / 16 - top);
            for (size_t next = 0; next < flood.size(); ++next)
            {
                const int x = static_cast<int>(flood[next] % width), y = static_cast<int>(flood[next] / width);
                visit(x - 1, y); visit(x + 1, y); visit(x, y - 1); visit(x, y + 1);
            }
            const auto exposed = [&](int x, int y) {
                return x >= 0 && x < width && y >= 0 && y < height
                    && reached[static_cast<size_t>(y) * width + x] != 0;
            };
            const size_t previous = ordered.size();
            for (size_t i = 0; i < targets.size(); ++i)
            {
                if (!remaining[i]) continue;
                const auto& unit = *targets[i];
                const int x0 = unit.XGridPos - left, y0 = unit.YGridPos - top;
                const int x1 = x0 + unit.SizeFootX, y1 = y0 + unit.SizeFootZ;
                bool edge = false;
                for (int x = x0; x < x1 && !edge; ++x) edge = exposed(x, y0 - 1) || exposed(x, y1);
                for (int y = y0; y < y1 && !edge; ++y) edge = exposed(x0 - 1, y) || exposed(x1, y);
                if (edge) { ordered.push_back(targets[i]); remaining[i] = 0; }
            }
            if (ordered.size() == previous) break;
            // Clear the entire layer together, so newly exposed interior mexes
            // cannot overtake another mex from the same original outside layer.
            for (size_t i = 0; i < targets.size(); ++i) if (!remaining[i]) fillTarget(i, 0);
        }
        for (size_t i = 0; i < targets.size(); ++i) if (remaining[i]) ordered.push_back(targets[i]);
        targets.swap(ordered);
    }

    bool QueueUpgrade(TAdynmemStruct& ta, const Upgrade& upgrade, Actions actions, bool shift, bool prepared = false,
        bool* applied = nullptr)
    {
        if (applied) *applied = false;
        RefreshUpgradeBatches(ta);
        auto& constructor = *upgrade.constructor;
        auto& target = *upgrade.target;
        const int type = upgrade.type;
        const auto& buildPos = upgrade.buildPos;
        const unsigned reclaim = actions.reclaim, build = actions.build;
        if (!reclaim || !build || !ta.UnitDef || type <= 0 || static_cast<unsigned>(type) >= ta.UNITINFOCount
            || upgrade.clearance.size() > kMaxUpgradeFootprint * kMaxUpgradeFootprint) return false;
        const auto& definition = ta.UnitDef[type];
        const int x = static_cast<int>(buildPos.X) - definition.FootX * 8;
        const int y = static_cast<int>(buildPos.Y) - definition.FootY * 8;
        if (x < 0 || y < 0 || x % 16 || y % 16 || buildPos.x_ || buildPos.y_
            || !ReplacementIntersectsTarget(target, definition, x / 16, y / 16)) return false;
        const int left = x / 16, top = y / 16;

        // Validate every destruction target before issuing any native command.
        for (size_t i = 0; i < upgrade.clearance.size(); ++i)
        {
            auto* building = upgrade.clearance[i];
            if (!building || building == &constructor || building == &target
                || building < ta.BeginUnitsArray_p || building > ta.EndOfUnitsArray_p
                || !LiveOwned(*building, *target.Owner_PlayerPtr0) || building->UnitType->bmcode != 0
                || static_cast<unsigned short>(building->UnitInGameIndex)
                    != static_cast<unsigned>(building - ta.BeginUnitsArray_p)
                || !CanReclaim(&constructor, building)
                || building->Nanoframe != 0.0f
                || !IsUpgradeReplacement(*building->UnitType, definition)
                || !ReplacementIntersectsTarget(*building, definition, left, top)
                || std::find(upgrade.clearance.begin(), upgrade.clearance.begin() + i, building)
                    != upgrade.clearance.begin() + i) return false;
        }
        unsigned scanned = 0;
        const UnitOrdersStruct* preceding = nullptr;
        for (auto* order = constructor.UnitOrders; order; preceding = order, order = order->NextOrder)
        {
            if (++scanned >= kMaxOrders) return false;
            // Only an exact protected replacement group can be ambiguous
            // after save/load. Ordinary manual builds remain independent.
            if (shift && order->COBHandler_index == build
                && order->BuildUnitID == static_cast<unsigned>(type)
                && SameOrderPosition(order->Pos, buildPos)
                && MexUpgrade::IsQueuedBuild(&ta, &constructor, preceding))
            {
                IDDrawSurface::OutptTxt("[MexUpgrade] exact protected replacement already queued; use Stop to reissue a restored group");
                return true;
            }
        }
        const size_t count = upgrade.clearance.size() + 2;
        size_t recorded = 0;
        for (const auto& batch : upgradeBatches) recorded += batch.orders.size();
        if (scanned + count >= kMaxOrders || upgradeBatches.size() >= kMaxUpgradeBatches
            || recorded + count > kMaxOrders) return false;
        UpgradeBatch batch;
        std::vector<OrderIdentity> before;
        std::vector<UnitStruct*> destructionTargets;
        std::vector<std::pair<short, const UnitDefStruct*>> destructionTypes;
        try
        {
            upgradeBatches.reserve(kMaxUpgradeBatches);
            batch.orders.reserve(count);
            before.reserve(kMaxOrders);
            destructionTargets.reserve(count - 1);
            destructionTypes.reserve(count - 1);
            destructionTargets.insert(destructionTargets.end(), upgrade.clearance.begin(), upgrade.clearance.end());
            destructionTargets.push_back(&target);
            SortReclaimsFromEdges(ta, constructor, destructionTargets);
            for (auto* building : destructionTargets)
                destructionTypes.emplace_back(building->UnitID, building->UnitType);
        }
        catch (...) { return false; }
        batch.constructorSlot = static_cast<unsigned short>(constructor.UnitInGameIndex);
        batch.constructorType = constructor.UnitID; batch.constructorDef = constructor.UnitType;
        batch.targetSlot = static_cast<unsigned short>(target.UnitInGameIndex);
        batch.targetType = target.UnitID; batch.targetDef = target.UnitType;
        bool complete = true;
        for (size_t i = 0; i < count; ++i)
        {
            const bool isBuild = i + 1 == count;
            auto* destruction = isBuild ? nullptr : destructionTargets[i];
            if (BatchConstructor(ta, batch) != &constructor
                || (destruction && (!LiveOwned(*destruction, *constructor.Owner_PlayerPtr0)
                    || destruction->UnitID != destructionTypes[i].first
                    || destruction->UnitType != destructionTypes[i].second
                    || !CanReclaim(&constructor, destruction))))
            { complete = false; break; }
            Position_Dword position = buildPos;
            if (destruction)
            {
                position = {};
                position.X = destruction->XPos; position.Y = destruction->YPos; position.Z = destruction->ZPos;
            }
            if (!CaptureOrderList(constructor, before)) { complete = false; break; }
            const bool append = i != 0 || shift;
            bool dispatched = true;
            try
            {
                SendUpgradeOrder(isBuild ? build : reclaim, append, constructor, destruction, position, isBuild ? type : 0);
            }
            catch (...) { dispatched = false; }
            const bool replace = !append;
            auto* added = dispatched ? FindAddedOrder(constructor, before, isBuild ? build : reclaim,
                destruction, position, isBuild ? type : 0, replace) : nullptr;
            if (!added)
            {
                // Even a provider/native failure after insertion must not leave
                // a new reclaim behind merely because its position changed.
                RemoveNewRequestOrders(constructor, before, isBuild ? build : reclaim,
                    destruction, isBuild ? type : 0, replace);
                complete = false;
                break;
            }
            if (prepared && isBuild)
            {
                try { TagPreparedRotation(added, type); }
                catch (...)
                {
                    RemoveNewRequestOrders(constructor, before, build, nullptr, type, replace);
                    complete = false;
                    break;
                }
            }
            batch.orders.push_back(DescribeOrder(*added));
            if (batch.orders.size() > 1)
            {
                auto* previous = FindOwnedOrder(constructor, batch.orders[batch.orders.size() - 2]);
                if (!previous || previous->NextOrder != added) { complete = false; break; }
            }
        }
        if (!complete)
        {
            // Remove only this request's new orders. A non-Shift Send may
            // already have destroyed the previous native queue; its internal
            // execution state cannot safely be restored from these identities.
            RemoveOwnedOrders(constructor, batch.orders);
            IDDrawSurface::OutptTxt("[MexUpgrade] rejected incomplete clearance/build batch");
            return true;
        }
        if (applied) *applied = true;
        const auto& queuedBuild = batch.orders.back();
        feedback = {&ta, batch.constructorSlot, constructor.UnitID, build, queuedBuild.start, type, buildPos};
        upgradeBatches.push_back(std::move(batch));
        static unsigned queuedLogs = 0;
        if (queuedLogs < 32)
        {
            ++queuedLogs;
            IDDrawSurface::OutptFmtTxt("[MexUpgrade] queued builder=%u extractor=%u build=%d shift=%d clearance=%u",
                static_cast<unsigned short>(constructor.UnitInGameIndex),
                static_cast<unsigned short>(target.UnitInGameIndex), type, shift,
                static_cast<unsigned>(upgrade.clearance.size()));
        }
        return true;
    }
}

bool MexUpgrade::Configured()
{
    if (!MyConfig) return false;
    static const bool enabled = [] {
        const bool active = MyConfig->GetIniBool("MexUpgrade", TRUE) != FALSE;
        if (active) IDDrawSurface::OutptTxt("[MexUpgrade] build=native-occupancy-v4");
        return active;
    }();
    return enabled;
}

bool MexUpgrade::Enabled() { return Configured() && hooksReady; }

void MexUpgrade::SetHooksReady(bool ready) { hooksReady = ready; }

bool MexUpgrade::CheckingSite()
{
    return checkingSite;
}

void MexUpgrade::OnGameTeardown()
{
    upgradeBatches.clear();
    batchWorld = nullptr; batchDefinitions = nullptr; batchUnits = nullptr;
    batchPlayer = -1; batchTick = 0;
    feedback = {};
}

void MexUpgrade::DrawFeedback(TAdynmemStruct* ta, _OFFSCREEN* surface)
{
    if (!feedback.world) return;
    if (!ta || ta != feedback.world || !DataShare || DataShare->TAProgress != TAInGame
        || DataShare->PlayingDemo || static_cast<unsigned>(ta->GameTime) - feedback.start >= kFeedbackTicks
        || !ta->BeginUnitsArray_p || !ta->EndOfUnitsArray_p || !ta->UnitDef
        || ta->EndOfUnitsArray_p < ta->BeginUnitsArray_p)
    {
        feedback = {};
        return;
    }
    // Native DrawGameScreen already draws the queue while this key is held.
    const auto keyDown = reinterpret_cast<int (__stdcall*)(int)>(0x004C1B80u);
    if (!surface || !surface->lpSurface || keyDown(0xF9)) return;

    const int player = ta->LocalHumanPlayer_PlayerID;
    if (player < 0 || player >= 10 || !feedback.constructorSlot
        || feedback.constructorSlot > static_cast<size_t>(ta->EndOfUnitsArray_p - ta->BeginUnitsArray_p)
        || static_cast<unsigned>(feedback.type) >= ta->UNITINFOCount) return;
    auto& constructor = ta->BeginUnitsArray_p[feedback.constructorSlot];
    if (!LiveOwned(constructor, ta->Players[player]) || constructor.UnitID != feedback.constructorType
        || !(constructor.UnitSelected & UnitSelected_State)) return;

    // Five stack arguments. The native renderer computes the 10-tick expansion
    // from StartTime and uses the selected builder's own palette colors.
    using DrawBuildSpotQueue = void (__stdcall*)(_OFFSCREEN*, const void*, UnitOrdersStruct*, Position_Dword*, int);
    const auto draw = reinterpret_cast<DrawBuildSpotQueue>(0x00438C00u);
    unsigned scanned = 0;
    for (auto* order = constructor.UnitOrders; order && scanned++ < kMaxOrders; order = order->NextOrder)
    {
        if (order->Unit_ptr != &constructor || order->StartTime != feedback.start
            || !IsBuildAt(order, feedback.action, feedback.type, feedback.position)) continue;
        Position_Dword out = {};
        draw(surface, &ta->CameraToUnit, order, &out, 0);
        return;
    }
    feedback = {};
}

bool MexUpgrade::IsQueuedBuild(const TAdynmemStruct* ta, const UnitStruct* constructor,
    const UnitOrdersStruct* preceding)
{
    if (ta && constructor && Enabled() && batchWorld == ta && batchDefinitions == ta->UnitDef
        && batchUnits == ta->BeginUnitsArray_p && batchPlayer == ta->LocalHumanPlayer_PlayerID
        && static_cast<unsigned>(ta->GameTime) >= batchTick)
    {
        const auto* build = preceding ? preceding->NextOrder : constructor->UnitOrders;
        if (build)
            for (const auto& batch : upgradeBatches)
                if (!batch.orders.empty() && batch.orders.back().address == reinterpret_cast<std::uintptr_t>(build)
                    && BatchConstructor(*ta, batch) == constructor && FindOwnedOrder(*constructor, batch.orders.back()) == build)
                    return true;
    }
    // After loading a save, local batch ownership is unavailable and the
    // old extractor's UnitRef may already be clear. Keep its remaining build
    // protected from build-only dragging/deletion; Stop cancels that queue.
    if (ta && ta->UnitDef && constructor && constructor->UnitType && constructor->Owner_PlayerPtr0
        && preceding && !preceding->AttackTargat && preceding->Unit_ptr == constructor
        && preceding->NextOrder && preceding->NextOrder->Unit_ptr == constructor && Enabled())
    {
        const auto& build = *preceding->NextOrder;
        if (build.BuildUnitID && build.BuildUnitID < ta->UNITINFOCount
            && build.State == 0 && !build.AttackTargat)
        {
            const auto actions = UpgradeActions(*constructor);
            if (preceding->COBHandler_index == actions.reclaim && build.COBHandler_index == actions.build)
                for (const auto& pair : kUpgrades)
                    if (_strnicmp(ta->UnitDef[build.BuildUnitID].UnitName, pair.to,
                        sizeof(ta->UnitDef[build.BuildUnitID].UnitName)) == 0) return true;
        }
    }
    if (!preceding || !preceding->AttackTargat || !preceding->NextOrder
        || !preceding->NextOrder->BuildUnitID || !ta || !ta->BeginUnitsArray_p || !ta->EndOfUnitsArray_p
        || ta->EndOfUnitsArray_p < ta->BeginUnitsArray_p
        || !constructor || preceding->Unit_ptr != constructor || preceding->NextOrder->Unit_ptr != constructor
        || !constructor->UnitType || !constructor->Owner_PlayerPtr0 || !Enabled()) return false;
    const auto* target = preceding->AttackTargat;
    if (target < ta->BeginUnitsArray_p || target > ta->EndOfUnitsArray_p
        || !LiveOwned(*target, *constructor->Owner_PlayerPtr0)) return false;
    const auto* replacement = ReplacementName(*target->UnitType);
    if (!replacement) return false;
    const auto actions = UpgradeActions(*constructor);
    return actions.reclaim && actions.build && preceding->COBHandler_index == actions.reclaim
        && preceding->NextOrder->COBHandler_index == actions.build
        && IsReplacementBuild(*ta, *preceding->NextOrder, *target, replacement);
}

bool MexUpgrade::ProbePreparedBuild(TAdynmemStruct* ta, UnitDefStruct* definition, unsigned packed,
    int ignoredSlot, PlayerStruct* owner, bool& valid)
{
    valid = false;
    // ConstructionKickout changes the native build-preview argument from
    // retail 0 to 1 to allow moving own units aside. Both are preview calls;
    // other ignored-unit values belong to unrelated native placement checks.
    if (!Enabled() || checkingSite || (ignoredSlot != 0 && ignoredSlot != 1)) return false;
    auto* constructor = SelectedPreparedConstructor(ta);
    if (!constructor || owner != &ta->Players[ta->LocalHumanPlayer_PlayerID]
        || definition != &ta->UnitDef[ta->BuildUnitID]) return false;
    const int left = static_cast<short>(packed & 0xffffu);
    const int top = static_cast<short>(packed >> 16);
    if (FootprintHasBlockingBuilding(*ta, *owner, *definition, left, top))
    {
        const SiteProbe probe(false);
        probe.scratch[0] = 0; probe.scratch[1] = 0;
        return true;
    }
    Upgrade upgrade = {};
    if (!FindPreparedUpgrade(*ta, *constructor, left, top, upgrade)) return false;
    valid = PreparePreparedUpgrade(*ta, upgrade, left, top, true);
    return true;
}

bool MexUpgrade::TryPreparedBuild(TAdynmemStruct* ta, unsigned keys, bool* applied)
{
    if (applied) *applied = false;
    if (!Enabled()) return false;
    auto* constructor = SelectedPreparedConstructor(ta);
    if (!constructor) return false;
    const int type = ta->BuildUnitID;
    int left = 0, top = 0;
    Position_Dword position = {};
    if (!PreparedBuildCell(ta->UnitDef[type], ta->MouseMapPos, left, top, position)) return false;
    // Check the whole footprint before Shift cancellation too. A building
    // at any edge must not become a reclaim target or cancel existing work.
    if (FootprintHasBlockingBuilding(*ta, ta->Players[ta->LocalHumanPlayer_PlayerID],
        ta->UnitDef[type], left, top)) return true;
    const bool shift = (keys & MK_SHIFT) != 0;
    // Cancellation remains exact even after the old mex has disappeared.
    // Never let native Shift toggle just the BUILD from a tracked group.
    bool blockedCancellation = false;
    if (shift && CancelPreparedAtPosition(*ta, *constructor, type, position, &blockedCancellation))
    {
        if (applied) *applied = true;
        return true;
    }
    if (blockedCancellation) return true;
    Upgrade upgrade = {};
    if (!FindPreparedUpgrade(*ta, *constructor, left, top, upgrade)) return false;
    const auto actions = UpgradeActions(*constructor);
    if (!actions.reclaim || !actions.build) return true;
    if (shift)
    {
        // Restored/native pairs have no tracked-group record. Their Shift
        // cancellation must also obey the current native occupancy decision,
        // without requiring a new build-limit slot just to remove old orders.
        Position_Dword checked = position;
        unsigned blocker = 0;
        std::vector<UnitStruct*> clearance;
        bool valid = false;
        try
        {
            valid = CheckReplacementTile(*ta, ta->Players[ta->LocalHumanPlayer_PlayerID], *upgrade.target,
                static_cast<unsigned short>(upgrade.target->UnitInGameIndex), ta->UnitDef[type],
                left, top, checked, blocker, *constructor, clearance);
        }
        catch (...) { valid = false; }
        if (!valid) return true;
        if (CancelUpgrade(*ta, upgrade, actions))
        {
            if (applied) *applied = true;
            return true;
        }
    }
    if (!PreparePreparedUpgrade(*ta, upgrade, left, top, false)) return true;
    QueueUpgrade(*ta, upgrade, actions, shift, true, applied);
    return true;
}

#else

namespace MexUpgrade
{
    bool Configured() { return false; }
    bool Enabled() { return false; }
    void SetHooksReady(bool) {}
    bool CheckingSite() { return false; }
    void OnGameTeardown() {}
    void DrawFeedback(TAdynmemStruct*, _OFFSCREEN*) {}
    bool IsQueuedBuild(const TAdynmemStruct*, const UnitStruct*, const UnitOrdersStruct*) { return false; }
    bool ProbePreparedBuild(TAdynmemStruct*, UnitDefStruct*, unsigned, int, PlayerStruct*, bool& valid)
    { valid = false; return false; }
    bool TryPreparedBuild(TAdynmemStruct*, unsigned, bool* applied)
    { if (applied) *applied = false; return false; }
}

#endif // MEX_UPGRADE_ENABLE
