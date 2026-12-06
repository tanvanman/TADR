UnitStruct units[5];
UnitDef defs[5];
PlayerInfo info;
LPARAM xy(int x,int y) { return (unsigned(y)&65535)<<16 | (unsigned(x)&65535); }
bool event(UINT message,int x=300,int y=300,unsigned keys=0,bool start=true,bool megamap=false) {
    return DrawnMove::Message(reinterpret_cast<HWND>(1),message,keys,xy(x,y),start,megamap);
}
void reset(int interface=1) {
    event(WM_CANCELMODE); event(WM_LBUTTONUP); event(WM_RBUTTONUP);
    assert(!DrawnMove::OwnsInput());
    world=TAdynmemStruct(); share=Share(); orders.clear();dispatchCallback={};megaController.visible=false;altHeld=true;
    terrainHeight={};
    heldKeyCode=VK_MENU;DrawnMove::SetKey(VK_MENU);
    world.InterfaceType=interface;
    world.Players[0].PlayerInfo=&info; info.PropertyMask=0;
    world.BeginUnitsArray_p=units;world.EndOfUnitsArray_p=units+5;
    world.Players[0].Units=units;world.Players[0].UnitsAry_End=units+3;
    for(int i=0;i<5;++i) {
        units[i]=UnitStruct();defs[i]=UnitDef();
        units[i].UnitType=&defs[i];units[i].Owner_PlayerPtr0=&world.Players[0];
        units[i].XPos=100+i*50;
    }
    units[3].UnitSelected &= ~UnitSelected_State;
    units[4].UnitSelected &= ~UnitSelected_State;
    units[4].Owner_PlayerPtr0=&world.Players[1];
}
void selected() {
    for(int i=0;i<3;++i) assert(units[i].UnitSelected & UnitSelected_State);
    assert(!(units[3].UnitSelected & UnitSelected_State));
}

#if DRAWN_MOVE_FORMATIONS_ENABLE
constexpr bool diagnosticNoOrders =
#if defined(_DEBUG) && DRAWN_MOVE_TEST_NO_ORDERS
    true;
#else
    false;
#endif

// Callers prepare state (megamap hover) only for a press that can start a gesture.
void TestPressGate() {
    reset();
    altHeld=true;assert(DrawnMove::WantsPress());
    altHeld=false;assert(!DrawnMove::WantsPress());
    altHeld=true;
}

void TestGestureLogLimit() {
    for (int i=0;i<64;++i) {
        reset();
        units[3].UnitID=0;units[3].UnitSelected |= UnitSelected_State;
        assert(event(WM_RBUTTONDOWN));
        event(WM_MOUSEMOVE,500,300);event(WM_RBUTTONUP,500,300);
        assert(!DrawnMove::OwnsInput() && capture==0);
    }
    const auto begins=std::count_if(logMessages.begin(),logMessages.end(),[](const std::string& s) {
        return s.find("[DrawnMove] begin")==0;
    });
    const auto quarantines=std::count_if(logMessages.begin(),logMessages.end(),[](const std::string& s) {
        return s.find("[DrawnMove] quarantined")==0;
    });
    assert(begins==32 && quarantines==(diagnosticNoOrders ? 0 : 32));
    // The log budget is per process and never resets.
}

// Ctrl cancels an Alt gesture, whichever of Ctrl and Shift arrives first.
void TestControlCancels() {
    for (int interface : {0,1}) for (bool mega : {false,true})
        for (bool queue : {false,true}) for (bool system : {false,true})
        for (bool controlFirst : {false,true}) {
#if !USEMEGAMAP
        if (mega) continue;
#endif
        const UINT down=interface==0 ? WM_LBUTTONDOWN : WM_RBUTTONDOWN;
        const UINT up=interface==0 ? WM_LBUTTONUP : WM_RBUTTONUP;
        const UINT keyDown=system ? WM_SYSKEYDOWN : WM_KEYDOWN;
        const UINT keyUp=system ? WM_SYSKEYUP : WM_KEYUP;
        const UINT first=controlFirst ? VK_CONTROL : VK_SHIFT;
        const UINT second=controlFirst ? VK_SHIFT : VK_CONTROL;
        const unsigned keys=queue ? MK_SHIFT : 0;
        const unsigned held=interface==0 ? MK_LBUTTON : MK_RBUTTON;
        reset(interface);megaController.visible=mega;
        assert(event(down,300,200,keys,true,mega));
        event(WM_MOUSEMOVE,400,200,keys|held);
        assert(!event(keyDown,400,200,first));
        assert(!event(keyDown,400,200,second));
        assert(DrawnMove::OwnsInput());
        assert(!event(keyUp,400,200,first));
        assert(!event(keyUp,400,200,second));
        // Each chord key passes on its own, repeats included.
        assert(!event(keyDown,400,200,first));
        assert(!event(keyDown,400,200,second));
        assert(!event(keyDown,400,200,second));
        event(WM_MOUSEMOVE,500,200,keys|held);
        assert(event(up,500,200,keys));
        assert(orders.empty()); // Ctrl cancels the gesture.
        assert(!DrawnMove::OwnsInput() && capture==0);
        assert(!event(up,500,200,keys));
        selected();
        // Space and A cancel, and still reach TA.
        for (unsigned other : {VK_SPACE, unsigned('A')}) {
            reset(interface);megaController.visible=mega;
            assert(event(down,300,200,keys,true,mega));
            assert(!event(keyDown,400,200,other));
            event(WM_MOUSEMOVE,500,200,keys|held);
            assert(event(up,500,200,keys));
            assert(orders.empty() && !DrawnMove::OwnsInput() && capture==0);
            selected();
        }
    }
}

