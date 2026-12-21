#include "config.h"
#include "DisplayBackend/FrontendWinApi.h"
#include "oddraw.h"
#include "DrawnMove.h"

#ifndef DRAWN_MOVE_FORMATIONS_ENABLE
#error "DrawnMove requires config.h to define DRAWN_MOVE_FORMATIONS_ENABLE"
#endif

#if DRAWN_MOVE_FORMATIONS_ENABLE
#include "iddrawsurface.h"
#include "tamem.h"
#include "tafunctions.h"
#include "TAConfig.h"
#include "fullscreenminimap.h"
#include "GUIExpand.h"
#include "MegamapControl.h"
#include "SmallMapViewport.h"
#include "DrawnMoveGeometry.h"
#include <atomic>
#include <mutex>

#ifndef USEMEGAMAP
#error "DrawnMove requires config.h to define USEMEGAMAP"
#endif

namespace
{
    using DrawnMoveGeometry::Point;
    // Recursive: capture changes re-enter WinProc. The paint thread locks it too.
    std::recursive_mutex gestureMutex;
    struct UnitRef { UnitStruct* unit; short id; };
    struct SelectionRef {
        UnitStruct* unit;
        short type;
        UnitDefStruct* definition;
        bool wasLive;
    };
    struct Gesture {
        HWND window = NULL;
        UINT button = 0;
        bool cancelled = false, dragged = false, shift = false, trace = false;
        int player = -1, startX = 0, startY = 0;
        // Last cursor position, and the camera then.
        int cursorX = 0, cursorY = 0, eyeX = 0, eyeY = 0;
        TAdynmemStruct* world = NULL;
        unsigned char prepared = 0;
        bool megamap = false;
        std::vector<Point> path;
        std::vector<UnitRef> units;
    } g;
    UINT suppressedUp = 0;
    // Awaiting the WM_CHAR of an Esc that cancelled a drag.
    bool swallowEscape = false;
    unsigned gestureLogs = 0;

