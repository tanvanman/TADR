#pragma once
#include "OwnedDisplayApi.h"
int TDrawDisplayBefore(HDC,LONG,LONG,LONG,LONG,DWORD,BOOL);
void TDrawDisplayAfter(BOOL);
void TDrawDisplayCountSurface(void);
void TDrawDisplayCountPalette(void);
void TDrawDisplayCountStockDraw(void);