void TestRapidDoubleClickGestures() {
    for (int interface : {0,1}) for (bool mega : {false,true}) for (bool queue : {false,true}) {
#if !USEMEGAMAP
        if (mega) continue;
#endif
        const UINT down=interface==0 ? WM_LBUTTONDOWN : WM_RBUTTONDOWN;
        const UINT dbl=interface==0 ? WM_LBUTTONDBLCLK : WM_RBUTTONDBLCLK;
        const UINT up=interface==0 ? WM_LBUTTONUP : WM_RBUTTONUP;
        const UINT otherDbl=interface==0 ? WM_RBUTTONDBLCLK : WM_LBUTTONDBLCLK;
        const UINT otherUp=interface==0 ? WM_RBUTTONUP : WM_LBUTTONUP;
        const unsigned keys=queue ? MK_SHIFT : 0;
        reset(interface);megaController.visible=mega;altHeld=false;
        assert(!event(dbl,300,200,keys,true,mega));
        assert(orders.empty() && !DrawnMove::OwnsInput()); // Native type selection keeps plain double-click.

        reset(interface);megaController.visible=mega;
        assert(event(down,300,200,keys,true,mega));
        assert(event(up,300,200,keys));
        assert(orders.size()==(diagnosticNoOrders ? 0 : 1));
        orders.clear();
        assert(event(dbl,300,200,keys,true,mega));
        assert(orders.empty() && DrawnMove::OwnsInput());
        event(WM_MOUSEMOVE,500,200,keys);assert(event(up,500,200,keys));
        assert(orders.size()==(diagnosticNoOrders ? 0 : 3));
        for (const auto& order:orders) assert(order.shift==queue && order.selected.size()==1);
        assert(!DrawnMove::OwnsInput() && capture==0);selected();
        assert(!event(up,500,200,keys) && orders.size()==(diagnosticNoOrders ? 0 : 3));

        reset(interface);megaController.visible=mega;
        assert(event(dbl,300,200,keys,true,mega));
        assert(event(up,300,200,keys));
        assert(orders.size()==(diagnosticNoOrders ? 0 : 1));
        if (!orders.empty()) assert(orders.front().selected.size()==3);

        // A second press while captured cancels: no duplicate, no native selection.
        reset(interface);megaController.visible=mega;
        assert(event(down,300,200,keys,true,mega));
        assert(event(dbl,300,200,keys,true,mega));
        assert(event(up,500,200,keys));
        assert(orders.empty() && !DrawnMove::OwnsInput());
        for (bool otherFirst : {false,true}) {
            reset(interface);megaController.visible=mega;
            assert(event(down,300,200,keys,true,mega));
            assert(event(otherDbl,300,200,keys,true,mega));
            assert(event(otherFirst ? otherUp : up,500,200,keys));
            assert(event(otherFirst ? up : otherUp,500,200,keys));
            assert(orders.empty() && !DrawnMove::OwnsInput());
        }

        // A release lost with focus or capture recovers on the next press.
        reset(interface);megaController.visible=mega;
        assert(event(down,300,200,keys,true,mega));event(WM_KILLFOCUS);
        assert(event(dbl,300,200,keys,true,mega));event(up,500,200,keys);
        assert(orders.size()==(diagnosticNoOrders ? 0 : 3) && !DrawnMove::OwnsInput());

        reset(interface);megaController.visible=mega;world.MouseOverUnit=1;
        assert(!event(dbl,300,200,keys,true,mega));
        assert(orders.empty() && !DrawnMove::OwnsInput());
        reset(interface);megaController.visible=mega;world.PrepareOrder_Type=ordertype::MOVE;
        assert(!event(WM_RBUTTONDBLCLK,300,200,keys,true,mega));
        assert(event(WM_LBUTTONDBLCLK,300,200,keys,true,mega));
        event(WM_LBUTTONUP,500,200,keys);
        assert(orders.size()==(diagnosticNoOrders ? 0 : 3));
    }
}

// Regression: the right-button interface shows the arrow (0x13) over empty
// ground; Alt+right drag must still start a formation.
void TestRightInterfaceBattlefield() {
    for (bool queue : {false,true}) for (int cursor : {cursornormal,cursormove}) {
        const unsigned keys=queue ? MK_SHIFT : 0;
        reset(1);world.CurrentCursora_Index=cursor;
        assert(event(WM_RBUTTONDOWN,300,300,keys));
        assert(DrawnMove::OwnsInput() && capture!=0);
        event(WM_MOUSEMOVE,400,300,keys);event(WM_MOUSEMOVE,500,300,keys);
        assert(event(WM_RBUTTONUP,500,300,keys));
        assert(!DrawnMove::OwnsInput() && capture==0);
        assert(orders.size()==(diagnosticNoOrders ? 0 : 3));
        for (const auto& order:orders) assert(order.shift==queue && order.selected.size()==1);
        selected();
        // A short Alt+right click stays one group move.
        reset(1);world.CurrentCursora_Index=cursor;
        assert(event(WM_RBUTTONDOWN,300,300,keys));assert(event(WM_RBUTTONUP,301,300,keys));
        assert(orders.size()==(diagnosticNoOrders ? 0 : 1));
        if (!orders.empty()) assert(orders[0].selected.size()==3);
    }
    // The left button still selects, with or without Alt.
    reset(1);world.CurrentCursora_Index=cursornormal;
    assert(!event(WM_LBUTTONDOWN,300,300));assert(!DrawnMove::OwnsInput());
    // Contextual targets keep their native right-click order.
    for (int cursor : {1 /*attack*/, 5 /*guard*/, 15 /*select own*/, 17 /*enemy*/}) {
        reset(1);world.CurrentCursora_Index=cursor;
        assert(!event(WM_RBUTTONDOWN,300,300));assert(!DrawnMove::OwnsInput());
    }
    reset(1);world.CurrentCursora_Index=cursornormal;world.MouseOverUnit=2;
    assert(!event(WM_RBUTTONDOWN,300,300));
    // Prepared Move: left click, move cursor only.
    reset(1);world.PrepareOrder_Type=ordertype::MOVE;world.CurrentCursora_Index=cursornormal;
    assert(!event(WM_LBUTTONDOWN,300,300));assert(!event(WM_RBUTTONDOWN,300,300));
    world.CurrentCursora_Index=cursormove;
    assert(event(WM_LBUTTONDOWN,300,300));event(WM_LBUTTONUP,500,300);
    assert(orders.size()==(diagnosticNoOrders ? 0 : 3));
    // The left-button interface is unchanged: left button, move cursor only.
    reset(0);world.CurrentCursora_Index=cursormove;
    assert(!event(WM_RBUTTONDOWN,300,300));
    assert(event(WM_LBUTTONDOWN,300,300));event(WM_LBUTTONUP,500,300);
    assert(orders.size()==(diagnosticNoOrders ? 0 : 3));
}

