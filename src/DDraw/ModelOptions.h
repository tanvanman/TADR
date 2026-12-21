#pragma once
#include "config.h"
#include <Windows.h>

// Shared local display preferences. Never changes simulation or model state.
namespace ModelOptions
{
    struct Settings
    {
        volatile LONG gpu = 1, smooth = 1, nano = 1;
#ifdef TADR_MODEL_TEST
        volatile LONG crisp = 0;
        volatile LONG aa = 4; // Existing pixel fixtures use 16-sample supersampling.
#else
        volatile LONG crisp = 1;
        volatile LONG aa = 2; // Four samples by default.
#endif
    };
    inline Settings& State(){static Settings settings;return settings;}
    inline bool GPU(){return InterlockedCompareExchange(&State().gpu,0,0)!=0;}
    inline bool Smooth(){return InterlockedCompareExchange(&State().smooth,0,0)!=0;}
#ifdef TADR_MODEL_TEST
    inline bool Crisp(){return InterlockedCompareExchange(&State().crisp,0,0)!=0;}
    inline void SetCrisp(bool value){InterlockedExchange(&State().crisp,value?1:0);}
#else
    inline bool Crisp(){return true;}
    inline void SetCrisp(bool){}
#endif
    inline bool Nano(){return InterlockedCompareExchange(&State().nano,0,0)!=0;}
    inline unsigned AA(){return static_cast<unsigned>(InterlockedCompareExchange(&State().aa,0,0));}
    inline unsigned Scale(){return 1u<<((AA()+1)/2);} // X: 1,2,2,4,4.
    inline unsigned ScaleY(){return 1u<<(AA()/2);} // Y: 1,1,2,2,4.
    inline unsigned Samples(){return 1u<<AA();} // Off,2x,4x,8x,16x.
    inline unsigned LegacyAA(unsigned value){return value<=2?value*2:2;}
    inline void SetGPU(bool value){InterlockedExchange(&State().gpu,value?1:0);}
    inline void SetSmooth(bool value){InterlockedExchange(&State().smooth,value?1:0);}
    inline void SetNano(bool value){InterlockedExchange(&State().nano,value?1:0);}
    inline void SetAA(unsigned value){InterlockedExchange(&State().aa,value<=4?value:2);}
}
