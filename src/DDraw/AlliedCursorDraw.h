#pragma once

#include "AlliedCursors.h"

namespace AlliedCursorDraw
{
    enum class Pass { Battlefield, Megamap };
    // Passive sampling: does not capture input or change the native cursor.
    bool Sample(TAdynmemStruct* ta, _Position_Dword& position);
    // Reuse the matching map pass's existing indexed-color surface lock.
    void Draw(char* pixels, int width, int height, int pitch,
        const TAdynmemStruct& ta, const std::array<AlliedCursorView, 10>& views, Pass pass);
}