// Nearest slots fill first, paths don't cross, shortest trips order first.
void TestOrderedFill() {
    if (diagnosticNoOrders) return;
    for (int interface : {0,1}) {
        reset(interface);world.CurrentCursora_Index=cursormove;
        // Units at x 100/150/200 (y 100), stroke (172,268)-(372,268):
        // 100->172, 150->272, 200->372.
        const UINT down=interface==0 ? WM_LBUTTONDOWN : WM_RBUTTONDOWN;
        const UINT up=interface==0 ? WM_LBUTTONUP : WM_RBUTTONUP;
        for (bool reversed : {false,true}) {
            reset(interface);
            const int from=reversed ? 500 : 300, to=reversed ? 300 : 500;
            assert(event(down,from,300));
            for (int x=from; x!=to; x+=(to>from ? 20 : -20)) event(WM_MOUSEMOVE,x,300);
            event(up,to,300);
            assert(orders.size()==3);
            const unsigned expected[3]={172,272,372};
            for (std::size_t k=0;k<3;++k) {
                assert(orders[k].selected.size()==1);
                const int unit=orders[k].selected[0];
                assert(orders[k].x==expected[unit] && orders[k].y==268);
                // Shortest trip first: unit 0, then 1, then 2.
                assert(unit==int(k));
            }
            selected();
        }
    }
    // Column march: the front unit takes, and is ordered to, the nearest slot first.
    reset(1);
    for (int i=0;i<3;++i) { units[i].XPos=100; units[i].YPos=static_cast<unsigned short>(300+i*40); }
    // Front = unit 0 (y 300); stroke at x 172 from y 268 to 68.
    assert(event(WM_RBUTTONDOWN,300,300));
    for (int y=300;y>100;y-=20) event(WM_MOUSEMOVE,300,y);
    event(WM_RBUTTONUP,300,100);
    assert(orders.size()==3);
    for (const auto& order:orders) {
        const int unit=order.selected[0];
        const unsigned expectedY[3]={268,168,68};
        assert(order.x==172 && order.y==expectedY[unit]);
    }
    assert(orders[0].selected[0]==0 && orders[0].y==268); // nearest position ordered first
}
// Regression: every unit that can move takes part, whatever its standing move
// order (commanders ship Hold Position).
void TestEligibility() {
    reset(1);
    defs[0].UnitTypeMask_0=0; defs[1].UnitTypeMask_0=2; defs[2].UnitTypeMask_0=1;
    assert(event(WM_RBUTTONDOWN,300,300));event(WM_MOUSEMOVE,500,300);assert(event(WM_RBUTTONUP,500,300));
    assert(orders.size()==(diagnosticNoOrders ? 0 : 3));
    // A unit that can't move never takes part.
    reset(1);
    defs[2].UnitTypeMask_1=0; defs[2].UnitTypeMask_0=1;
    assert(event(WM_RBUTTONDOWN,300,300));event(WM_MOUSEMOVE,500,300);assert(event(WM_RBUTTONUP,500,300));
    assert(orders.size()==(diagnosticNoOrders ? 0 : 2));
    for (const auto& order:orders) assert(order.selected.size()==1 && order.selected[0]!=2);
    selected();
}
// Regression: over water, orders and preview use the sea surface, not the seabed.
void TestWaterAndHillHeight() {
    reset(1);
    world.SeaLevel=75;
    // Ramp along x: seabed 11 up to x 172, then +1 per unit through the sea
    // surface (x 236) to 211 at x 372.
    terrainHeight=[](int x,int) { return x<172 ? 11 : x>372 ? 211 : x-161; };
    assert(event(WM_RBUTTONDOWN,300,300));
    for (int x=320;x<=500;x+=20) event(WM_MOUSEMOVE,x,300);
    FakeSurface surface;DrawnMove::Draw(&surface);
    // Squares sit on both ends (water, hill) and stay on the stroke's row.
    for (int sx : {300,500}) for (int edge : {297,303})
        assert((surface.pixels[edge*1024+sx]==234) == bool(DRAWN_MOVE_TEST_PREVIEW));
    for (int y=0;y<768;++y) for (int x=0;x<1024;++x)
        if (surface.pixels[y*1024+x]==234) assert(y>=295 && y<=305);
    assert(event(WM_RBUTTONUP,500,300));
    assert(orders.size()==(diagnosticNoOrders ? 0 : 3));
    for (const auto& order:orders) {
        const int terrain=terrainHeight(order.x,order.y);
        assert(order.z==unsigned(terrain<75 ? 75 : terrain));   // never below the sea
        const int row=int(order.y)-int(order.z)/2;
        assert(row>=266 && row<=270);
    }
    selected();
    if (diagnosticNoOrders) return;
    // A short click follows the same height rule.
    reset(1);world.SeaLevel=75;terrainHeight=[](int,int) { return 11; };
    assert(event(WM_RBUTTONDOWN,300,300));assert(event(WM_RBUTTONUP,300,300));
    assert(orders.size()==1 && orders[0].z==75);
}
// Regression: an Esc that cancels a drag must not send its WM_CHAR to TA,
// which would clear the selection. Only that character is swallowed.
void TestEscapeCancel() {
    for (int interface : {0,1}) for (bool mega : {false,true}) {
#if !USEMEGAMAP
        if (mega) continue;
#endif
        const UINT down=interface==0 ? WM_LBUTTONDOWN : WM_RBUTTONDOWN;
        const UINT up=interface==0 ? WM_LBUTTONUP : WM_RBUTTONUP;
        reset(interface);megaController.visible=mega;world.CurrentCursora_Index=cursormove;
        assert(DrawnMove::Message(reinterpret_cast<HWND>(1),down,0,xy(300,200),true,mega));
        event(WM_MOUSEMOVE,500,200);
        assert(!event(WM_CHAR,500,200,'a'));               // other characters pass
        assert(!event(WM_KEYDOWN,500,200,VK_ESCAPE));      // the key-down stays native
        assert(!event(WM_CHAR,500,200,'a'));
        assert(event(WM_CHAR,500,200,VK_ESCAPE));          // TA never sees this one
        assert(!event(WM_CHAR,500,200,VK_ESCAPE));         // only one
        assert(event(up,500,200));
        assert(orders.empty() && !DrawnMove::OwnsInput());selected();
    }
    // Without a gesture Esc is TA's own (it deselects).
    reset(1);
    assert(!event(WM_KEYDOWN,300,300,VK_ESCAPE));
    assert(!event(WM_CHAR,300,300,VK_ESCAPE));
    // Other keys cancel too, but only Esc's character is awaited.
    reset(1);assert(event(WM_RBUTTONDOWN,300,300));
    event(WM_KEYDOWN,300,300,'Q');
    assert(!event(WM_CHAR,300,300,VK_ESCAPE));
    event(WM_RBUTTONUP,300,300);
    // The button released before the character arrives: still consumed.
    reset(1);assert(event(WM_RBUTTONDOWN,300,300));
    event(WM_KEYDOWN,300,300,VK_ESCAPE);assert(event(WM_RBUTTONUP,300,300));
    assert(event(WM_CHAR,300,300,VK_ESCAPE));
    // No character came (Alt+Esc): the next Esc isn't eaten.
    reset(1);assert(event(WM_RBUTTONDOWN,300,300));
    event(WM_KEYDOWN,300,300,VK_ESCAPE);event(WM_KEYUP,300,300,VK_ESCAPE);
    assert(!event(WM_CHAR,300,300,VK_ESCAPE));
    event(WM_RBUTTONUP,300,300);
    reset(1);assert(event(WM_RBUTTONDOWN,300,300));
    event(WM_KEYDOWN,300,300,VK_ESCAPE);event(WM_RBUTTONUP,300,300);
    altHeld=false;assert(!event(WM_RBUTTONDOWN,300,300));  // a new press forgets it
    assert(!event(WM_CHAR,300,300,VK_ESCAPE));
    altHeld=true;
    // Esc with Alt held (a system key) sends no WM_CHAR.
    reset(1);assert(event(WM_RBUTTONDOWN,300,300));
    event(WM_SYSKEYDOWN,300,300,VK_ESCAPE);
    assert(!event(WM_CHAR,300,300,VK_ESCAPE));
    event(WM_RBUTTONUP,300,300);
    assert(orders.empty());selected();
    reset(1);
}
// Regression: edge scrolling sends no mouse messages, yet the stroke must follow
// the cursor and the preview must match the orders.
void TestStrokeFollowsScroll() {
    reset(1);
    assert(event(WM_RBUTTONDOWN,300,300));
    for (int x=320;x<=500;x+=20) event(WM_MOUSEMOVE,x,300);
    FakeSurface still;DrawnMove::Draw(&still);
    FakeSurface again;DrawnMove::Draw(&again);
    assert(still.pixels==again.pixels);                  // a still camera adds nothing
    for (int step=1;step<=10;++step) {                   // the map scrolls 300 east
        world.EyeBallMapXPos=30*step;
        FakeSurface frame;DrawnMove::Draw(&frame);
    }
    FakeSurface surface;DrawnMove::Draw(&surface);
    // World 172..672: last square under the cursor, first one now off screen.
    assert((surface.pixels[297*1024+500]==234) == bool(DRAWN_MOVE_TEST_PREVIEW));
    assert((surface.pixels[297*1024+250]==234) == bool(DRAWN_MOVE_TEST_PREVIEW));
    assert(event(WM_RBUTTONUP,500,300));
    assert(orders.size()==(diagnosticNoOrders ? 0 : 3));
    if (!diagnosticNoOrders) {
        std::vector<unsigned> xs;
        for (const auto& order:orders) { xs.push_back(order.x); assert(order.y==268); }
        std::sort(xs.begin(),xs.end());
        assert(xs[0]==172 && xs[1]==422 && xs[2]==672);
    }
    selected();
    // Scroll there and back: the stroke follows.
    reset(1);assert(event(WM_RBUTTONDOWN,300,300));event(WM_MOUSEMOVE,500,300);
    world.EyeBallMapXPos=100;FakeSurface a;DrawnMove::Draw(&a);
    world.EyeBallMapXPos=0;FakeSurface b;DrawnMove::Draw(&b);
    event(WM_RBUTTONUP,500,300);
    if (!diagnosticNoOrders) {
        // 172 -> 372 -> 472 -> 372: 400 long, slots at 0 / 200 / 400 of it.
        std::vector<unsigned> xs;
        for (const auto& order:orders) xs.push_back(order.x);
        std::sort(xs.begin(),xs.end());
        assert(xs[0]==172 && xs[1]==372 && xs[2]==372);
    }
    // Vertical, there and back (one way would look the same without following).
    reset(1);assert(event(WM_RBUTTONDOWN,300,300));event(WM_MOUSEMOVE,500,300);
    world.EyeBallMapYPos=200;FakeSurface down;DrawnMove::Draw(&down);
    world.EyeBallMapYPos=0;FakeSurface up;DrawnMove::Draw(&up);
    event(WM_RBUTTONUP,500,300);
    if (!diagnosticNoOrders) {
        // 172 -> 372 east, 200 south, 200 back: 600 long, slots at 0 / 300 / 600.
        std::vector<std::pair<unsigned,unsigned>> at;
        for (const auto& order:orders) at.push_back({order.x,order.y});
        std::sort(at.begin(),at.end());
        assert(at[0].first==172 && at[0].second==268 && at[1].first==372 && at[1].second==268
            && at[2].first==372 && at[2].second==368);
    }
    // Before the press becomes a drag, scrolling adds nothing.
    reset(1);assert(event(WM_RBUTTONDOWN,300,300));
    world.EyeBallMapXPos=100;FakeSurface c;DrawnMove::Draw(&c);
    assert(std::count(c.pixels.begin(),c.pixels.end(),234)==0);
    assert(event(WM_RBUTTONUP,300,300));
    if (!diagnosticNoOrders) assert(orders.size()==1 && orders[0].x==172 && orders[0].y==268);
    // No ground under the cursor: nothing is added, and painting never cancels.
    reset(1);assert(event(WM_RBUTTONDOWN,300,300));event(WM_MOUSEMOVE,500,300);
    world.EyeBallMapXPos=3900;FakeSurface d;DrawnMove::Draw(&d);
    assert(DrawnMove::OwnsInput() && capture!=0);
    world.EyeBallMapXPos=0;
    assert(event(WM_RBUTTONUP,500,300));
    assert(orders.size()==(diagnosticNoOrders ? 0 : 3));
    // A mouse move records its own camera: painting right after it adds nothing.
    reset(1);assert(event(WM_RBUTTONDOWN,300,300));
    world.EyeBallMapXPos=50;event(WM_MOUSEMOVE,500,300);
    FakeSurface e;DrawnMove::Draw(&e);FakeSurface f;DrawnMove::Draw(&f);
    assert(e.pixels==f.pixels);
    event(WM_RBUTTONUP,500,300);
#if USEMEGAMAP
    // The megamap does not scroll: a battlefield camera change leaves it alone.
    reset(1);megaController.visible=true;world.CurrentCursora_Index=cursormove;
    assert(DrawnMove::Message(reinterpret_cast<HWND>(1),WM_RBUTTONDOWN,0,xy(300,200),true,true));
    event(WM_MOUSEMOVE,500,200);
    FakeSurface m0;DrawnMove::Draw(&m0);
    world.EyeBallMapXPos=600;FakeSurface m1;DrawnMove::Draw(&m1);
    assert(m0.pixels==m1.pixels);
    event(WM_RBUTTONUP,500,200);
#endif
    reset(1);
}
// The formation key is configurable (default Alt).
void TestFormationKey() {
    const unsigned Q='Q';
    // Another key: it starts gestures, Alt alone no longer does.
    reset(1);DrawnMove::SetKey(Q);
    assert(!event(WM_RBUTTONDOWN,300,300));             // Alt held, key Q not
    heldKeyCode=Q;assert(DrawnMove::WantsPress());
    assert(event(WM_RBUTTONDOWN,300,300));
    // Auto-repeat of the formation key does not cancel the gesture...
    assert(!event(WM_KEYDOWN,400,300,Q));
    event(WM_MOUSEMOVE,500,300);assert(event(WM_RBUTTONUP,500,300));
    assert(orders.size()==(diagnosticNoOrders ? 0 : 3));
    // ...but Alt is now an ordinary key and cancels it.
    reset(1);DrawnMove::SetKey(Q);heldKeyCode=Q;
    assert(event(WM_RBUTTONDOWN,300,300));
    assert(!event(WM_SYSKEYDOWN,400,300,VK_MENU));
    event(WM_MOUSEMOVE,500,300,MK_RBUTTON);event(WM_RBUTTONUP,500,300);
    assert(orders.empty() && !DrawnMove::OwnsInput());selected();
    // A left/right modifier: its key messages carry the generic code.
    reset(1);DrawnMove::SetKey(VK_LMENU);heldKeyCode=VK_LMENU;
    assert(event(WM_RBUTTONDOWN,300,300));
    assert(!event(WM_SYSKEYDOWN,400,300,VK_MENU));      // repeat: kept
    event(WM_MOUSEMOVE,500,300);event(WM_RBUTTONUP,500,300);
    assert(orders.size()==(diagnosticNoOrders ? 0 : 3));
    // No key: formations never start, native input is untouched.
    reset(1);DrawnMove::SetKey(0);
    for (int code : {int(VK_MENU),int(Q),0}) {
        heldKeyCode=code;
        assert(!DrawnMove::WantsPress());
        assert(!event(WM_RBUTTONDOWN,300,300));
        assert(!event(WM_RBUTTONUP,300,300));
    }
    assert(orders.empty() && !DrawnMove::OwnsInput());
    reset(1);
}
// Regression: TA's dispatcher takes the hovered unit as the order's target, and the
// hover follows the live cursor during a drag. A formation never has a target.
void TestReleaseOverUnit() {
    for (int interface : {0,1}) for (bool mega : {false,true}) for (bool queue : {false,true})
        for (bool prepared : {false,true}) for (bool drag : {false,true}) for (int hover : {1,3,4}) {
#if !USEMEGAMAP
        if (mega) continue;
#endif
        const bool left=interface==0 || prepared;
        const UINT down=left ? WM_LBUTTONDOWN : WM_RBUTTONDOWN, up=left ? WM_LBUTTONUP : WM_RBUTTONUP;
        const unsigned keys=queue ? MK_SHIFT : 0;
        const int endX=drag ? 500 : 301;
        reset(interface);megaController.visible=mega;
        if (prepared) world.PrepareOrder_Type=ordertype::MOVE;
        assert(event(down,300,200,keys,true,mega));
        if (drag) event(WM_MOUSEMOVE,endX,200,keys);
        world.MouseOverUnit=static_cast<unsigned short>(hover);   // selected, unselected, another player's
        assert(event(up,endX,200,keys));
        assert(world.MouseOverUnit==hover);
        if (diagnosticNoOrders) { assert(orders.empty());continue; }
        assert(orders.size()==(drag ? 3u : 1u));
        std::vector<int> ordered;
        for (const auto& order:orders) {
            assert(order.target==0 && order.shift==queue);
            ordered.insert(ordered.end(),order.selected.begin(),order.selected.end());
        }
        std::sort(ordered.begin(),ordered.end());
        assert((ordered==std::vector<int>{0,1,2}));
        selected();
        // Restored even when the dispatch stops early.
        reset(interface);megaController.visible=mega;
        if (prepared) world.PrepareOrder_Type=ordertype::MOVE;
        dispatchCallback=[](std::size_t) { world.Players[0].UnitsAry_End=units+2; };
        assert(event(down,300,200,keys,true,mega));
        if (drag) event(WM_MOUSEMOVE,endX,200,keys);
        world.MouseOverUnit=static_cast<unsigned short>(hover);
        assert(event(up,endX,200,keys));
        assert(orders.size()==1 && world.MouseOverUnit==hover);
    }
    reset(1);
}
// Regression: a button released outside the window sends no button-up, so a cancelled
// gesture ends at the first move without its button and the move reaches TA.
void TestLostRelease() {
    for (int interface : {0,1}) for (bool mega : {false,true}) for (UINT lost : {WM_KILLFOCUS,WM_CAPTURECHANGED,WM_CANCELMODE}) {
#if !USEMEGAMAP
        if (mega) continue;
#endif
        const UINT down=interface==0 ? WM_LBUTTONDOWN : WM_RBUTTONDOWN, up=interface==0 ? WM_LBUTTONUP : WM_RBUTTONUP;
        const unsigned held=interface==0 ? MK_LBUTTON : MK_RBUTTON, other=MK_LBUTTON|MK_RBUTTON|MK_SHIFT|MK_CONTROL;
        reset(interface);megaController.visible=mega;
        assert(event(down,300,200,0,true,mega));event(WM_MOUSEMOVE,400,200,held);
        event(lost);
        assert(event(WM_MOUSEMOVE,410,200,held) && DrawnMove::OwnsInput());   // still held
        assert(!event(WM_MOUSEMOVE,420,200,other & ~held));
        assert(!DrawnMove::OwnsInput() && capture==0);
        assert(!event(WM_MOUSEMOVE,430,200) && !event(up,430,200));
        assert(orders.empty());selected();
    }
    // The same for the other button, pressed during the gesture.
    reset(1);assert(event(WM_RBUTTONDOWN));assert(event(WM_LBUTTONDOWN));event(WM_KILLFOCUS);
    assert(event(WM_MOUSEMOVE,400,300,MK_LBUTTON|MK_RBUTTON));
    assert(!event(WM_MOUSEMOVE,410,300) && !DrawnMove::OwnsInput());
    assert(!event(WM_LBUTTONDOWN) && !event(WM_LBUTTONUP));
    // The gesture's own release first, the other button still held.
    reset(1);assert(event(WM_RBUTTONDOWN));assert(event(WM_LBUTTONDOWN));assert(event(WM_RBUTTONUP));
    event(WM_MOUSEMOVE,400,300,MK_LBUTTON);assert(DrawnMove::OwnsInput());
    assert(event(WM_LBUTTONUP) && !DrawnMove::OwnsInput());
    // A live drag does not depend on the button bit.
    reset(1);assert(event(WM_RBUTTONDOWN,300,300));event(WM_MOUSEMOVE,500,300);assert(event(WM_RBUTTONUP,500,300));
    assert(orders.size()==(diagnosticNoOrders ? 0 : 3));
    reset(1);
}
#endif

