#pragma once
#include <cstdint>
#include <cstddef>
namespace NativeShadowPolicy
{
    enum Path { Engine, Body, BodyAndShadow, BodyAndSilhouette };
    inline bool FitsScratch(int width,int height,size_t capacity)
    {
        // Color/depth planes have equal capacity. Row RLE can expand to two
        // bytes per pixel plus its two-byte row length, so protect that plane too.
        return width>0 && height>0 && width<=8192 && height<=8192 && capacity<=16*1024*1024 && 2ull*(width+1)*height<=capacity;
    }
    // A cached construction shadow needs the engine's cutout from the solid
    // cached body BEFORE the displayed copy is recoloured to a nanoframe.
    // Mobile construction keeps the engine wireframe silhouette.
    inline Path ForConstruction(Path normal,bool constructing)
    {return constructing && (normal==BodyAndShadow || normal==BodyAndSilhouette)?Engine:normal;}
    // Retail 0x459200 shadow dispatch:
    // - Structures (unit&0x20000000, non-digger) cast cached slant shadows (0x45A790).
    // - Diggers (definition&0x40000000, including mods using CanHover+Digger to give
    //   hovercraft shadows on stock TotalA.exe) bypass the 0x00081000 exclusion in
    //   0x459200's depth-composite branch and run the engine's depth-clipped shadow.
    // - Other mobile units (render&8, not underwater/watercraft 0x00081000)
    //   cast blackened body silhouettes (0x45A470) shifted by (+5, groundY - unitY),
    //   clipped at the waterline by 0x4BA1B0 when below sea level with a depth plane.
    inline Path Select(uint16_t render,uint32_t definition,uint32_t unit,int altitude,int sea,unsigned fieldA6,bool opaque=true)
    {
        if(!(render&4) || (definition&0x02000000))return Body;
        if((unit&0x20000000) && !(definition&0x40000000))
            return fieldA6 || altitude>=sea?(opaque?BodyAndShadow:Engine):Body;
        if(!(render&8))return Body;
        if(definition&0x40000000)return Engine;
        if(definition&0x00081000)return Body;
        return opaque?BodyAndSilhouette:Engine;
    }
}