    bool EnabledByPlayer() {
        static const bool enabled=MyConfig->GetIniBool("DrawnMoveFormations",TRUE) != FALSE;
        return enabled;
    }
    // Set on the Ctrl+F2 Controls page.
    std::atomic<int> formationKey(VK_MENU);
    // Key messages give left/right modifiers their generic code.
    int GenericKey(int vk) {
        if (vk == VK_LMENU || vk == VK_RMENU) return VK_MENU;
        if (vk == VK_LSHIFT || vk == VK_RSHIFT) return VK_SHIFT;
        if (vk == VK_LCONTROL || vk == VK_RCONTROL) return VK_CONTROL;
        return vk;
    }
    bool KeyHeld() {
        const int key=formationKey.load();
        return key != 0 && (DisplayFrontend::GetAsyncKeyState(key) & 0x8000) != 0;
    }
    bool IsFormationKey(WPARAM vk) {
        const int key=formationKey.load();
        return key != 0 && GenericKey(static_cast<int>(vk)) == GenericKey(key);
    }
    bool Megamap() {
#if USEMEGAMAP
        return GUIExpander && GUIExpander->myMinimap && GUIExpander->myMinimap->Controler
            && GUIExpander->myMinimap->Controler->IsBliting();
#else
        return false;
#endif
    }
    bool Playable(TAdynmemStruct* ta) {
        if (!ta || DataShare->TAProgress != TAInGame || DataShare->PlayingDemo) return false;
        const int player = ta->LocalHumanPlayer_PlayerID;
        return player >= 0 && player < 10 && ta->Players[player].PlayerInfo
            && !(ta->Players[player].PlayerInfo->PropertyMask & WATCH)
            && ta->Players[player].My_PlayerType == Player_LocalHuman;
    }
    // FBI canmove is UnitDef+0x245 bit 7. tamem.h's UNITINFOMASK_0::canmove is
    // really standingmoveorder, which would leave out commanders and Roam units.
    const unsigned long UnitDefCanMove = 1ul << 7;
    bool SelectedMobile(UnitStruct* u, PlayerStruct* owner) {
        return u->UnitID && u->Owner_PlayerPtr0 == owner && u->UnitType
            && (u->UnitSelected & UnitSelected_State) && (u->UnitSelected & 0x10000000)
            && !(u->UnitSelected & 0x4000) && u->Nanoframe == 0.0f
            && (u->UnitType->UnitTypeMask_1 & UnitDefCanMove) && u->UnitType->bmcode != 0;
    }
    bool ValidGesture(TAdynmemStruct* ta) {
        if (!Playable(ta) || ta != g.world || ta->LocalHumanPlayer_PlayerID != g.player
            || ta->PrepareOrder_Type != g.prepared || Megamap() != g.megamap) return false;
        PlayerStruct* owner = &ta->Players[g.player];
        for (const UnitRef& ref : g.units)
            if (ref.unit->UnitID != ref.id || !SelectedMobile(ref.unit,owner)) return false;
        // Any selection change, even an added unit, cancels the gesture.
        std::size_t count=0;
        if (!owner->Units || !owner->UnitsAry_End) return false;
        for (UnitStruct* u=owner->Units; u<=owner->UnitsAry_End; ++u)
            if (SelectedMobile(u,owner)) ++count;
        return count == g.units.size();
    }
    bool GroundPoint(TAdynmemStruct* ta, int x, int y, Point& out) {
#if USEMEGAMAP
        if (Megamap()) {
            Position_Dword pos = {};
            if (!GUIExpander->myMinimap->Controler->FormationGroundPoint(&pos,x,y)) return false;
            out={double(pos.X),double(pos.Y)};
            return true;
        }
#endif
        const RECT& r=ta->GameSreen_Rect;
        if (!SmallMapViewport::ContainsScreen({r.left,r.top,r.right+1,r.bottom+1},
            ta->EyeBallMapXPos,ta->EyeBallMapYPos,ta->MapSizeX,ta->MapSizeY,x,y)) return false;
        const int wx=x-r.left+ta->EyeBallMapXPos;
        const int projectedY=y-r.top+ta->EyeBallMapYPos;
        // Project as TA's pointer update does; MouseMapPos can be one event old here.
        Position_Dword pos = {};
        GetPosition_Dword(wx,projectedY,&pos);
        if (pos.X >= ta->FeatureMapSizeX*16 || pos.Y >= (ta->FeatureMapSizeY-8)*16) return false;
        out={double(pos.X),double(pos.Y)};
        return true;
    }
    Position_Dword TerrainPosition(Point p) {
        Position_Dword pos = {};
        pos.X=static_cast<unsigned short>(p.x+0.5);
        pos.Y=static_cast<unsigned short>(p.y+0.5);
        // GetPosHeight gives the seabed under water (negative off-map); TA picks and
        // orders on max(terrain, sea), as GetPosition_Dword (0x484B50) does.
        const int height=GetPosHeight(&pos);
        const int sea=g.world->SeaLevel;
        pos.Z=static_cast<unsigned short>(height < sea ? sea : height);
        return pos;
    }
    void Cancel() {
        g.cancelled=true;
        g.path.clear();
        if (g.window && GetCapture() == g.window) ReleaseCapture();
    }
    void Finish() {
        HWND window=g.window;
        g=Gesture();
        if (window && GetCapture() == window) ReleaseCapture();
    }
    void Sample(Point point, bool endpoint) {
        if (!g.path.empty() && DrawnMoveGeometry::DistanceSquared(g.path.back(),point)<16 && !endpoint) return;
        if (g.path.size() >= 2048) {
            std::vector<Point> reduced;
            for (std::size_t i=0; i<g.path.size(); i+=2) reduced.push_back(g.path[i]);
            reduced.push_back(g.path.back());
            g.path.swap(reduced);
        }
        g.path.push_back(point);
    }
    void SeenCursor(TAdynmemStruct* ta, int x, int y) {
        g.cursorX=x; g.cursorY=y;
        g.eyeX=ta->EyeBallMapXPos; g.eyeY=ta->EyeBallMapYPos;
    }
    // Edge scrolling moves the map under a still cursor without mouse messages, so
    // sample once per painted frame. Never cancel here: WinProc owns the capture.
    void FollowScroll(TAdynmemStruct* ta) {
        if (ta->EyeBallMapXPos == g.eyeX && ta->EyeBallMapYPos == g.eyeY) return;
        Point point;
        if (GroundPoint(ta,g.cursorX,g.cursorY,point)) Sample(point,false);
        SeenCursor(ta,g.cursorX,g.cursorY);
    }
    bool IsLiveOwned(UnitStruct* unit, PlayerStruct* owner) {
        return unit->UnitID != 0 && unit->Owner_PlayerPtr0 == owner && unit->UnitType
            && (unit->UnitSelected & 0x10000000) && !(unit->UnitSelected & 0x4000);
    }
    SelectionRef CaptureSelection(UnitStruct* unit, PlayerStruct* owner) {
        return {unit,unit->UnitID,unit->UnitType,IsLiveOwned(unit,owner)};
    }
    bool SameLiveUnit(const SelectionRef& ref, PlayerStruct* owner) {
        // UnitID is a type id, not a generation: check definition, owner and life too.
        return ref.wasLive && IsLiveOwned(ref.unit,owner) && ref.unit->UnitID == ref.type
            && ref.unit->UnitType == ref.definition;
    }
    bool SameSlotBlock(PlayerStruct* owner, UnitStruct* first, UnitStruct* last) {
        return owner->Units == first && owner->UnitsAry_End == last;
    }
    void ClearSelection(UnitStruct* first, UnitStruct* last) {
        // TA's dispatcher scans this inclusive range and checks only the selection bit,
        // even on free slots, so clear every slot.
        for (UnitStruct* unit=first; unit<=last; ++unit)
            unit->UnitSelected &= ~UnitSelected_State;
    }
    std::vector<SelectionRef> SnapshotSelection(PlayerStruct* owner, UnitStruct* first, UnitStruct* last) {
        std::vector<SelectionRef> selection;
        unsigned staleFree=0, staleOther=0;
        for (UnitStruct* u=first; u<=last; ++u) {
            if (!(u->UnitSelected & UnitSelected_State)) continue;
            const SelectionRef ref=CaptureSelection(u,owner);
            selection.push_back(ref);
            if (!ref.wasLive) {
                if (u->UnitID == 0) ++staleFree;
                else ++staleOther;
            }
        }
        if (g.trace && (staleFree || staleOther))
            IDDrawSurface::OutptFmtTxt("[DrawnMove] quarantined selected slots: free=%u dead_or_foreign=%u",
                staleFree,staleOther);
        return selection;
    }
    void ApplyLiveSelection(PlayerStruct* owner, const std::vector<SelectionRef>& selection) {
        for (std::size_t i=0; i<selection.size(); ++i)
            if (SameLiveUnit(selection[i],owner)) selection[i].unit->UnitSelected |= UnitSelected_State;
    }
    void RestoreSelection(TAdynmemStruct* ta, PlayerStruct* owner, UnitStruct* first, UnitStruct* last,
        const std::vector<SelectionRef>& selection, bool shift, unsigned char prepared) {
        if (!SameSlotBlock(owner,first,last)) return;
        ClearSelection(first,last);
        ApplyLiveSelection(owner,selection);
        ta->PrepareOrder_Type=shift ? prepared : static_cast<unsigned char>(ordertype::STOP);
        // TA's map click sets this after its dispatcher call when Shift is held; each frame
        // with Shift up the engine then prepares STOP, clears it and lights the STOP button.
        // Setting it in both cases keeps a queued Move only while Shift is held.
        ta->BuildSpotState |= 0x20;
        UpdateSelectUnitEffect();
    }
    // Orders go through TA's own dispatcher; only the local slot block is touched.
    void DispatchFormation(TAdynmemStruct*, PlayerStruct*, UnitStruct*, UnitStruct*,
        const std::vector<SelectionRef>&, const std::vector<SelectionRef>&,
        const std::vector<Position_Dword>&, bool, unsigned char);
    bool CommitOrders() {
#ifdef _DEBUG
        static const bool noOrders=MyConfig->GetIniBool("DrawnMoveTestNoOrders",FALSE) != FALSE;
        return !noOrders;
#else
        return true;
#endif
    }
    void Issue(TAdynmemStruct* ta) {
        if (!CommitOrders()) return;
        std::vector<Point> origins;
        for (const UnitRef& ref : g.units) origins.push_back({double(ref.unit->XPos),double(ref.unit->YPos)});
        const std::vector<Point> slots=DrawnMoveGeometry::Resample(g.path,g.units.size());
        const std::vector<std::size_t> assignment=DrawnMoveGeometry::Assign(origins,slots);
        PlayerStruct* owner=&ta->Players[g.player];
        UnitStruct* first=owner->Units;
        UnitStruct* last=owner->UnitsAry_End;
        if (!first || !last || last < first) return;
        const std::vector<SelectionRef> selection=SnapshotSelection(owner,first,last);
        // Shortest trips are ordered first.
        const std::vector<std::size_t> order=DrawnMoveGeometry::DispatchOrder(origins,slots,assignment);
        std::vector<SelectionRef> targets;
        // Allocate and read terrain before touching the selection.
        std::vector<Position_Dword> destinations;
        for (std::size_t i : order) {
            targets.push_back(CaptureSelection(g.units[i].unit,owner));
            destinations.push_back(TerrainPosition(slots[assignment[i]]));
        }
        const unsigned char prepared=ta->PrepareOrder_Type;
        // Dispatch is a separate function so __finally can restore the selection
        // (MSVC C2712 forbids SEH next to vectors).
        DispatchFormation(ta,owner,first,last,selection,targets,destinations,g.shift,prepared);
    }
    void Complete(TAdynmemStruct* ta) {
        __try { Issue(ta); }
        __finally { Finish(); }
    }
    // The dispatcher (0x48CF30) targets MouseOverUnit, which follows the cursor during a
    // drag: it would skip that unit and turn MOVE into repair, reclaim, load and so on.
    void DispatchFormation(TAdynmemStruct* ta, PlayerStruct* owner, UnitStruct* first, UnitStruct* last,
        const std::vector<SelectionRef>& selection, const std::vector<SelectionRef>& targets,
        const std::vector<Position_Dword>& destinations, bool shift, unsigned char prepared) {
        const unsigned short hovered=ta->MouseOverUnit;
        __try {
            ta->MouseOverUnit=0;
            for (std::size_t i=0; i<targets.size(); ++i) {
                // An earlier engine call may have freed or transferred units: recheck.
                if (!SameSlotBlock(owner,first,last)) break;
                ClearSelection(first,last);
                if (!SameLiveUnit(targets[i],owner)) continue;
                UnitStruct* unit=targets[i].unit;
                unit->UnitSelected |= UnitSelected_State;
                UpdateSelectUnitEffect();
                const Position_Dword& p=destinations[i];
                SendOrder(p.X,p.Y,p.Z,ordertype::MOVE,shift);
            }
        }
        __finally {
            ta->MouseOverUnit=hovered;
            RestoreSelection(ta,owner,first,last,selection,shift,prepared);
        }
    }
    void DispatchGroup(TAdynmemStruct* ta, PlayerStruct* owner, UnitStruct* first, UnitStruct* last,
        const std::vector<SelectionRef>& selection, const Position_Dword& position, bool shift,
        unsigned char prepared) {
        const unsigned short hovered=ta->MouseOverUnit;
        __try {
            ta->MouseOverUnit=0;
            if (SameSlotBlock(owner,first,last)) {
                ClearSelection(first,last);
                ApplyLiveSelection(owner,selection);
                UpdateSelectUnitEffect();
                SendOrder(position.X,position.Y,position.Z,ordertype::MOVE,shift);
            }
        }
        __finally {
            ta->MouseOverUnit=hovered;
            RestoreSelection(ta,owner,first,last,selection,shift,prepared);
        }
    }
    void IssueClick(TAdynmemStruct* ta, const Position_Dword& position) {
        if (!CommitOrders()) return;
        PlayerStruct* owner=&ta->Players[g.player];
        UnitStruct* first=owner->Units;
        UnitStruct* last=owner->UnitsAry_End;
        if (!first || !last || last < first) return;
        const std::vector<SelectionRef> selection=SnapshotSelection(owner,first,last);
        DispatchGroup(ta,owner,first,last,selection,position,g.shift,ta->PrepareOrder_Type);
    }
    void CompleteClick(TAdynmemStruct* ta, const Position_Dword& position) {
        __try { IssueClick(ta,position); }
        __finally { Finish(); }
    }

}