#if DRAWN_MOVE_FORMATIONS_ENABLE
// The engine's per-frame step (0x4992D8): with bit 0x20 set and Shift up, prepare STOP.
void EngineFrame(bool shiftHeld) {
    if ((world.BuildSpotState & 0x20) && !shiftHeld) {
        world.PrepareOrder_Type=ordertype::STOP;
        world.BuildSpotState &= ~0x20;
    }
}

// TA keeps a queued prepared order only while Shift is held, and queueing follows Shift
// at the release, as after its own map click (0x49908C).
void TestQueuedPreparedOrder() {
    for (bool mega : {false,true}) for (bool move : {false,true}) for (bool drag : {false,true})
    for (bool pressShift : {false,true}) for (bool releaseShift : {false,true}) {
#if !USEMEGAMAP
        if (mega) continue;
#endif
        reset(1);megaController.visible=mega;
        if (move) world.PrepareOrder_Type=ordertype::MOVE;
        const UINT down=move ? WM_LBUTTONDOWN : WM_RBUTTONDOWN, up=move ? WM_LBUTTONUP : WM_RBUTTONUP;
        const unsigned held=move ? MK_LBUTTON : MK_RBUTTON;
        const int y=mega ? 200 : 300;
        assert(event(down,300,y,pressShift ? MK_SHIFT : 0,true,mega));
        if (drag) event(WM_MOUSEMOVE,500,y,held|(pressShift ? MK_SHIFT : 0));
        assert(event(up,drag ? 500 : 300,y,releaseShift ? MK_SHIFT : 0));
        assert(!DrawnMove::OwnsInput() && capture==0);selected();
        if (diagnosticNoOrders) { assert(orders.empty());continue; }
        assert(orders.size()==(drag ? 3u : 1u));
        for (const auto& order:orders) assert(order.shift==releaseShift);
        const unsigned char kept=releaseShift && move ? ordertype::MOVE : ordertype::STOP;
        assert(world.PrepareOrder_Type==kept && (world.BuildSpotState & 0x20));
        EngineFrame(true);assert(world.PrepareOrder_Type==kept);
        EngineFrame(false);assert(world.PrepareOrder_Type==ordertype::STOP && !(world.BuildSpotState & 0x20));
    }
}

