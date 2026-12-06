#!/usr/bin/env python3
"""Exercise the original row commit and prepared-build native call wrappers.

Only the native preview/left-click boundary and mex planner are doubled. The
production slot loop, ClickBuilding and call-site wrappers are extracted each
run. Geometry, arbitrary-angle rows and wheel handling remain upstream code.
Planner safety and order transactions are covered by mex_upgrade_test.py;
this test catches routing/coordinate mistakes
between row slots and that planner, including CTAHook's short message buffer.
"""

import os
import re
from pathlib import Path
import shlex
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True


def extract_method(source, signature):
    start = source.index(signature)
    opening = source.index("{", start)
    tokens = re.compile(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'|[{}]', re.S)
    depth = 0
    for token in tokens.finditer(source, opening):
        if token.group() == "{":
            depth += 1
        elif token.group() == "}":
            depth -= 1
            if depth == 0:
                return source[start:token.end()]
    raise RuntimeError("Unclosed production method: " + signature)



DDRAW = Path(__file__).resolve().parent.parent


HARNESS = r'''
#include <algorithm>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <map>
#include <string>
#include <utility>
#include <vector>

#define __stdcall
constexpr int VK_MENU=0x12,VK_LMENU=0xa4,VK_RMENU=0xa5;
static bool altDown=false;
static short GetAsyncKeyState(int key) {
    return key==VK_MENU && !altDown ? 0 : static_cast<short>(0x8000);
}
using BYTE = unsigned char;
using DWORD = std::uint32_t;
static DWORD callerAddress=0x00498F9Du;
void* _AddressOfReturnAddress(){return &callerAddress;}
using Point = std::pair<int, int>;
static bool mexEnabled = true;
namespace ordertype { constexpr int STOP = 1, BUILD = 14; }
struct MOUSEEVENT { int x, y; unsigned fwKeys; int flags; unsigned Msg; };
struct Position { unsigned short X = 0, Y = 0, Z = 0; };
struct PlayerStruct;
struct UnitDefStruct { int FootX = 4, FootY = 4; float extractsmetal = 0; };
struct PlayerStruct {};
struct TAdynmemStruct {
    int LocalHumanPlayer_PlayerID = 0, BuildUnitID = 1, PrepareOrder_Type = ordertype::BUILD;
    unsigned BuildSpotState = 6;
    Position MouseMapPos;
    UnitDefStruct definitions[3];
    UnitDefStruct* UnitDef = definitions;
    unsigned UNITINFOCount = 3;
    PlayerStruct Players[10];
    // The mega cursor deliberately points elsewhere. Prepared grid APIs must
    // use the temporary planned site, never a hover/physical-pointer lookup.
    bool megamap = false;
    Point physicalPointer = {12000, 15000};
};
static TAdynmemStruct* world = nullptr;
TAdynmemStruct** TAmainStruct_PtrPtr = &world;
struct Decision {
    bool eligible = false, valid = true, stockValid = true;
    int anchor = 0;
};
struct Event {
    std::string route;
    Point point;
    unsigned keys;
    int type, anchor;
};
static std::map<Point, Decision> sites;
static std::vector<Event> events;
static std::vector<Point> probes;
static unsigned fallbackProbes = 0;
static int nativePreviewMarker = 0;
static int Floor16(int x) { return x >= 0 ? x / 16 : -((15 - x) / 16); }
static unsigned PackedCell(const Position& point, const UnitDefStruct& def) {
    const int x = Floor16(static_cast<int>(point.X) + 8 - def.FootX * 8);
    const int y = Floor16(static_cast<int>(point.Y) + 8 - def.FootY * 8);
    return static_cast<unsigned short>(x) | (static_cast<unsigned>(static_cast<unsigned short>(y)) << 16);
}
static Point Site(unsigned packed, const UnitDefStruct& def) {
    return {static_cast<short>(packed & 0xffff) * 16 + def.FootX * 8,
        static_cast<short>(packed >> 16) * 16 + def.FootY * 8};
}
static Point CurrentSite() {
    const auto& def = world->UnitDef[world->BuildUnitID];
    return Site(PackedCell(world->MouseMapPos, def), def);
}
namespace MexUpgrade {
    bool Enabled() { return mexEnabled; }
    bool ProbePreparedBuild(TAdynmemStruct* ta, UnitDefStruct* def, unsigned packed,
        int ignored, PlayerStruct* owner, bool& valid) {
        assert(ta == world && def == &ta->UnitDef[ta->BuildUnitID]
            && ignored == nativePreviewMarker && (ignored == 0 || ignored == 1));
        assert(owner == &ta->Players[ta->LocalHumanPlayer_PlayerID]);
        const Point at = Site(packed, *def);
        assert(at != ta->physicalPointer);
        const auto found = sites.find(at);
        assert(found != sites.end());
        if (!mexEnabled || !found->second.eligible) return false;
        valid = found->second.valid;
        return true;
    }
    bool TryPreparedBuild(TAdynmemStruct* ta, unsigned keys, bool* applied) {
        *applied=false;
        assert(ta == world && ta->PrepareOrder_Type == ordertype::BUILD);
        const Point at = CurrentSite();
        assert(at != ta->physicalPointer);
        const auto found = sites.find(at);
        assert(found != sites.end());
        if (!mexEnabled || !found->second.eligible) return false;
        assert(found->second.valid);
        events.push_back({"upgrade", at, keys, ta->BuildUnitID, found->second.anchor});
        *applied=true;
        return true;
    }
}
static int NativeCanBuildAt(UnitDefStruct* def, unsigned packed, int ignored, PlayerStruct* owner) {
    assert(def == &world->UnitDef[world->BuildUnitID] && ignored == nativePreviewMarker);
    assert(owner == &world->Players[world->LocalHumanPlayer_PlayerID]);
    ++fallbackProbes;
    return sites.at(Site(packed, *def)).stockValid ? 1 : 0;
}
static void NativeIssueBuild(const void* message) {
    unsigned keys = 0;
    std::memcpy(&keys, static_cast<const BYTE*>(message) + 8, sizeof(keys));
    const Point at = CurrentSite();
    assert(sites.at(at).stockValid);
    events.push_back({"native", at, keys, world->BuildUnitID, 0});
}

// PRODUCTION_WRAPPERS

// Native TestBuildSpot supplies these exact four arguments. Its rest of the
// renderer is outside this test; the returned validity gates HandleLeftClick.
static void NativeTestBuildSpot() {
    UnitDefStruct* def = &world->UnitDef[world->BuildUnitID];
    const unsigned packed = PackedCell(world->MouseMapPos, *def);
    probes.push_back(Site(packed, *def));
    auto* owner = &world->Players[world->LocalHumanPlayer_PlayerID];
#if MEX_UPGRADE_ENABLE
    const int valid = ProbePreparedExtractorBuild(def, packed, nativePreviewMarker, owner);
#else
    const int valid = NativeCanBuildAt(def, packed, nativePreviewMarker, owner);
#endif
    world->BuildSpotState = valid ? 70 : 6;
}
static void NativeMapClick(void* message) {
    assert(world->PrepareOrder_Type == ordertype::BUILD);
    if (!(world->BuildSpotState & 0x40)) return;
#if MEX_UPGRADE_ENABLE
    DispatchPreparedExtractorBuild(message);
#else
    NativeIssueBuild(message);
#endif
}
class CTAHook {
public:
    TAdynmemStruct state;
    TAdynmemStruct* TAdynmem = &state;
    int FootPrintX = 4, FootPrintY = 4;
    bool WriteLine = true, RingWrite = false, OptimizeRows = false;
    int VirtualKeyCode = 88, MouseOverUnit = 0, hoveredUnit = 17, rings = 0, enabledRects = 0;
    int optimized = 0;
    short XMatrix[1000], YMatrix[1000];
    struct msgstruct { int xpos, ypos, shiftstatus; };
    void (*TestBuildSpot)() = NativeTestBuildSpot;
    void (*TAMapClick)(void*) = NativeMapClick;
    CTAHook() {
        std::fill(XMatrix, XMatrix + 1000, -1);
        std::fill(YMatrix, YMatrix + 1000, -1);
        state.MouseMapPos.X = 777;
        state.MouseMapPos.Y = 999;
        state.MouseMapPos.Z = 42;
    }
    void WriteDTLine();
#if MEX_UPGRADE_ENABLE
    bool IsExtractorRowBuild() const;
    void RefreshExtractorRowPriority();
#endif
#if GRID_BUILDING_ENABLE
    bool LineKeyIsAlt() const;
    bool GridRequested() const;
#endif
    void HoverRingMessage();
    const UnitDefStruct& GetBuildUnit() const { return state.UnitDef[state.BuildUnitID]; }
    unsigned short FindMouseUnit() { return static_cast<unsigned short>(hoveredUnit); }
    void CalculateRing() { ++rings; }
    void EnableTABuildRect() { ++enabledRects; }
    void ClickBuilding(int x, int y, bool shiftBuild = true);
    void OptimizeDTRows() { ++optimized; }
    void Load(const std::vector<Point>& plan) {
        assert(plan.size() < 1000);
        for (std::size_t i = 0; i < plan.size(); ++i) {
            XMatrix[i] = static_cast<short>(plan[i].first);
            YMatrix[i] = static_cast<short>(plan[i].second);
        }
        XMatrix[plan.size()] = YMatrix[plan.size()] = -1;
    }
};

// PRODUCTION_GRID

static std::vector<Point> Snapshot(const CTAHook& hook) {
    std::vector<Point> result;
    for (int i = 0; i < 1000; ++i) {
        if (hook.XMatrix[i] == -1 || hook.YMatrix[i] == -1) return result;
        result.emplace_back(static_cast<unsigned short>(hook.XMatrix[i]),
            static_cast<unsigned short>(hook.YMatrix[i]));
    }
    assert(false && "Missing grid plan sentinel");
    return result;
}
static void Seed(const std::vector<Point>& plan) {
    sites.clear(); events.clear(); probes.clear(); fallbackProbes = 0;
    for (std::size_t i = 0; i < plan.size(); ++i) {
        Decision decision;
        if (i % 5 == 0 || i % 5 == 3) {
            decision.eligible = true; decision.stockValid = false;
            decision.anchor = 17; // Different slots deliberately share one old mex.
        } else if (i % 5 == 2) {
            decision.eligible = true; decision.valid = false; decision.stockValid = false;
            decision.anchor = 18;
        } else if (i % 5 == 4) {
            // Native yardmap-open tiles may already be green: dispatch still
            // needs the explicit replacement check, not a prior red-state latch.
            decision.eligible = true; decision.stockValid = true; decision.anchor = 19;
        }
        sites[plan[i]] = decision;
    }
}
static void CheckDispatch(CTAHook& hook, const std::vector<Point>& plan, bool enabled, bool shift = true) {
    world = &hook.state;
    mexEnabled = enabled;
    Seed(plan);
    const Position saved = world->MouseMapPos;
    const int savedType = world->BuildUnitID;
    if (!shift) {
        assert(plan.size() == 1);
        hook.ClickBuilding(plan[0].first, plan[0].second, false);
    } else {
        hook.WriteDTLine();
    }
    assert(world->MouseMapPos.X == saved.X && world->MouseMapPos.Y == saved.Y
        && world->MouseMapPos.Z == saved.Z && world->BuildUnitID == savedType);
    assert(probes == plan && Snapshot(hook) == plan);
    std::size_t dispatched = 0;
    unsigned expectedFallbackProbes = 0;
    for (const auto& at : plan) {
        const auto decision = sites.at(at);
        const bool upgrade = MEX_UPGRADE_ENABLE && enabled && decision.eligible;
        if (!upgrade) ++expectedFallbackProbes;
        const bool valid = upgrade ? decision.valid : decision.stockValid;
        if (!valid) continue;
        assert(dispatched < events.size());
        const auto& event = events[dispatched++];
        assert(event.point == at && event.type == savedType);
        assert(event.keys == (shift ? 5u : 0u));
        assert(event.route == (upgrade ? "upgrade" : "native"));
        assert(event.anchor == (upgrade ? decision.anchor : 0));
    }
    assert(events.size() == dispatched && fallbackProbes == expectedFallbackProbes);
}
static void TestMixedPlans() {
    const std::vector<std::vector<Point>> plans = {
        {{160,320}, {224,320}, {288,320}, {352,320}, {416,320}},
        {{160,320}, {160,384}, {160,448}, {160,512}, {160,576}},
        {{160,320}, {224,384}, {288,448}, {352,512}, {416,576}}, // Diagonal row.
        {{160,320}, {256,320}, {352,320}, {448,320}, {544,320}}, // Wheel spacing.
        {{160,320}, {224,320}, {224,384}, {160,384}}, // Ring.
        {{160,320}, {224,320}, {288,320}, {288,384}, {224,384}, {160,384}},
        {{34016,320}, {34080,320}, {34144,320}, {34144,384}, {34080,384}, {34016,384}}
    };
    for (const auto& plan : plans) for (bool mega : {false, true})
    for (bool enabled : {false, true}) for (int type : {1, 2}) {
        CTAHook hook; hook.state.megamap = mega; hook.state.BuildUnitID = type;
        hook.Load(plan);
        CheckDispatch(hook, plan, enabled);
    }
    for (bool mega : {false, true}) {
        CTAHook hook; hook.state.megamap = mega;
        const std::vector<Point> single = {{160,320}}; hook.Load(single);
        CheckDispatch(hook, single, true, false);
    }
}
static void TestExtractorRowPriority() {
    for (bool mega : {false, true}) for (bool enabled : {false, true})
    for (float extraction : {0.0f, 1.0f, 4.0f, 12.0f})
    for (bool alt : {false,true}) for (int lineKey : {88,VK_MENU}) {
        if(lineKey==VK_MENU && !alt)continue; // The line tool requires its binding held.
        CTAHook hook; hook.state.megamap = mega; hook.WriteLine = false;
        hook.VirtualKeyCode=lineKey;altDown=alt;
        hook.state.UnitDef[1].extractsmetal = extraction;
        mexEnabled = enabled;
        hook.HoverRingMessage();
        const bool extractorRow = MEX_UPGRADE_ENABLE && enabled && extraction > 0;
        const bool grid = GRID_BUILDING_ENABLE && alt && lineKey!=VK_MENU;
        assert(hook.RingWrite == !(extractorRow || grid));
        assert(hook.rings == ((extractorRow || grid) ? 0 : 1));
        hook.RingWrite = true; hook.XMatrix[0] = hook.YMatrix[0] = 111;
#if MEX_UPGRADE_ENABLE
        hook.RefreshExtractorRowPriority();
#endif
        assert(hook.RingWrite == !extractorRow);
        if (extractorRow) {
            assert(hook.XMatrix[0] == -1 && hook.YMatrix[0] == -1 && hook.enabledRects > 0);
            hook.WriteLine = true; hook.RingWrite = true;
            hook.XMatrix[0] = 320; hook.YMatrix[0] = 448;
#if MEX_UPGRADE_ENABLE
            hook.RefreshExtractorRowPriority();
#endif
            assert(!hook.RingWrite && hook.XMatrix[0] == 320 && hook.YMatrix[0] == 448);
        }
    }
}
int main() {
    // ConstructionKickout changes native PUSH 0 to PUSH 1 at 0x4198C3.
    for (int marker : {0, 1}) {
        nativePreviewMarker = marker;
        TestMixedPlans();
    }
    TestExtractorRowPriority();
    std::cout << "Extractor native row routing and ring priority passed: mex=" << MEX_UPGRADE_ENABLE
        << " grid=" << GRID_BUILDING_ENABLE << '\n';
}
'''