namespace DrawnMove
{
    void LogBuild() {
#if USEMEGAMAP
        IDDrawSurface::OutptTxt("[DrawnMove] compiled-megamap=enabled");
#else
        IDDrawSurface::OutptTxt("[DrawnMove] compiled-megamap=disabled");
#endif
    }
    bool OwnsInput() {
        std::lock_guard<std::recursive_mutex> lock(gestureMutex);
        return g.button != 0 || suppressedUp != 0;
    }
    bool WantsPress() { return KeyHeld() && EnabledByPlayer(); }
    void SetKey(int virtualKey) { formationKey.store(virtualKey); }
    bool Message(HWND window, UINT message, WPARAM keys, LPARAM position, bool allowStart, bool fromMegamap) {
        std::lock_guard<std::recursive_mutex> lock(gestureMutex);
        // A rapid second press arrives as DBLCLK: keep it from type selection.
        if (message == WM_LBUTTONDBLCLK) message=WM_LBUTTONDOWN;
        else if (message == WM_RBUTTONDBLCLK) message=WM_RBUTTONDOWN;
        TAdynmemStruct* ta=*TAmainStruct_PtrPtr;
        const int x=static_cast<short>(LOWORD(position)), y=static_cast<short>(HIWORD(position));
        if (message == suppressedUp && suppressedUp != 0) { suppressedUp=0; return true; }
        // TA clears the selection on Esc's WM_CHAR: swallow the one that follows a
        // cancel. Its key-up or a new press ends the wait.
        if (swallowEscape) {
            if (message == WM_CHAR && keys == VK_ESCAPE) { swallowEscape=false; return true; }
            if ((message == WM_KEYUP && keys == VK_ESCAPE)
                || message == WM_LBUTTONDOWN || message == WM_RBUTTONDOWN) swallowEscape=false;
        }
        // The release may have happened outside the window: a move without the button
        // ends a cancelled gesture, and a new press starts over.
        if (message == WM_MOUSEMOVE) {
            const bool left=(keys & MK_LBUTTON) != 0, right=(keys & MK_RBUTTON) != 0;
            if (suppressedUp && !(suppressedUp == WM_LBUTTONUP ? left : right)) suppressedUp=0;
            if (g.button && g.cancelled && !(g.button == WM_LBUTTONDOWN ? left : right)) Finish();
        }
        if (g.button && g.cancelled && (message == WM_LBUTTONDOWN || message == WM_RBUTTONDOWN)) Finish();
        if (g.button) {
            if ((message == WM_LBUTTONDOWN || message == WM_RBUTTONDOWN) && message != g.button)
                suppressedUp=message == WM_LBUTTONDOWN ? WM_LBUTTONUP : WM_RBUTTONUP;
            const UINT up=g.button == WM_LBUTTONDOWN ? WM_LBUTTONUP : WM_RBUTTONUP;
            if (message == WM_KEYDOWN && keys == VK_ESCAPE) swallowEscape=true;
            if (message == WM_KILLFOCUS || message == WM_CANCELMODE || message == WM_CAPTURECHANGED
                || (message == WM_ACTIVATEAPP && !keys)
                || ((message == WM_KEYDOWN || message == WM_SYSKEYDOWN)
                    && keys != VK_SHIFT && !IsFormationKey(keys))
                || message == WM_LBUTTONDOWN || message == WM_RBUTTONDOWN || message == WM_MOUSEWHEEL)
                Cancel();
            if (!g.cancelled && !ValidGesture(ta)) Cancel();
            if (message == up) {
                // Like a native click, queueing follows Shift at the release.
                g.shift=(keys & MK_SHIFT) != 0;
                const int dx=x-g.startX, dy=y-g.startY;
                if (dx*dx+dy*dy >= 36) g.dragged=true;
                Point point;
                if (!g.cancelled && GroundPoint(ta,x,y,point)) {
                    if (g.dragged) { Sample(point,true); Complete(ta); return true; }
                    else {
                        const Position_Dword p=TerrainPosition(g.path.front());
                        CompleteClick(ta,p);
                        return true;
                    }
                }
                Finish();
                return true;
            }
            if (message == WM_MOUSEMOVE) {
                if (!g.cancelled) {
                    const int dx=x-g.startX, dy=y-g.startY;
                    if (dx*dx+dy*dy >= 36) g.dragged=true;
                    Point point;
                    if (GroundPoint(ta,x,y,point)) { Sample(point,false); SeenCursor(ta,x,y); }
                    else Cancel(); // off the map or over UI
                }
                return true;
            }
            // Eat mouse buttons, so a cancel issues no order. Keys still reach TA.
            return message == WM_LBUTTONDOWN || message == WM_RBUTTONDOWN
                || message == WM_LBUTTONUP || message == WM_RBUTTONUP;
        }
        // The key is checked only at the press (mouse wParam has no Alt bit).
        // Cheapest tests come first.
        if ((message != WM_LBUTTONDOWN && message != WM_RBUTTONDOWN) || !allowStart || !KeyHeld()
            || !Playable(ta) || Megamap() != fromMegamap) return false;
        // The megamap just refreshed MouseOverUnit; the stored cursor is a frame old.
        const int cursor=fromMegamap ? CorretCursor_InGame(ta->PrepareOrder_Type) : ta->CurrentCursora_Index;
        const bool explicitMove=ta->PrepareOrder_Type == ordertype::MOVE;
        if (!explicitMove && ta->PrepareOrder_Type != ordertype::STOP) return false;
        // InterfaceType 0 orders with the left button, else the right one.
        // A prepared Move is always a left click.
        const bool rightInterface=ta->InterfaceType != 0;
        const UINT moveButton=explicitMove || !rightInterface ? WM_LBUTTONDOWN : WM_RBUTTONDOWN;
        if (message != moveButton) return false;
        // With no prepared order, the right-button interface shows the plain arrow
        // over empty ground. Other targets have their own cursors.
        const bool movementCursor=cursor == cursormove
            || ((rightInterface || fromMegamap) && cursor == cursornormal && ta->PrepareOrder_Type == ordertype::STOP);
        if (!EnabledByPlayer() || ta->MouseOverUnit || !movementCursor) return false;
        Point point;
        if (!GroundPoint(ta,x,y,point)) return false;
        const int player=ta->LocalHumanPlayer_PlayerID;
        PlayerStruct* owner=&ta->Players[player];
        if (!owner->Units || !owner->UnitsAry_End) return false;
        Gesture next;
        for (UnitStruct* u=owner->Units; u<=owner->UnitsAry_End; ++u)
            if (SelectedMobile(u,owner)) next.units.push_back({u,u->UnitID});
        if (next.units.size() < 2) return false;
        next.window=window; next.button=message; next.player=player; next.world=ta;
        next.prepared=ta->PrepareOrder_Type; next.shift=(keys & MK_SHIFT) != 0;
        next.megamap=fromMegamap;
        next.startX=x; next.startY=y; next.path.push_back(point);
        next.trace=gestureLogs < 32;
        if (next.trace) ++gestureLogs;
        g=next;
        SetCapture(window);
        if (g.trace)
            IDDrawSurface::OutptFmtTxt("[DrawnMove] begin view=%s units=%u shift=%d cursor=%d preview=%d orders=%d",
                fromMegamap ? "megamap" : "battlefield",static_cast<unsigned>(g.units.size()),g.shift,cursor,
                MyConfig->GetIniBool("DrawnMovePreview",TRUE),CommitOrders());
        return true;
    }

