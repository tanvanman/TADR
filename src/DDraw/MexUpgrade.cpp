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
#if USEMEGAMAP
#include "GUIExpand.h"
#include "fullscreenminimap.h"
#include "MegamapControl.h"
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
        // Hover/input probes preserve native placement scratch. A probe made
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
        bool blockedByBuilding;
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

    int FindReplacement(const TAdynmemStruct& ta, const UnitDefStruct& oldDef,
        const UnitDefStruct& constructor, const char* name)
    {
        // A gifted or captured constructor keeps its own build menu and Side.
        // The player and the old extractor need not belong to that faction.
        const char* faction = nullptr;
        if (_strnicmp(constructor.Side, "ARM", sizeof(constructor.Side)) == 0) faction = "ARM";
        else if (_strnicmp(constructor.Side, "CORE", sizeof(constructor.Side)) == 0) faction = "COR";
        else
        {
            size_t sideLength = 0;
            while (sideLength < sizeof(constructor.Side) && constructor.Side[sideLength]) ++sideLength;
            if (sideLength < 3)
            {
                if (_strnicmp(constructor.UnitName, "ARM", 3) == 0) faction = "ARM";
                else if (_strnicmp(constructor.UnitName, "COR", 3) == 0) faction = "COR";
            }
        }
        if (faction && _strnicmp(name, faction, 3) != 0) return 0;
        // CANBUILD_ptr is the AI's construction plan, not the player's build
        // menu. Escalation intentionally excludes several human mex options
        // from that plan, including advanced construction vehicles.
        for (unsigned id = 1; id < ta.UNITINFOCount; ++id)
        {
            const UnitDefStruct& def = ta.UnitDef[id];
            if (_strnicmp(def.UnitName, name, sizeof(def.UnitName)) == 0
                && def.bmcode == 0 && def.extractsmetal > oldDef.extractsmetal
                && (def.UnitTypeMask_0 & kDefinitionEnabled)
                && HasBuildMenuEntry(ta, constructor, name)) return id;
        }
        return 0;
    }

    int FindBestReplacement(const TAdynmemStruct& ta, const UnitDefStruct& oldDef,
        const UnitDefStruct& constructor, const char*& replacement)
    {
        int best = 0;
        for (const auto& pair : kUpgrades)
        {
            if (_strnicmp(oldDef.UnitName, pair.from, sizeof(oldDef.UnitName)) != 0) continue;
            const int type = FindReplacement(ta, oldDef, constructor, pair.to);
            if (type && (!best || ta.UnitDef[type].extractsmetal > ta.UnitDef[best].extractsmetal))
            {
                best = type;
                replacement = pair.to;
            }
        }
        return best;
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

    bool PlacementPointer(const TAdynmemStruct& ta, Position_Dword& point, bool& megamap)
    {
        megamap = false;
#if USEMEGAMAP
        auto* controller = GUIExpander && GUIExpander->myMinimap
            ? GUIExpander->myMinimap->Controler : nullptr;
        if (controller && controller->IsBliting())
        {
            megamap = true;
            return controller->IsInMap() && controller->PubCursorX >= 0 && controller->PubCursorY >= 0
                && controller->CursorGroundPoint(&point, controller->PubCursorX, controller->PubCursorY);
        }
#endif
        // Bit 1 is native main-viewport membership; it is independent of the
        // hovered unit. Native left-DOWN also sets selection bit 3 until UP.
        // Keep an armed placement alive through that press; fresh selection
        // drags are excluded separately before a new context can be armed.
        if (!(ta.BuildSpotState & 2)) return false;
        point = ta.MouseMapPos;
        return true;
    }

    bool CursorReplacementTile(const TAdynmemStruct& ta, const UnitDefStruct& def,
        int& left, int& top, Position_Dword& position)
    {
        Position_Dword pointer = {};
        bool megamap = false;
        if (!PlacementPointer(ta, pointer, megamap)) return false;
        if (def.FootX <= 0 || def.FootY <= 0
            || def.FootX > kMaxUpgradeFootprint || def.FootY > kMaxUpgradeFootprint
            || ta.FeatureMapSizeX <= 0 || ta.FeatureMapSizeY <= 0
            || static_cast<unsigned>(pointer.X) >= static_cast<unsigned>(ta.FeatureMapSizeX) * 16u
            || static_cast<unsigned>(pointer.Y) >= static_cast<unsigned>(ta.FeatureMapSizeY) * 16u)
            return false;
        // Native WorldToCell: floor((world + 8 - footprint * 8) / 16).
        // Division must round down at the map edge, before any unsigned cast.
        const int x = static_cast<int>(pointer.X) + 8 - def.FootX * 8;
        const int y = static_cast<int>(pointer.Y) + 8 - def.FootY * 8;
        left = x >= 0 ? x / 16 : -((15 - x) / 16);
        top = y >= 0 ? y / 16 : -((15 - y) / 16);
        const int centerX = left * 16 + def.FootX * 8;
        const int centerY = top * 16 + def.FootY * 8;
        if (centerX < 0 || centerX > 65535 || centerY < 0 || centerY > 65535) return false;
        position = {};
        position.X = static_cast<unsigned short>(centerX);
        position.Y = static_cast<unsigned short>(centerY);
        position.Z = pointer.Z;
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

    UnitStruct* ClearanceBuilding(const TAdynmemStruct& ta, PlayerStruct& owner,
        UnitStruct& constructor, unsigned slot, int tileX, int tileY)
    {
        if (!slot || !ta.BeginUnitsArray_p || !ta.EndOfUnitsArray_p
            || ta.EndOfUnitsArray_p < ta.BeginUnitsArray_p
            || slot > static_cast<size_t>(ta.EndOfUnitsArray_p - ta.BeginUnitsArray_p)) return nullptr;
        auto& unit = ta.BeginUnitsArray_p[slot];
        if (&unit == &constructor || !LiveOwned(unit, owner) || unit.UnitType->bmcode != 0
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
                    UnitStruct* building = ClearanceBuilding(ta, owner, constructor, occupant, tileX, tileY);
                    if (!building) { blocker = occupant; return false; }
                    // Extractors are upgraded only into a recognized higher
                    // tier; equal/higher or unrelated mexes are never cleared
                    // as if they were ordinary footprint-blocking buildings.
                    if (building->UnitType->extractsmetal > 0
                        && !IsUpgradeReplacement(*building->UnitType, def))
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

    bool CheckReplacementSite(const TAdynmemStruct& ta, PlayerStruct& owner,
        const UnitStruct& old, unsigned slot, const UnitDefStruct& def, Position_Dword& position,
        unsigned& blocker, UnitStruct& constructor, std::vector<UnitStruct*>& clearance)
    {
        clearance.clear();
        int left = 0, top = 0;
        if (!CursorReplacementTile(ta, def, left, top, position)
            || !ReplacementIntersectsTarget(old, def, left, top)) return false;
        // The footprint under the pointer is the only candidate. Never move
        // the player's chosen position to the old center or a nearby free site.
        return CheckReplacementTile(ta, owner, old, slot, def, left, top,
            position, blocker, constructor, clearance);
    }

    bool CanReclaim(UnitStruct* constructor, UnitStruct* target)
    {
        const auto canReclaim = reinterpret_cast<int (__thiscall*)(UnitStruct*, UnitStruct*)>(0x00489960u);
        return canReclaim(constructor, target) != 0;
    }

    // MEX_UPGRADE_HOVER_STATE_BEGIN
    struct HoverContext
    {
        const TAdynmemStruct* world = nullptr;
        const UnitDefStruct* definitions = nullptr;
        const UnitStruct* units = nullptr;
        const UnitStruct* unitsEnd = nullptr;
        const UnitDefStruct* constructorDef = nullptr;
        const UnitDefStruct* anchorDef = nullptr;
        const char* replacement = nullptr;
        unsigned constructorSlot = 0, anchorSlot = 0, lastTick = 0;
        short constructorType = 0, anchorType = 0;
        int player = -1, type = 0;
    };
    static HoverContext hover;

    void ClearHoverContext() { hover = HoverContext(); }

    UnitStruct* HoverExtractor(TAdynmemStruct& ta, PlayerStruct& owner, unsigned slot)
    {
        // Damage is deliberately not an exclusion: the contextual order click
        // upgrades this extractor. Explicit Repair/Guard and Alt bypass it.
        // The visible nanoframe, rather than TA's native cursor index, previews
        // this action; native hover cursors differ between mouse interfaces.
        if (!slot || slot > static_cast<size_t>(ta.EndOfUnitsArray_p - ta.BeginUnitsArray_p)) return nullptr;
        auto& unit = ta.BeginUnitsArray_p[slot];
        return LiveOwned(unit, owner) && static_cast<unsigned short>(unit.UnitInGameIndex) == slot
            && unit.Nanoframe == 0.0f && unit.UnitType->bmcode == 0 && unit.UnitType->extractsmetal > 0
            && ReplacementName(*unit.UnitType) ? &unit : nullptr;
    }
    UnitStruct* PlacementAnchor(TAdynmemStruct& ta, PlayerStruct& owner,
        const UnitDefStruct& def, int left, int top, UnitStruct* preferred)
    {
        if (preferred && IsUpgradeReplacement(*preferred->UnitType, def)
            && ReplacementIntersectsTarget(*preferred, def, left, top)) return preferred;
        if (auto* pointed = HoverExtractor(ta, owner, ta.MouseOverUnit))
            if (IsUpgradeReplacement(*pointed->UnitType, def)
                && ReplacementIntersectsTarget(*pointed, def, left, top)) return pointed;
        // Retarget only inside the footprint; this bounded scan never finds an
        // extractor elsewhere just to turn an ordinary movement click into work.
        const int firstX = (std::max)(0, left), firstY = (std::max)(0, top);
        const int lastX = (std::min)(ta.FeatureMapSizeX, left + def.FootX);
        const int lastY = (std::min)(ta.FeatureMapSizeY, top + def.FootY);
        for (int y = firstY; y < lastY; ++y)
            for (int x = firstX; x < lastX; ++x)
                if (auto* unit = HoverExtractor(ta, owner,
                    ta.FeatureMap[y * ta.FeatureMapSizeX + x].occupyingUnitNumber))
                    if (IsUpgradeReplacement(*unit->UnitType, def)
                        && ReplacementIntersectsTarget(*unit, def, left, top)) return unit;
        return nullptr;
    }
    bool HoverNonExtractorBuilding(const TAdynmemStruct& ta)
    {
        const unsigned slot = ta.MouseOverUnit;
        if (!slot || slot > static_cast<size_t>(ta.EndOfUnitsArray_p - ta.BeginUnitsArray_p)) return false;
        const auto& unit = ta.BeginUnitsArray_p[slot];
        return unit.UnitID && unit.UnitType && unit.Owner_PlayerPtr0
            && static_cast<unsigned short>(unit.UnitInGameIndex) == slot
            && (unit.UnitSelected & 0x10000000) && !(unit.UnitSelected & 0x4000)
            && unit.UnitType->bmcode == 0 && unit.UnitType->extractsmetal <= 0;
    }
    UnitStruct* SelectedUpgradeConstructor(TAdynmemStruct* ta, bool* nativeSelecting = nullptr)
    {
        if (nativeSelecting) *nativeSelecting = false;
        if (!ta || !DataShare || DataShare->TAProgress != TAInGame || DataShare->PlayingDemo
            || ta->PrepareOrder_Type != ordertype::STOP || (ta->InterfaceType != 0 && ta->InterfaceType != 1))
            return nullptr;
        Position_Dword pointer = {};
        bool megamap = false;
        if (!PlacementPointer(*ta, pointer, megamap)
            || (!megamap && ta->InterfaceType == 1 && !(ta->BuildSpotState & 4))) return nullptr;
        if (nativeSelecting) *nativeSelecting = !megamap && (ta->BuildSpotState & 8) != 0;
        const int player = ta->LocalHumanPlayer_PlayerID;
        if (player < 0 || player >= 10 || !ta->UnitDef || !ta->FeatureMap
            || !ta->BeginUnitsArray_p || !ta->EndOfUnitsArray_p
            || ta->EndOfUnitsArray_p < ta->BeginUnitsArray_p)
            return nullptr;
        auto& owner = ta->Players[player];
        if (!owner.PlayerInfo || (owner.PlayerInfo->PropertyMask & WATCH) || owner.My_PlayerType != Player_LocalHuman
            || !owner.Units || !owner.UnitsAry_End || owner.Units < ta->BeginUnitsArray_p
            || owner.UnitsAry_End > ta->EndOfUnitsArray_p || owner.UnitsAry_End < owner.Units)
            return nullptr;
        auto* constructor = SingleSelectedUnit(owner);
        if (!constructor || !constructor->IsUnit || constructor->Nanoframe != 0.0f
            || !(constructor->UnitType->UnitTypeMask_0 & builder) || constructor->UnitType->bmcode == 0)
            return nullptr;
        return constructor;
    }
    // MEX_UPGRADE_HOVER_STATE_END

    bool FindUpgradeTarget(TAdynmemStruct* ta, Upgrade& upgrade)
    {
        upgrade = {};
        bool nativeSelecting = false;
        auto* constructor = SelectedUpgradeConstructor(ta, &nativeSelecting);
        if (!constructor) { ClearHoverContext(); return false; }
        const int player = ta->LocalHumanPlayer_PlayerID;
        auto& owner = ta->Players[player];
        const unsigned tick = static_cast<unsigned>(ta->GameTime);
        const unsigned constructorSlot = static_cast<unsigned short>(constructor->UnitInGameIndex);
        if (!constructorSlot || constructorSlot > static_cast<size_t>(ta->EndOfUnitsArray_p - ta->BeginUnitsArray_p)
            || &ta->BeginUnitsArray_p[constructorSlot] != constructor)
        { ClearHoverContext(); return false; }
        if (hover.world != ta || hover.definitions != ta->UnitDef || hover.units != ta->BeginUnitsArray_p
            || hover.unitsEnd != ta->EndOfUnitsArray_p || hover.player != player || tick < hover.lastTick
            || hover.constructorSlot != constructorSlot || hover.constructorType != constructor->UnitID
            || hover.constructorDef != constructor->UnitType) ClearHoverContext();
        auto* pointed = HoverExtractor(*ta, owner, ta->MouseOverUnit);
        // During placement a non-extractor building is a red, refused site,
        // not a new reclaim target. Other unit hits retain native actions.
        const bool blockedBuilding = hover.type > 0 && HoverNonExtractorBuilding(*ta);
        if (ta->MouseOverUnit && !pointed && !blockedBuilding) { ClearHoverContext(); return false; }
        UnitStruct* anchor = nullptr;
        Position_Dword position = {};
        int left = 0, top = 0;
        if (hover.type > 0 && static_cast<unsigned>(hover.type) < ta->UNITINFOCount)
        {
            const auto& definition = ta->UnitDef[hover.type];
            auto* previous = HoverExtractor(*ta, owner, hover.anchorSlot);
            if (previous && (previous->UnitID != hover.anchorType || previous->UnitType != hover.anchorDef)) previous = nullptr;
            if ((definition.UnitTypeMask_0 & kDefinitionEnabled)
                && CursorReplacementTile(*ta, definition, left, top, position)
                && (!pointed || (IsUpgradeReplacement(*pointed->UnitType, definition)
                    && ReplacementIntersectsTarget(*pointed, definition, left, top))))
            {
                if (blockedBuilding)
                    anchor = previous && ReplacementIntersectsTarget(*previous, definition, left, top) ? previous : nullptr;
                else anchor = PlacementAnchor(*ta, owner, definition, left, top, pointed ? pointed : previous);
            }
        }
        if (!anchor)
        {
            ClearHoverContext();
            // A native press may preserve a context that was armed before
            // DOWN, but dragging a selection across a mex must not arm one.
            if (nativeSelecting) return false;
            // A fresh context must begin on an actually hovered extractor. A
            // nearby old building alone never arms a new selection's move click.
            const char* replacement = nullptr;
            const int type = pointed ? FindBestReplacement(*ta, *pointed->UnitType,
                *constructor->UnitType, replacement) : 0;
            if (!type || !CursorReplacementTile(*ta, ta->UnitDef[type], left, top, position)
                || !ReplacementIntersectsTarget(*pointed, ta->UnitDef[type], left, top)) return false;
            anchor = pointed;
            hover.type = type; hover.replacement = replacement;
        }
        hover.world = ta; hover.definitions = ta->UnitDef;
        hover.units = ta->BeginUnitsArray_p; hover.unitsEnd = ta->EndOfUnitsArray_p;
        hover.player = player; hover.lastTick = tick;
        hover.constructorSlot = constructorSlot; hover.constructorType = constructor->UnitID;
        hover.constructorDef = constructor->UnitType;
        hover.anchorSlot = static_cast<unsigned short>(anchor->UnitInGameIndex);
        hover.anchorType = anchor->UnitID; hover.anchorDef = anchor->UnitType;
        upgrade = {constructor, anchor, hover.replacement, hover.type, position, {}, blockedBuilding};
        return true;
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
                if (auto* anchor = HoverExtractor(ta, owner,
                    ta.FeatureMap[y * ta.FeatureMapSizeX + x].occupyingUnitNumber))
                    if (IsUpgradeReplacement(*anchor->UnitType, definition)
                        && ReplacementIntersectsTarget(*anchor, definition, left, top))
                    {
                        upgrade = {&constructor, anchor, definition.UnitName, type, position, {}, false};
                        return true;
                    }
        return false;
    }

    bool HoverBuildingBlocksSite(const TAdynmemStruct& ta, const UnitDefStruct& definition, int left, int top)
    {
        // Row/grid cells can carry a hit from the physical mouse position.
        // That hit may block only cells whose footprint actually overlaps it.
        return HoverNonExtractorBuilding(ta)
            && ReplacementIntersectsTarget(ta.BeginUnitsArray_p[ta.MouseOverUnit], definition, left, top);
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
        return valid && !HoverBuildingBlocksSite(ta, definition, left, top);
    }
    // MEX_UPGRADE_PREPARED_STATE_END

    bool PrepareUpgrade(TAdynmemStruct& ta, Upgrade& upgrade, bool reportBlocked)
    {
        if (upgrade.blockedByBuilding) return false;
        auto& target = *upgrade.target;
        auto& constructor = *upgrade.constructor;
        auto& owner = *target.Owner_PlayerPtr0;
        const int type = upgrade.type;
        if (type <= 0 || static_cast<unsigned>(type) >= ta.UNITINFOCount
            || !IsUpgradeReplacement(*target.UnitType, ta.UnitDef[type])
            || FindReplacement(ta, *target.UnitType, *constructor.UnitType, ta.UnitDef[type].UnitName) != type)
            return false;
        const auto& def = ta.UnitDef[type];
        if (!CanReclaim(&constructor, &target) || !UnderBuildLimit(owner, type, def.buildLimit)) return false;
        const unsigned slot = static_cast<unsigned short>(target.UnitInGameIndex);
        unsigned blocker = 0;
        if (!CheckReplacementSite(ta, owner, target, slot, def, upgrade.buildPos, blocker,
            constructor, upgrade.clearance))
        {
            if (reportBlocked)
                IDDrawSurface::OutptFmtTxt("[MexUpgrade] replacement site blocked: builder=%u extractor=%u build=%d occupant=%u",
                    static_cast<unsigned short>(constructor.UnitInGameIndex), slot, type, blocker);
            return false;
        }
        return true;
    }

    bool UpgradeControlHeld(unsigned keys = ~0u)
    {
        // Cursor previews use the physical keys. A saved command uses only
        // its own flags.
        const bool physical = keys == ~0u;
        return physical ? (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0 : (keys & MK_CONTROL) != 0;
    }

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

    UnitOrdersStruct* FindReclaim(const UnitStruct& constructor, unsigned action, const UnitStruct& target)
    {
        unsigned scanned = 0;
        for (auto* order = constructor.UnitOrders; order && scanned++ < kMaxOrders; order = order->NextOrder)
            if (order->COBHandler_index == action && order->AttackTargat == &target) return order;
        return nullptr;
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
    bool CancelTrackedAtMouse(TAdynmemStruct* ta)
    {
        auto* constructor = SelectedUpgradeConstructor(ta);
        if (!constructor) return false;
        auto* pointed = HoverExtractor(*ta, ta->Players[ta->LocalHumanPlayer_PlayerID], ta->MouseOverUnit);
        // A queued footprint must not steal Shift-selection or a contextual
        // order aimed at a different unit after FindUpgradeTarget falls back.
        if (ta->MouseOverUnit && !pointed) return false;
        RefreshUpgradeBatches(*ta);
        Position_Dword pointer = {};
        bool megamap = false;
        if (!PlacementPointer(*ta, pointer, megamap)) return false;
        const int mouseX = pointer.X;
        const int mouseY = static_cast<int>(pointer.Y) - pointer.Z / 2;
        for (auto it = upgradeBatches.begin(); it != upgradeBatches.end(); ++it)
        {
            if (BatchConstructor(*ta, *it) != constructor || it->orders.empty()) continue;
            auto* build = FindOwnedOrder(*constructor, it->orders.back());
            if (!build || !build->BuildUnitID || build->BuildUnitID >= ta->UNITINFOCount) continue;
            const auto& definition = ta->UnitDef[build->BuildUnitID];
            if (definition.FootX <= 0 || definition.FootY <= 0
                || definition.FootX > kMaxUpgradeFootprint || definition.FootY > kMaxUpgradeFootprint) continue;
            if (pointed && (!IsUpgradeReplacement(*pointed->UnitType, definition)
                || !ReplacementIntersectsTarget(*pointed, definition,
                    (static_cast<int>(build->Pos.X) - definition.FootX * 8) / 16,
                    (static_cast<int>(build->Pos.Y) - definition.FootY * 8) / 16))) continue;
            const int centerY = static_cast<int>(build->Pos.Y) - build->Pos.Z / 2;
            if (mouseX < build->Pos.X - definition.FootX * 8 || mouseX >= build->Pos.X + definition.FootX * 8
                || mouseY < centerY - definition.FootY * 8 || mouseY >= centerY + definition.FootY * 8) continue;
            RemoveOwnedOrders(*constructor, it->orders);
            upgradeBatches.erase(it);
            return true;
        }
        return false;
    }
    bool CancelPreparedAtPosition(TAdynmemStruct& ta, UnitStruct& constructor, int type,
        const Position_Dword& position)
    {
        RefreshUpgradeBatches(ta);
        for (auto it = upgradeBatches.begin(); it != upgradeBatches.end(); ++it)
        {
            if (BatchConstructor(ta, *it) != &constructor || it->orders.empty()) continue;
            auto* build = FindOwnedOrder(constructor, it->orders.back());
            if (!build || build->BuildUnitID != static_cast<unsigned>(type)
                || build->Pos.X != position.X || build->Pos.Y != position.Y) continue;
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
                || (building->UnitType->extractsmetal > 0
                    && !IsUpgradeReplacement(*building->UnitType, definition))
                || !ReplacementIntersectsTarget(*building, definition, left, top)
                || std::find(upgrade.clearance.begin(), upgrade.clearance.begin() + i, building)
                    != upgrade.clearance.begin() + i) return false;
        }
        unsigned scanned = 0;
        for (auto* order = constructor.UnitOrders; order; order = order->NextOrder)
        {
            if (++scanned >= kMaxOrders) return false;
            if (shift && order->COBHandler_index == build
                && std::abs(static_cast<int>(order->Pos.X) - buildPos.X) <= 16
                && std::abs(static_cast<int>(order->Pos.Y) - buildPos.Y) <= 16) return true;
        }
        const size_t count = upgrade.clearance.size() + 2;
        size_t recorded = 0;
        for (const auto& batch : upgradeBatches) recorded += batch.orders.size();
        if (scanned + count >= kMaxOrders || upgradeBatches.size() >= kMaxUpgradeBatches
            || recorded + count > kMaxOrders) return false;
        UpgradeBatch batch;
        std::vector<OrderIdentity> before;
        std::vector<std::pair<short, const UnitDefStruct*>> destructionTypes;
        try
        {
            upgradeBatches.reserve(kMaxUpgradeBatches);
            batch.orders.reserve(count);
            before.reserve(kMaxOrders);
            destructionTypes.reserve(count - 1);
            for (auto* building : upgrade.clearance)
                destructionTypes.emplace_back(building->UnitID, building->UnitType);
            destructionTypes.emplace_back(target.UnitID, target.UnitType);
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
            auto* destruction = isBuild ? nullptr : i < upgrade.clearance.size() ? upgrade.clearance[i] : &target;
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
        if (active) IDDrawSurface::OutptTxt("[MexUpgrade] build=extractor-placement-v1");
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

bool MexUpgrade::GetPreview(TAdynmemStruct* ta, Preview& preview)
{
    preview = {};
    Upgrade upgrade = {};
    if (!Enabled() || UpgradeControlHeld() || (GetAsyncKeyState(VK_MENU) & 0x8000))
    { ClearHoverContext(); return false; }
    if (!FindUpgradeTarget(ta, upgrade)) return false;
    const bool valid = PrepareUpgrade(*ta, upgrade, false);
    if (!upgrade.type) return false;
    preview.type = upgrade.type;
    preview.x = upgrade.buildPos.X;
    preview.y = upgrade.buildPos.Y;
    preview.z = upgrade.buildPos.Z;
    preview.valid = valid;
    return true;
}

void MexUpgrade::ClearPreview() { ClearHoverContext(); }

void MexUpgrade::OnGameTeardown()
{
    ClearHoverContext();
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
    // Explicit menu placement has the same red/no-click rule as hovering.
    // In particular Shift must not cancel a queued group through this building.
    if (HoverBuildingBlocksSite(*ta, ta->UnitDef[type], left, top)) return true;
    const bool shift = (keys & MK_SHIFT) != 0;
    // Cancellation remains exact even after the old mex has disappeared.
    // Never let native Shift toggle just the BUILD from a tracked group.
    if (shift && CancelPreparedAtPosition(*ta, *constructor, type, position))
    {
        if (applied) *applied = true;
        return true;
    }
    Upgrade upgrade = {};
    if (!FindPreparedUpgrade(*ta, *constructor, left, top, upgrade)) return false;
    const auto actions = UpgradeActions(*constructor);
    if (!actions.reclaim || !actions.build) return true;
    if (!PreparePreparedUpgrade(*ta, upgrade, left, top, false)) return true;
    QueueUpgrade(*ta, upgrade, actions, shift, true, applied);
    return true;
}

bool MexUpgrade::TryCommand(TAdynmemStruct* ta, const _MOUSEEVENT* mouse)
{
    if (!Enabled() || !ta || !mouse || UpgradeControlHeld(mouse->fwKeys)
        || (GetAsyncKeyState(VK_MENU) & 0x8000))
    { ClearHoverContext(); return false; }
    const bool shift = (mouse->fwKeys & MK_SHIFT) != 0;
    // An eligible extractor takes precedence over additive selection. All
    // other clicks fall through to the stock selection or order handler.
    const bool leftCommand = ta->InterfaceType == 0 && mouse->Msg == WM_LBUTTONUP && !(mouse->fwKeys & MK_RBUTTON);
    bool megamap = false;
#if USEMEGAMAP
    auto* controller = GUIExpander && GUIExpander->myMinimap
        ? GUIExpander->myMinimap->Controler : nullptr;
    megamap = controller && controller->IsBliting();
#endif
    // Megamap orders are issued on right-UP; the native battlefield handles
    // right-DOWN. Use the same phase as the caller so a press cannot fire twice.
    const bool rightCommand = ta->InterfaceType == 1
        && mouse->Msg == (megamap ? WM_RBUTTONUP : WM_RBUTTONDOWN)
        && !(mouse->fwKeys & MK_LBUTTON);
    if (!leftCommand && !rightCommand) return false;

    Upgrade upgrade = {};
    if (!FindUpgradeTarget(ta, upgrade)) return shift && CancelTrackedAtMouse(ta);
    // A red building hit consumes both ordinary and Shift clicks, preserving
    // the current queue and placement until the pointer moves back off it.
    if (upgrade.blockedByBuilding) return true;
    const auto actions = UpgradeActions(*upgrade.constructor);
    if (!actions.reclaim || !actions.build) return true;
    // Existing orders can still be cancelled if the site is now blocked.
    if (shift && CancelUpgrade(*ta, upgrade, actions)) return true;
    // A blocked armed placement behaves like native build placement: refuse
    // it without turning the same click into an unrelated move or attack.
    if (!PrepareUpgrade(*ta, upgrade, true)) return true;
    if (!QueueUpgrade(*ta, upgrade, actions, shift))
    {
        static unsigned rejectedLogs = 0;
        if (rejectedLogs < 8)
        {
            ++rejectedLogs;
            IDDrawSurface::OutptFmtTxt("[MexUpgrade] armed placement queue rejected: builder=%u extractor=%u build=%d",
                static_cast<unsigned short>(upgrade.constructor->UnitInGameIndex),
                static_cast<unsigned short>(upgrade.target->UnitInGameIndex), upgrade.type);
        }
    }
    // Once the player clicked an armed preview, an inability to queue it must
    // never turn that click into a stock move, attack or extractor selection.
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
    void ClearPreview() {}
    bool GetPreview(TAdynmemStruct*, Preview& preview) { preview = {}; return false; }
    void DrawFeedback(TAdynmemStruct*, _OFFSCREEN*) {}
    bool IsQueuedBuild(const TAdynmemStruct*, const UnitStruct*, const UnitOrdersStruct*) { return false; }
    bool TryCommand(TAdynmemStruct*, const _MOUSEEVENT*) { return false; }
    bool ProbePreparedBuild(TAdynmemStruct*, UnitDefStruct*, unsigned, int, PlayerStruct*, bool& valid)
    { valid = false; return false; }
    bool TryPreparedBuild(TAdynmemStruct*, unsigned, bool* applied)
    { if (applied) *applied = false; return false; }
}

#endif // MEX_UPGRADE_ENABLE
