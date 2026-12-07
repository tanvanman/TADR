// Benchmark cases, compiled after DrawnMove.cpp by drawn_move_bench.py.
#include <chrono>
#include <cstdio>

namespace bench
{
    using Clock = std::chrono::steady_clock;
    std::vector<UnitStruct> slots;
    std::vector<UnitDef> definitions;
    PlayerInfo info;
    LPARAM xy(int x,int y) { return (unsigned(y)&65535)<<16 | (unsigned(x)&65535); }
    bool event(UINT message,int x,int y,bool start=true) {
        return DrawnMove::Message(reinterpret_cast<HWND>(1),message,0,xy(x,y),start,false);
    }
    // slotCount local slots, selectedCount of them selected mobile units in a
    // 600x600 area; the rest are free.
    void Setup(std::size_t slotCount,std::size_t selectedCount) {
        event(WM_CANCELMODE,0,0,false); event(WM_RBUTTONUP,0,0,false);
        world=TAdynmemStruct(); share=Share(); orders.clear(); orders.reserve(4096);
        megaController.visible=false; altHeld=true; world.InterfaceType=1;
        world.CurrentCursora_Index=cursornormal;
        world.MapSizeX=world.MapSizeY=8192; world.FeatureMapSizeX=world.FeatureMapSizeY=520;
        slots.assign(slotCount,UnitStruct()); definitions.assign(1,UnitDef());
        world.Players[0].PlayerInfo=&info; info.PropertyMask=0;
        world.BeginUnitsArray_p=slots.data(); world.EndOfUnitsArray_p=slots.data()+slotCount-1;
        world.Players[0].Units=slots.data(); world.Players[0].UnitsAry_End=slots.data()+slotCount-1;
        std::mt19937 rng(7);
        std::uniform_int_distribution<int> pos(1000,1600);
        for (std::size_t i=0;i<slotCount;++i) {
            UnitStruct& u=slots[i];
            u.UnitType=&definitions[0]; u.Owner_PlayerPtr0=&world.Players[0];
            if (i<selectedCount) { u.XPos=static_cast<unsigned short>(pos(rng)); u.YPos=static_cast<unsigned short>(pos(rng)); }
            else { u.UnitID=0; u.UnitSelected=0; }
        }
    }
    template<class F> double Micro(F f,int repeat) {
        const auto start=Clock::now();
        for (int i=0;i<repeat;++i) f(i);
        return std::chrono::duration<double,std::micro>(Clock::now()-start).count()/repeat;
    }
    void Run() {
        std::printf("== idle (no gesture): cost added to every window message ==\n");
        Setup(1500,24);
        volatile bool sink=false;
        const double owns=Micro([&](int){ sink=DrawnMove::OwnsInput(); },2000000);
        const double moveHook=Micro([&](int i){ sink=event(WM_MOUSEMOVE,300+(i&63),300,true); },2000000);
        const double moveNoStart=Micro([&](int i){ sink=event(WM_MOUSEMOVE,300+(i&63),300,false); },2000000);
        std::printf("  OwnsInput (every message, WinProc)          %8.3f us\n",owns);
        std::printf("  Message(mouse move, battlefield hook)       %8.3f us\n",moveHook);
        std::printf("  Message(mouse move, no start)               %8.3f us\n",moveNoStart);
        std::printf("== during a drag (per mouse move / per frame) ==\n");
        for (std::size_t slotCount : {1500u,5000u}) for (std::size_t selected : {24u,200u}) {
            Setup(slotCount,selected);
            event(WM_RBUTTONDOWN,300,300);
            const double move=Micro([&](int i){ event(WM_MOUSEMOVE,300+(i%400),300+((i/400)%2)*4,false); },20000);
            FakeSurface surface;
            const double draw=Micro([&](int){ DrawnMove::Draw(&surface); },2000);
            event(WM_CANCELMODE,0,0,false); event(WM_RBUTTONUP,0,0,false);
            std::printf("  slots=%4u selected=%4u  mouse move %8.2f us   Draw (frame) %8.2f us\n",
                unsigned(slotCount),unsigned(selected),move,draw);
        }
        std::printf("== release: assignment + per-unit orders (fake dispatcher) ==\n");
        for (std::size_t selected : {2u,24u,100u,250u,500u,1000u,1500u}) {
            const std::size_t slotCount=(std::max)(std::size_t(1500),selected);
            Setup(slotCount,selected);
            double total=0; const int repeat=selected>=500 ? 3 : 20;
            for (int r=0;r<repeat;++r) {
                orders.clear();
                event(WM_RBUTTONDOWN,200,200);
                for (int k=0;k<120;++k) event(WM_MOUSEMOVE,200+k*5,200+(k*k)%300,false);
                const auto start=Clock::now();
                event(WM_RBUTTONUP,800,400,false);
                total+=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
                assert(orders.size()==selected);
            }
            std::printf("  selected=%4u  release %9.3f ms\n",unsigned(selected),total/repeat);
        }
        std::printf("== geometry only: DrawnMoveGeometry::Assign ==\n");
        std::mt19937 rng(11);
        std::uniform_real_distribution<double> c(0,600);
        for (std::size_t n : {24u,100u,250u,500u,1000u,1500u}) {
            std::vector<DrawnMoveGeometry::Point> u,s;
            for (std::size_t i=0;i<n;++i) u.push_back({1000+c(rng),1000+c(rng)});
            s=DrawnMoveGeometry::Resample({{2000,1000},{2600,1300},{2400,1900}},n);
            const int repeat=n>=500 ? 3 : 20;
            const double ms=Micro([&](int){ volatile std::size_t x=DrawnMoveGeometry::Assign(u,s).size(); (void)x; },repeat)/1000;
            std::printf("  n=%4u  Assign %9.3f ms\n",unsigned(n),ms);
        }
        (void)sink;
    }
}

int main() {
    bench::Run();
    return 0;
}