    void Draw(LPDIRECTDRAWSURFACE surface) {
        static const bool preview=MyConfig->GetIniBool("DrawnMovePreview",TRUE) != FALSE;
        std::lock_guard<std::recursive_mutex> lock(gestureMutex);
        if (!OwnsInput() || g.cancelled || !g.dragged || !ValidGesture(*TAmainStruct_PtrPtr)) return;
        // Runs with the preview off too: that setting must not change the orders.
        FollowScroll(g.world);
        if (!preview) return;
        const std::vector<Point> markers=DrawnMoveGeometry::Resample(g.path,g.units.size());
        std::vector<POINT> positions;
        RECT clip=g.world->GameSreen_Rect;
        for (const Point& point : markers) {
            const Position_Dword p=TerrainPosition(point);
            POINT screen = {};
#if USEMEGAMAP
            if (g.megamap) {
                if (!GUIExpander->myMinimap->Controler->FormationScreenPoint(&screen,&clip,p)) continue;
            } else
#endif
            {
                screen.x=p.X-g.world->EyeBallMapXPos+clip.left;
                screen.y=p.Y-g.world->EyeBallMapYPos+clip.top-p.Z/2;
            }
            positions.push_back(screen);
        }
        DDSURFACEDESC desc = {};
        desc.dwSize=sizeof(desc);
        if (surface->Lock(NULL,&desc,DDLOCK_WAIT | DDLOCK_SURFACEMEMORYPTR,NULL) != DD_OK) return;
        if (desc.ddpfPixelFormat.dwRGBBitCount != 8) { surface->Unlock(NULL); return; }
        const RECT& r=clip;
        auto pixel=[&](int x,int y,int color) {
            if (x>=r.left && x<=r.right && y>=r.top && y<=r.bottom && x>=0 && y>=0
                && x<static_cast<int>(desc.dwWidth) && y<static_cast<int>(desc.dwHeight))
                static_cast<unsigned char*>(desc.lpSurface)[y*desc.lPitch+x]=static_cast<unsigned char>(color);
        };
        for (const POINT& p : positions) {
            const int x=p.x, y=p.y;
            for (int d=-3; d<=3; ++d) {
                pixel(x+d,y-3,234); pixel(x+d,y+3,234);
                pixel(x-3,y+d,234); pixel(x+3,y+d,234);
            }
        }
        surface->Unlock(NULL);
    }
}

#else

// Switch off: no-op stubs; native controls are unchanged.
namespace DrawnMove
{
    void LogBuild() {}
    bool OwnsInput() { return false; }
    bool WantsPress() { return false; }
    void SetKey(int) {}
    bool Message(HWND, UINT, WPARAM, LPARAM, bool, bool) { return false; }
    void Draw(LPDIRECTDRAWSURFACE) {}
}

#endif