#endif
int main() {
#if !DRAWN_MOVE_FORMATIONS_ENABLE
    // Switch off: native input is untouched, even with Alt held.
    for (int interface : {0,1}) for (bool mega : {false,true}) for (bool alt : {false,true}) {
        reset(interface);megaController.visible=mega;altHeld=alt;
        UnitStruct snapshot[5];std::memcpy(snapshot,units,sizeof(snapshot));
        FakeSurface surface;
        DrawnMove::LogBuild();
        for (unsigned keys : {0u,MK_SHIFT,MK_CONTROL,MK_SHIFT|MK_CONTROL})
            for (UINT message : {WM_LBUTTONDOWN,WM_LBUTTONDBLCLK,WM_MOUSEMOVE,WM_LBUTTONUP,WM_RBUTTONDOWN,WM_RBUTTONDBLCLK,
                WM_RBUTTONUP,WM_MOUSEWHEEL,WM_KEYDOWN,WM_SYSKEYDOWN,WM_KEYUP,WM_SYSKEYUP,WM_KILLFOCUS,
                WM_CANCELMODE,WM_CAPTURECHANGED,WM_ACTIVATEAPP})
                for (bool start : {false,true})
                    assert(!event(message,300,200,keys,start,mega));
        DrawnMove::Draw(&surface);
        assert(!DrawnMove::WantsPress());
        assert(!DrawnMove::OwnsInput() && capture==0 && orders.empty() && !surface.locked);
        assert(logMessages.empty() && config.noOrdersReads==0);
        assert(std::memcmp(snapshot,units,sizeof(snapshot))==0);
        assert(world.PrepareOrder_Type==ordertype::STOP && world.BuildSpotState==0);
        assert(std::all_of(surface.pixels.begin(),surface.pixels.end(),[](unsigned char c){return c==0;}));
    }
    // No-op builds do not dereference engine/config pointers during teardown.
    TAmainStruct_PtrPtr=nullptr;MyConfig=nullptr;DataShare=nullptr;
    assert(!DrawnMove::OwnsInput());
    assert(!DrawnMove::Message(nullptr,WM_RBUTTONDOWN,MK_SHIFT,0,true,false));
    DrawnMove::Draw(nullptr);DrawnMove::LogBuild();
    std::cout << "Disabled drawn move controls leave native input and rendering untouched\n";
    return 0;
#else
    TestPressGate();
    TestGestureLogLimit();
    TestRapidDoubleClickGestures();
    TestControlCancels();
    TestRightInterfaceBattlefield();
    TestOrderedFill();
    TestFormationKey();
    TestEligibility();
    TestWaterAndHillHeight();
    TestEscapeCancel();
    TestStrokeFollowsScroll();
    TestReleaseOverUnit();
    TestLostRelease();
    TestQueuedPreparedOrder();
#if defined(_DEBUG) && DRAWN_MOVE_TEST_NO_ORDERS
    reset();assert(event(WM_RBUTTONDOWN));event(WM_MOUSEMOVE,500,300);event(WM_RBUTTONUP,500,300);
    assert(orders.empty());selected();assert(!DrawnMove::OwnsInput());
    assert(event(WM_RBUTTONDOWN));event(WM_RBUTTONUP);assert(orders.empty());
#if USEMEGAMAP
    reset();megaController.visible=true;
    assert(event(WM_RBUTTONDOWN,300,200,0,true,true));event(WM_MOUSEMOVE,500,200);event(WM_RBUTTONUP,500,200);
    assert(orders.empty());selected();assert(!DrawnMove::OwnsInput());
#endif
    std::cout << "Drawn move no-orders diagnostic tests passed\n";
    assert(config.noOrdersReads==1);
    return 0;
#endif
    // Without Alt, Shift and Ctrl+Shift input stays native.
    for (int interface : {0,1}) for (bool mega : {false,true}) {
#if !USEMEGAMAP
        if (mega) continue;
#endif
        for (unsigned keys : {0u, MK_SHIFT, MK_CONTROL, MK_SHIFT|MK_CONTROL}) {
            reset(interface);megaController.visible=mega;altHeld=false;
            const UINT down=interface == 0 ? WM_LBUTTONDOWN : WM_RBUTTONDOWN;
            const UINT up=interface == 0 ? WM_LBUTTONUP : WM_RBUTTONUP;
            assert(!event(down,300,200,keys,true,mega));
            assert(!event(WM_MOUSEMOVE,500,200,keys,true,mega));
            assert(!event(up,500,200,keys,true,mega));
            assert(!DrawnMove::OwnsInput());assert(orders.empty());selected();
            // Left-drag selection passes through in the right-button interface too.
            assert(!event(WM_LBUTTONDOWN,300,200,keys,true,mega));
            assert(!event(WM_MOUSEMOVE,500,200,keys,true,mega));
            assert(!event(WM_LBUTTONUP,500,200,keys,true,mega));
        }
    }
    // Alt replaces, Shift+Alt queues: both interfaces, both views, no MK_ALT bit.
    for (int interface : {0,1}) for (bool mega : {false,true}) for (bool queue : {false,true}) {
#if !USEMEGAMAP
        if (mega) continue;
#endif
        reset(interface);megaController.visible=mega;
        const UINT down=interface == 0 ? WM_LBUTTONDOWN : WM_RBUTTONDOWN;
        const UINT up=interface == 0 ? WM_LBUTTONUP : WM_RBUTTONUP;
        const unsigned keys=queue ? MK_SHIFT : 0;
        assert(event(down,300,200,keys,true,mega));
        event(WM_MOUSEMOVE,500,200,keys);event(up,500,200,keys);
        assert(orders.size()==3);
        for(const auto& order:orders) assert(order.shift==queue && order.selected.size()==1);
        selected();
    }
    // Alt repeats are harmless; Alt shortcuts cancel and still pass through.
    reset();assert(event(WM_RBUTTONDOWN));
    assert(!event(WM_SYSKEYDOWN,300,300,VK_MENU));
    event(WM_MOUSEMOVE,500,300);event(WM_RBUTTONUP,500,300);assert(orders.size()==3);
    reset();assert(event(WM_RBUTTONDOWN));
    assert(!event(WM_SYSKEYDOWN,300,300,0x73)); // Alt+F4
    event(WM_RBUTTONUP,500,300);assert(orders.empty());
    // Releasing Alt after the press must not lose the mouse-up.
    reset();assert(event(WM_RBUTTONDOWN));event(WM_MOUSEMOVE,500,300);
    altHeld=false;assert(event(WM_RBUTTONUP,500,300));
    assert(orders.size()==3 && !DrawnMove::OwnsInput());
    reset();
    assert(event(WM_RBUTTONDOWN));assert(orders.empty());
    assert(event(WM_RBUTTONUP));assert(orders.size()==1 && orders[0].selected.size()==3);selected();
    // A curve gives distinct targets; the building stays selected, other bits intact.
    reset();defs[2].bmcode=0;defs[2].UnitTypeMask_0=0;
    assert(event(WM_RBUTTONDOWN,300,300, MK_SHIFT));
    event(WM_MOUSEMOVE,400,300);event(WM_MOUSEMOVE,400,400);
    FakeSurface surface; DrawnMove::Draw(&surface);
    assert(!surface.locked);
    assert((std::count(surface.pixels.begin(),surface.pixels.end(),234)>0) == bool(DRAWN_MOVE_TEST_PREVIEW));
    event(WM_RBUTTONUP,400,400,MK_SHIFT);
    assert(orders.size()==2);assert(orders[0].selected.size()==1 && orders[1].selected.size()==1);
    assert(orders[0].selected[0] != orders[1].selected[0]);
    assert(orders[0].x!=orders[1].x || orders[0].y!=orders[1].y);
    for(auto& order:orders) assert(order.shift && order.selected[0]!=2);
    selected();assert(units[0].UnitSelected & 0x100);
    // A short click is one group order and skips stale selected free slots.
    reset();units[3].UnitID=0;units[3].UnitSelected |= UnitSelected_State;
    units[4].UnitSelected |= UnitSelected_State;
    dispatchCallback=[](std::size_t) { assert(units[4].UnitSelected & UnitSelected_State); };
    assert(event(WM_RBUTTONDOWN));event(WM_RBUTTONUP);
    assert(orders.size()==1 && (orders[0].selected==std::vector<int>{0,1,2}));
    selected();assert(units[4].UnitSelected & UnitSelected_State);
    // Free slots keep stale selection bits, and TA's dispatcher checks only 0x10:
    // quarantine them, and never reselect dead slots.
    for (bool freeSlot : {true,false}) {
        reset();units[3].UnitSelected |= UnitSelected_State;
        if (freeSlot) units[3].UnitID=0;
        else units[3].UnitSelected &= ~0x10000000u;
        assert(event(WM_RBUTTONDOWN));event(WM_MOUSEMOVE,500,300);event(WM_RBUTTONUP,500,300);
        assert(orders.size()==3);
        for (const auto& order:orders) assert(order.selected.size()==1 && order.selected[0]!=3);
        selected();
    }
    // The local block is inclusive; remote selections are never touched.
    reset();units[3].UnitSelected |= UnitSelected_State;
    units[4].UnitSelected |= UnitSelected_State;
    world.EndOfUnitsArray_p=units+3;
    dispatchCallback=[](std::size_t) { assert(units[4].UnitSelected & UnitSelected_State); };
    assert(event(WM_RBUTTONDOWN));event(WM_MOUSEMOVE,500,300);event(WM_RBUTTONUP,500,300);
    assert(orders.size()==4);
    for(const auto& order:orders) assert(order.selected.size()==1);
    for(int i=0;i<5;++i) assert(units[i].UnitSelected & UnitSelected_State);
    // A target freed mid-dispatch is skipped, not reselected; other bits survive.
    reset();dispatchCallback=[](std::size_t count) {
        if(count==1) { units[1].UnitID=0;units[1].UnitSelected &= ~0x10000000u;units[1].UnitSelected |= 0x200; }
    };
    assert(event(WM_RBUTTONDOWN));event(WM_MOUSEMOVE,500,300);event(WM_RBUTTONUP,500,300);
    assert(orders.size()==2);
    for(const auto& order:orders) assert(order.selected.size()==1 && order.selected[0]!=1);
    assert(!(units[1].UnitSelected & UnitSelected_State));assert(units[1].UnitSelected & 0x200);
    assert(units[0].UnitSelected & UnitSelected_State);assert(units[2].UnitSelected & UnitSelected_State);
    // A slot whose definition changed mid-dispatch isn't reselected.
    reset();dispatchCallback=[](std::size_t count) {
        if(count==1) units[0].UnitType=&defs[4];
    };
    assert(event(WM_RBUTTONDOWN));event(WM_MOUSEMOVE,500,300);event(WM_RBUTTONUP,500,300);
    assert(orders.size()==3);assert(!(units[0].UnitSelected & UnitSelected_State));
    assert(units[1].UnitSelected & UnitSelected_State);assert(units[2].UnitSelected & UnitSelected_State);
    // A release without a mouse move still honours the drag threshold.
    reset(0);assert(!event(WM_RBUTTONDOWN));assert(event(WM_LBUTTONDOWN));
    event(WM_LBUTTONUP,500,300);assert(orders.size()==3);selected();
    reset();world.PrepareOrder_Type=ordertype::MOVE;
    assert(!event(WM_RBUTTONDOWN));assert(event(WM_LBUTTONDOWN,300,300,MK_SHIFT));
    event(WM_LBUTTONUP,500,300,MK_SHIFT);assert(world.PrepareOrder_Type==ordertype::MOVE);
    reset();assert(!event(WM_LBUTTONDOWN));
    // Attack/guard, selection, replay and spectator input stay native.
    world.CurrentCursora_Index=1;assert(!event(WM_RBUTTONDOWN));
    world.CurrentCursora_Index=cursormove;world.MouseOverUnit=1;assert(!event(WM_RBUTTONDOWN));
    world.MouseOverUnit=0;share.PlayingDemo=true;assert(!event(WM_RBUTTONDOWN));share.PlayingDemo=false;
    info.PropertyMask=WATCH;assert(!event(WM_RBUTTONDOWN));info.PropertyMask=0;
    altHeld=false;assert(!event(WM_RBUTTONDOWN,300,300,MK_CONTROL));altHeld=true;
    assert(!event(WM_RBUTTONDOWN,300,300,0,false));
    for(UINT cancel : {WM_KILLFOCUS,WM_CANCELMODE,WM_CAPTURECHANGED,WM_KEYDOWN,WM_MOUSEWHEEL}) {
        reset();event(WM_RBUTTONDOWN);event(WM_MOUSEMOVE,500,300);
        event(cancel);event(WM_RBUTTONUP,500,300);assert(orders.empty());selected();
        assert(event(WM_RBUTTONDOWN));event(WM_RBUTTONUP);assert(orders.size()==1);
    }
    reset();event(WM_RBUTTONDOWN);event(WM_MOUSEMOVE,50,300);assert(event(WM_RBUTTONUP));assert(orders.empty());
    reset();event(WM_RBUTTONDOWN);units[1].UnitID=0;event(WM_RBUTTONUP,500,300);assert(orders.empty());
    reset();event(WM_RBUTTONDOWN);units[3].UnitSelected |= UnitSelected_State;event(WM_RBUTTONUP,500,300);assert(orders.empty());
    reset();event(WM_RBUTTONDOWN);event(WM_LBUTTONDOWN);event(WM_RBUTTONUP);assert(event(WM_LBUTTONUP));assert(orders.empty());
    reset();event(WM_RBUTTONDOWN);event(WM_KILLFOCUS);
    // Released outside the window: the next click recovers.
    assert(event(WM_RBUTTONDOWN));event(WM_RBUTTONUP);assert(orders.size()==1);
#if USEMEGAMAP
    reset();megaController.visible=true;world.CurrentCursora_Index=cursornormal;
    // The megamap accepts the arrow cursor (right interface); the battlefield hook
    // leaves megamap input to the megamap handler.
    assert(!event(WM_RBUTTONDOWN));
    assert(event(WM_RBUTTONDOWN,300,200,MK_SHIFT,true,true));
    assert(orders.empty());
    // Captured messages arrive without fromMegamap: the view at the press decides.
    event(WM_MOUSEMOVE,500,200);
    FakeSurface megaSurface;DrawnMove::Draw(&megaSurface);
    // First endpoint: (300,200), not normal-camera world coordinates.
    assert((megaSurface.pixels[197*1024+300]==234) == bool(DRAWN_MOVE_TEST_PREVIEW));
    for(int y=0;y<768;++y) for(int x=0;x<1024;++x)
        if(megaSurface.pixels[y*1024+x]==234)
            assert(x>=200 && x<800 && y>=100 && y<600);
    event(WM_RBUTTONUP,500,200,MK_SHIFT);
    assert(orders.size()==3);selected();
    std::vector<unsigned> xs;
    for(const auto& order:orders) { assert(order.shift && order.y==600 && order.selected.size()==1);xs.push_back(order.x); }
    std::sort(xs.begin(),xs.end());assert((xs==std::vector<unsigned>{400,800,1200}));
    assert(megaController.cursorX==500 && megaController.cursorY==200);
    // The left-button battlefield still needs the move cursor.
    reset(0);world.CurrentCursora_Index=cursornormal;assert(!event(WM_LBUTTONDOWN));
    // A megamap click remains a single group order in its coordinate space.
    reset();megaController.visible=true;
    assert(event(WM_RBUTTONDOWN,300,200,0,true,true));event(WM_RBUTTONUP,300,200);
    assert(orders.size()==1 && orders[0].selected.size()==3 && orders[0].x==400 && orders[0].y==600);
    // Prepared Move uses left-down, before the megamap's order-on-down fires.
    reset();megaController.visible=true;world.PrepareOrder_Type=ordertype::MOVE;
    assert(!event(WM_RBUTTONDOWN,300,200,0,true,true));
    assert(event(WM_LBUTTONDOWN,300,200,0,true,true));assert(orders.empty());
    event(WM_LBUTTONUP,500,200);assert(orders.size()==3);assert(world.PrepareOrder_Type==ordertype::STOP);
    reset(0);megaController.visible=true;
    assert(!event(WM_RBUTTONDOWN,300,200,0,true,true));
    assert(event(WM_LBUTTONDOWN,300,200,0,true,true));event(WM_LBUTTONUP,500,200);assert(orders.size()==3);
    // A view change cancels the stroke.
    reset();event(WM_RBUTTONDOWN);megaController.visible=true;event(WM_RBUTTONUP,500,300);assert(orders.empty());
    reset();megaController.visible=true;event(WM_RBUTTONDOWN,300,200,0,true,true);
    megaController.visible=false;event(WM_RBUTTONUP,500,200);assert(orders.empty());
    reset();megaController.visible=true;event(WM_RBUTTONDOWN,300,200,0,true,true);
    event(WM_MOUSEMOVE,180,200);event(WM_RBUTTONUP,500,200);assert(orders.empty());
    reset();megaController.visible=true;world.MouseOverUnit=1;
    assert(!event(WM_RBUTTONDOWN,300,200,0,true,true));
    world.MouseOverUnit=0;altHeld=false;assert(!event(WM_RBUTTONDOWN,300,200,MK_CONTROL,true,true));altHeld=true;
#endif
    assert(std::count_if(logMessages.begin(),logMessages.end(),[](const std::string& s) {
        return s.find("[DrawnMove] begin")==0;
    })==32);
    assert(logMessages.size()<=64);
#ifdef _DEBUG
    assert(config.noOrdersReads==1);
#else
    assert(config.noOrdersReads==0);
#endif
    std::cout << "Drawn move input tests passed (USEMEGAMAP=" << USEMEGAMAP << ")\n";
#endif
}