def main():
    source = (DDRAW / "tahook.cpp").read_text()
    hooks = (DDRAW / "TABugFix.cpp").read_text()
    wrappers = "\n\n".join(extract_method(hooks, signature) for signature in (
        "int __stdcall ProbePreparedExtractorBuild(",
        "void __stdcall DispatchPreparedExtractorBuild(",
    ))
    for bridge, mock in (
        ("reinterpret_cast<int (__stdcall*)(UnitDefStruct*, unsigned, int, PlayerStruct*)>(\n"
         "            0x0047D2E0u)", "NativeCanBuildAt"),
        ("reinterpret_cast<void (__stdcall*)(const void*)>(0x00419670u)", "NativeIssueBuild"),
    ):
        if wrappers.count(bridge) != 1:
            raise RuntimeError("Expected one prepared native boundary: " + bridge)
        wrappers = wrappers.replace(bridge, mock)
    grid = "\n\n".join(extract_method(source, signature) for signature in (
        "void CTAHook::WriteDTLine()", "void CTAHook::ClickBuilding(",
    ))
    grid += "\n#if MEX_UPGRADE_ENABLE\n" + "\n\n".join(extract_method(source, signature) for signature in (
        "bool CTAHook::IsExtractorRowBuild() const", "void CTAHook::RefreshExtractorRowPriority()",
    )) + "\n#endif\n"
    grid += "\n#if GRID_BUILDING_ENABLE\n" + "\n\n".join(extract_method(source, signature) for signature in (
        "bool CTAHook::LineKeyIsAlt() const", "bool CTAHook::GridRequested() const",
    )) + "\n#endif\n"
    mouse_move = source.index("case WM_MOUSEMOVE:", source.index("bool CTAHook::Message("))
    ring = extract_method(source[mouse_move:], "else if((ordertype::BUILD==TAdynmem->PrepareOrder_Type)")
    grid += "\nvoid CTAHook::HoverRingMessage() {" + ring.replace("else if", "if", 1) + "}\n"
    message = extract_method(source, "bool CTAHook::Message(")
    assert message.index("RefreshExtractorRowPriority();") < message.index("case WM_LBUTTONDOWN:")
    harness = HARNESS.replace("// PRODUCTION_WRAPPERS", "#if MEX_UPGRADE_ENABLE\n" + wrappers + "\n#endif")
    harness = harness.replace("// PRODUCTION_GRID", grid)
    env = os.environ.copy()
    env["ASAN_OPTIONS"] = env.get("ASAN_OPTIONS", "") + ":detect_leaks=0"
    cxx = shlex.split(os.environ.get("CXX", "g++"))
    with tempfile.TemporaryDirectory(prefix="mex-row-io-test-") as temp:
        cpp = Path(temp) / "mex_row_io_test.cpp"
        cpp.write_text(harness)
        for mex in (0, 1):
            for grid in (0, 1):
                binary = Path(temp) / f"mex_row_{mex}_grid_{grid}"
                subprocess.run(cxx + [
                    "-std=c++11", "-Wall", "-Wextra", "-Werror", "-g",
                    "-fsanitize=address,undefined", "-fno-omit-frame-pointer",
                    f"-DMEX_UPGRADE_ENABLE={mex}", f"-DGRID_BUILDING_ENABLE={grid}",
                    "-I", str(DDRAW), str(cpp), "-o", str(binary),
                ], check=True)
                subprocess.run([str(binary)], check=True, env=env)


if __name__ == "__main__":
    main()
