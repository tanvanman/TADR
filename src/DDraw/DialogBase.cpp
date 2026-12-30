#include <array>
#include <algorithm>
#include <climits>
#include "config.h"
#if HARDWARE_RENDERER_ENABLE
#include "HardwareFrameBridge.h"
#endif
#include "DialogBase.h"

#include "font.h"
#include "gaf.h"
#include "pcxread.h"
#include "tamem.h"
#include "tafunctions.h"
#include "Widgets/Widget.h"
#include "iddrawsurface.h"

#include <cstring>

#define ROW_HEIGHT 18

// PCX resource indices shared by all dialogs:
//   2  = panel background
//   3  = UC font
//   7  = LC font
//   8  = small UC font
//   9  = small LC font

DialogBase::DialogBase(bool vidMem, int width, int height, int rowHeight)
    : lpDialogSurf(nullptr)
    , posX(0)
    , posY(0)
    , m_visible(false)
    , VidMem(vidMem)
    , m_dialogWidth(width)
    , m_dialogHeight(height)
	, m_rowHeight(rowHeight)
    , lpBackground(nullptr)
    , lpUCFont(nullptr)
    , lpLCFont(nullptr)
    , lpSmallUCFont(nullptr)
    , lpSmallLCFont(nullptr)
    , lpCursor(nullptr)
    , CursorBackground(-1)
    , CursorPosX(-1)
    , CursorPosY(-1)
    , Move(false)
    , posXPrev(0)
    , posYPrev(0)
    , SurfaceMemory(nullptr)
    , lPitch(0)
    , SurfaceWidth(0)
    , SurfaceHeight(0)
{
    LPDIRECTDRAW taDD = (LPDIRECTDRAW)LocalShare->TADirectDraw;

    DDSURFACEDESC ddsd;
    DDRAW_INIT_STRUCT(ddsd);
    ddsd.dwFlags        = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT;
    ddsd.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_SYSTEMMEMORY;
    ddsd.dwWidth        = width;
    ddsd.dwHeight       = height;
    taDD->CreateSurface(&ddsd, &lpDialogSurf, NULL);

    lpBackground  = CreateSurfPCXResource(2, vidMem);
    lpUCFont      = CreateSurfPCXResource(3, vidMem);
    lpLCFont      = CreateSurfPCXResource(7, vidMem);
    lpSmallUCFont = CreateSurfPCXResource(8, vidMem);
    lpSmallLCFont = CreateSurfPCXResource(9, vidMem);

    PGAFSequence CursorSequence = (*TAmainStruct_PtrPtr)->cursor_ary[cursornormal];
    if (CursorSequence != NULL)
    {
        PGAFFrame GafFrame = CursorSequence->PtrFrameAry[0].PtrFrame;
        lpCursor = CreateSurfByGafFrame(taDD, GafFrame, vidMem);
        CursorBackground = GafFrame->Background;
    }
}

DialogBase::~DialogBase()
{
    if (lpDialogSurf)  { lpDialogSurf->Release();  lpDialogSurf  = nullptr; }
    if (lpBackground)  { lpBackground->Release();  lpBackground  = nullptr; }
    if (lpUCFont)      { lpUCFont->Release();      lpUCFont      = nullptr; }
    if (lpLCFont)      { lpLCFont->Release();      lpLCFont      = nullptr; }
    if (lpSmallUCFont) { lpSmallUCFont->Release(); lpSmallUCFont = nullptr; }
    if (lpSmallLCFont) { lpSmallLCFont->Release(); lpSmallLCFont = nullptr; }
    if (lpCursor)      { lpCursor->Release();      lpCursor      = nullptr; }
}

// -----------------------------------------------------------------------
// RenderDialog: clear the canvas and draw all widgets.
// Subclasses that need pre-render work override this, do their updates,
// then call DialogBase::RenderDialog().
// -----------------------------------------------------------------------
void DialogBase::RenderDialog()
{
    RenderBackground();
    for (auto& w : m_widgets)
        w->Draw(this);
}

// -----------------------------------------------------------------------
// RenderBackground: blit the panel PCX onto lpDialogSurf.
// -----------------------------------------------------------------------
void DialogBase::RenderBackground()
{
    if (lpDialogSurf->Blt(NULL, lpBackground, NULL, DDBLT_ASYNC, NULL) != DD_OK)
        lpDialogSurf->Blt(NULL, lpBackground, NULL, DDBLT_WAIT, NULL);
}

// -----------------------------------------------------------------------
// RestoreSharedSurfaces: restore lost surfaces and re-fill from PCX.
// -----------------------------------------------------------------------
void DialogBase::RestoreSharedSurfaces()
{
    lpDialogSurf->Restore();
    lpBackground->Restore();
    lpUCFont->Restore();
    lpLCFont->Restore();
    lpSmallUCFont->Restore();
    lpSmallLCFont->Restore();

    RestoreFromPCX(2, lpBackground);
    RestoreFromPCX(3, lpUCFont);
    RestoreFromPCX(7, lpLCFont);
    RestoreFromPCX(8, lpSmallUCFont);
    RestoreFromPCX(9, lpSmallLCFont);
}

// -----------------------------------------------------------------------
// RestoreAll: restore all surfaces after a device-lost event.
// Base restores shared surfaces + cursor.  Subclasses call this first,
// then restore their own button-skin surfaces and re-render.
// -----------------------------------------------------------------------
void DialogBase::RestoreAll()
{
    RestoreSharedSurfaces();
    RestoreCursor();
}

// -----------------------------------------------------------------------
// BlitDialog: render and blit the dialog to destSurf each frame.
// -----------------------------------------------------------------------
void DialogBase::BlitDialog(LPDIRECTDRAWSURFACE destSurf)
{
    if (!m_visible || !lpDialogSurf)
        return;

    if (lpDialogSurf->IsLost() != DD_OK)
        RestoreAll();

    if (!m_visible)
        return;

    RenderDialog();

    RECT src  = { 0, 0, m_dialogWidth, m_dialogHeight };
    RECT dest = { posX, posY, posX + m_dialogWidth, posY + m_dialogHeight };
    if (destSurf->Blt(&dest, lpDialogSurf, &src, DDBLT_ASYNC, NULL) != DD_OK)
        destSurf->Blt(&dest, lpDialogSurf, &src, DDBLT_WAIT, NULL);

    if (CursorPosX != -1 && CursorPosY != -1)
        BlitCursor(destSurf, CursorPosX, CursorPosY);
}

// -----------------------------------------------------------------------
// Message: route window messages for the dialog.
// Handles widget focus/routing, drag, cursor tracking, and standard
// consume-inside-dialog behaviour.
// -----------------------------------------------------------------------
bool DialogBase::Message(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    if (!m_visible)
        return false;

    int mx = (int)(short)LOWORD(lParam);
    int my = (int)(short)HIWORD(lParam);

    bool insideDialog = (mx >= posX && mx < posX + m_dialogWidth &&
                         my >= posY && my < posY + m_dialogHeight);

    // Update widget focus on mouse-down.
    if (msg == WM_LBUTTONDOWN)
    {
        int x = mx - posX;
        int y = my - posY;
        for (auto& w : m_widgets)
        {
            bool isInside = !w->m_hidden && !w->m_disabled && w->IsInside(x, y);
            if (isInside != w->m_focused)
            {
                w->m_focused = isInside;
                w->Draw(this);
            }
        }
    }

    // Route to widgets first.
    // Take a snapshot so that a widget callback that rebuilds m_widgets
    // (e.g. a YES/NO vote button calling Refresh() -> RebuildRows() ->
    // m_widgets.clear()) does not invalidate the iterator or destroy the
    // widget we are about to call Draw() on after Message() returns.
    {
        std::vector<std::shared_ptr<Widget>> snapshot = m_widgets;
        for (auto& w : snapshot)
        {
            if (w->Message(this, hWnd, msg, wParam, lParam))
            {
                w->Draw(this);
                return true;
            }
        }
    }

    switch (msg)
    {
    case WM_LBUTTONDBLCLK:
        return insideDialog;

    case WM_LBUTTONDOWN:
        if (insideDialog)
        {
            Move     = true;
            posXPrev = mx;
            posYPrev = my;
            return true;
        }
        break;

    case WM_LBUTTONUP:
        if (Move) { Move = false; return insideDialog; }
        break;

    case WM_MOUSEMOVE:
        if (mx >= posX - 10 && mx < posX + m_dialogWidth &&
            my >= posY - 20 && my < posY + m_dialogHeight)
        {
            CursorPosX = mx;
            CursorPosY = my;
            OnMouseInsideDialog(mx, my);
        }
        else
        {
            CursorPosX = -1;
            CursorPosY = -1;
        }
        if (Move)
        {
            posX    += mx - posXPrev;
            posY    += my - posYPrev;
            OnDragMoved();
            posXPrev = mx;
            posYPrev = my;
            return true;
        }
        posXPrev = mx;
        posYPrev = my;
        return insideDialog;
    }

    return false;
}

// -----------------------------------------------------------------------
// BlitCursor: blit lpCursor to destSurf at (x, y) with colour-key.
// -----------------------------------------------------------------------
void DialogBase::BlitCursor(LPDIRECTDRAWSURFACE destSurf, int x, int y)
{
    if (lpCursor == NULL || lpCursor->IsLost() != DD_OK)
        RestoreCursor();
    if (lpCursor == NULL)
        return;
#if HARDWARE_RENDERER_ENABLE
    HardwareFrameBridge::NoteDialogCursor();
#endif

    DDSURFACEDESC ddsc;
    DDRAW_INIT_STRUCT(ddsc);
    DDBLTFX ddbltfx;
    DDRAW_INIT_STRUCT(ddbltfx);

    lpCursor->GetSurfaceDesc(&ddsc);
    ddbltfx.ddckSrcColorkey.dwColorSpaceLowValue  = CursorBackground & 0xffff;
    ddbltfx.ddckSrcColorkey.dwColorSpaceHighValue = ddbltfx.ddckSrcColorkey.dwColorSpaceLowValue;

    RECT Dest = { x, y, (LONG)(x + ddsc.dwWidth), (LONG)(y + ddsc.dwHeight) };
    RECT Src  = { 0, 0, (LONG)ddsc.dwWidth,        (LONG)ddsc.dwHeight       };

    if (destSurf->Blt(&Dest, lpCursor, &Src, DDBLT_ASYNC | DDBLT_KEYSRCOVERRIDE, &ddbltfx) != DD_OK)
        destSurf->Blt(&Dest, lpCursor, &Src, DDBLT_WAIT  | DDBLT_KEYSRCOVERRIDE, &ddbltfx);
}

// -----------------------------------------------------------------------
// RestoreCursor: restore lpCursor from GAF (or PCX 4 as fallback).
// -----------------------------------------------------------------------
void DialogBase::RestoreCursor()
{
    if (lpCursor != NULL)
    {
        if (lpCursor->IsLost() != DD_OK)
            lpCursor->Restore();

        PGAFSequence CursorSequence = (*TAmainStruct_PtrPtr)->cursor_ary[cursornormal];
        if (CursorSequence != NULL)
        {
            PGAFFrame GafFrame = CursorSequence->PtrFrameAry[0].PtrFrame;

            DDSURFACEDESC ddsd;
            DDRAW_INIT_STRUCT(ddsd);
            lpCursor->Lock(NULL, &ddsd, DDLOCK_SURFACEMEMORYPTR | DDLOCK_WAIT, NULL);

            unsigned char* SurfPTR = (unsigned char*)ddsd.lpSurface;
            CursorBackground = GafFrame->Background;
            POINT Aspect = { ddsd.lPitch, (LONG)ddsd.dwHeight };
            memset(SurfPTR, CursorBackground, (size_t)ddsd.lPitch * ddsd.dwHeight);
            CopyGafToBits(SurfPTR, &Aspect, 0, 0, GafFrame);
            lpCursor->Unlock(NULL);
        }
        else
        {
            RestoreFromPCX(4, lpCursor);
        }
    }
    else
    {
        PGAFSequence CursorSequence = (*TAmainStruct_PtrPtr)->cursor_ary[cursornormal];
        if (CursorSequence != NULL)
        {
            PGAFFrame GafFrame = CursorSequence->PtrFrameAry[0].PtrFrame;
            lpCursor = CreateSurfByGafFrame((LPDIRECTDRAW)LocalShare->TADirectDraw, GafFrame, VidMem);
            CursorBackground = GafFrame->Background;
        }
    }
}

// -----------------------------------------------------------------------
// DrawText: blit proportional UC/LC font glyphs onto dest.
// -----------------------------------------------------------------------
void DialogBase::DrawText(LPDIRECTDRAWSURFACE dest, int x, int y, const char* text)
{
    RECT Dest;
    Dest.left  = x;
    Dest.top   = y;
    Dest.bottom = Dest.top + 14;
    RECT Source;
    Source.left   = 0;
    Source.top    = 0;
    Source.bottom = 14;
    DDBLTFX ddbltfx;
    DDRAW_INIT_STRUCT(ddbltfx);
    ddbltfx.ddckSrcColorkey.dwColorSpaceLowValue  = 102;
    ddbltfx.ddckSrcColorkey.dwColorSpaceHighValue = 102;

    for (size_t i = 0; i < strlen(text); i++)
    {
        if (text[i] < 91 && text[i] >= 33)
        {
            Dest.right   = Dest.left + FontOffsetUC[text[i] - 33][0];
            Source.left  = FontOffsetUC[text[i] - 33][1];
            Source.right = Source.left + FontOffsetUC[text[i] - 33][0];
            if (dest->Blt(&Dest, lpUCFont, &Source, DDBLT_ASYNC | DDBLT_KEYSRCOVERRIDE, &ddbltfx) != DD_OK)
                dest->Blt(&Dest, lpUCFont, &Source, DDBLT_WAIT | DDBLT_KEYSRCOVERRIDE, &ddbltfx);
            Dest.left += FontOffsetUC[text[i] - 33][0];
        }
        else if (text[i] < 123 && text[i] >= 97)
        {
            Dest.right   = Dest.left + FontOffsetLC[text[i] - 97][0];
            Source.left  = FontOffsetLC[text[i] - 97][1];
            Source.right = Source.left + FontOffsetLC[text[i] - 97][0];
            if (dest->Blt(&Dest, lpLCFont, &Source, DDBLT_ASYNC | DDBLT_KEYSRCOVERRIDE, &ddbltfx) != DD_OK)
                dest->Blt(&Dest, lpLCFont, &Source, DDBLT_WAIT | DDBLT_KEYSRCOVERRIDE, &ddbltfx);
            Dest.left += FontOffsetLC[text[i] - 97][0];
        }
        if (text[i] == ' ')
            Dest.left += 7;
    }
}

// -----------------------------------------------------------------------
// DrawSmallText: blit proportional small UC/LC font glyphs onto dest.
// -----------------------------------------------------------------------
void DialogBase::DrawSmallText(LPDIRECTDRAWSURFACE dest, int x, int y, const char* text)
{
    RECT Dest;
    Dest.left   = x;
    Dest.top    = y;
    Dest.bottom = Dest.top + 12;
    RECT Source;
    Source.left   = 0;
    Source.top    = 0;
    Source.bottom = 12;
    DDBLTFX ddbltfx;
    DDRAW_INIT_STRUCT(ddbltfx);
    ddbltfx.ddckSrcColorkey.dwColorSpaceLowValue  = 102;
    ddbltfx.ddckSrcColorkey.dwColorSpaceHighValue = 102;

    for (size_t i = 0; i < strlen(text); i++)
    {
        if (text[i] < 91 && text[i] >= 33)
        {
            Dest.right   = Dest.left + SmallFontOffsetUC[text[i] - 33][0];
            Source.left  = SmallFontOffsetUC[text[i] - 33][1];
            Source.right = Source.left + SmallFontOffsetUC[text[i] - 33][0];
            if (dest->Blt(&Dest, lpSmallUCFont, &Source, DDBLT_ASYNC | DDBLT_KEYSRCOVERRIDE, &ddbltfx) != DD_OK)
                dest->Blt(&Dest, lpSmallUCFont, &Source, DDBLT_WAIT | DDBLT_KEYSRCOVERRIDE, &ddbltfx);
            Dest.left += SmallFontOffsetUC[text[i] - 33][0];
        }
        else if (text[i] < 123 && text[i] >= 97)
        {
            Dest.right   = Dest.left + SmallFontOffsetLC[text[i] - 97][0];
            Source.left  = SmallFontOffsetLC[text[i] - 97][1];
            Source.right = Source.left + SmallFontOffsetLC[text[i] - 97][0];
            if (dest->Blt(&Dest, lpSmallLCFont, &Source, DDBLT_ASYNC | DDBLT_KEYSRCOVERRIDE, &ddbltfx) != DD_OK)
                dest->Blt(&Dest, lpSmallLCFont, &Source, DDBLT_WAIT | DDBLT_KEYSRCOVERRIDE, &ddbltfx);
            Dest.left += SmallFontOffsetLC[text[i] - 97][0];
        }
        if (text[i] == ' ')
            Dest.left += 6;
    }
}

// -----------------------------------------------------------------------
// DrawTexture: blit a region of texture onto lpDialogSurf.
// -----------------------------------------------------------------------
// Desaturate and dim only explicitly unavailable controls, using TA's palette.
void DialogBase::DimRect(int x, int y, int width, int height)
{
    extern PALETTEENTRY TAPalette[];
    static const std::array<unsigned char,256> ramp = []() {
        std::array<unsigned char,256> result = {};
        for (int i=0;i<256;++i)
        {
            int gray=(TAPalette[i].peRed*30+TAPalette[i].peGreen*59+TAPalette[i].peBlue*11)*55/10000;
            int best=0,score=INT_MAX;
            for(int j=0;j<256;++j)
            {
                int r=TAPalette[j].peRed-gray,g=TAPalette[j].peGreen-gray,b=TAPalette[j].peBlue-gray;
                int distance=r*r+g*g+b*b;
                if(distance<score){score=distance;best=j;}
            }
            result[i]=static_cast<unsigned char>(best);
        }
        return result;
    }();
    DDSURFACEDESC desc = {};desc.dwSize=sizeof(desc);
    if(lpDialogSurf->Lock(nullptr,&desc,DDLOCK_WAIT|DDLOCK_SURFACEMEMORYPTR,nullptr)!=DD_OK)return;
    for(int row=(std::max)(0,y);row<(std::min)(y+height,static_cast<int>(desc.dwHeight));++row)
        for(int col=(std::max)(0,x);col<(std::min)(x+width,static_cast<int>(desc.dwWidth));++col)
        {
            auto pixel=static_cast<unsigned char*>(desc.lpSurface)+row*desc.lPitch+col;*pixel=ramp[*pixel];
        }
    lpDialogSurf->Unlock(nullptr);
}

void DialogBase::DrawTexture(int x, int y, int width, int height,
                             LPDIRECTDRAWSURFACE texture, int texturePosX, int texturePosY, int colourKey)
{
    RECT Dest   = { x,           y,            x + width,          y + height          };
    RECT Source = { texturePosX, texturePosY,  texturePosX + width, texturePosY + height };
    DDBLTFX effects = {}; effects.dwSize = sizeof(effects);
    effects.ddckSrcColorkey.dwColorSpaceLowValue = effects.ddckSrcColorkey.dwColorSpaceHighValue = colourKey;
    DWORD flags = colourKey >= 0 ? DDBLT_KEYSRCOVERRIDE : 0;
    if (lpDialogSurf->Blt(&Dest, texture, &Source, DDBLT_ASYNC | flags, &effects) != DD_OK)
        lpDialogSurf->Blt(&Dest, texture, &Source, DDBLT_WAIT | flags, &effects);
}

// -----------------------------------------------------------------------
// DrawTextField: render a text string into a locked region of lpDialogSurf.
// -----------------------------------------------------------------------
int DialogBase::DrawTextField(int pX, int pY, int width, int height,
                              const std::string& text, char color)
{
    DDSURFACEDESC ddsd;
    DDRAW_INIT_STRUCT(ddsd);
    if (lpDialogSurf->Lock(NULL, &ddsd, DDLOCK_SURFACEMEMORYPTR | DDLOCK_WAIT, NULL) == DD_OK)
    {
        SurfaceMemory = ddsd.lpSurface;
        lPitch        = ddsd.lPitch;
        SurfaceWidth  = static_cast<int>(ddsd.dwWidth);
        SurfaceHeight = static_cast<int>(ddsd.dwHeight);

        const int boxBottom = pY + height;
        FillRect(pX, pY, pX + width, boxBottom, 0);
        pY += 7;

        int  CharsPerLine = (width - 4) / 8;
        char Line[100];
        const int maxLineChars = static_cast<int>(sizeof(Line)) - 2;
        if (CharsPerLine < 1)
            CharsPerLine = 1;
        else if (CharsPerLine > maxLineChars)
            CharsPerLine = maxLineChars;

        Line[0] = '\0';
        int  LineNum  = 0;
        int  LinePos  = 0;
        bool WasLineBreak = false;

        auto drawLineIfVisible = [&]()
        {
            const int lineY = pY + LineNum * 9;
            if (lineY >= 0 && lineY + 8 <= boxBottom)
                DrawTinyText(Line, pX + 2, lineY, color);
        };

        for (size_t i = 0; i < text.size(); i++)
        {
            if (LinePos > CharsPerLine)
            {
                drawLineIfVisible();
                LineNum++;
                LinePos  = 0;
                Line[0]  = ' ';
                Line[1]  = '\0';
                LinePos++;
                i--;
                WasLineBreak = true;
            }
            else if (text[i] != 13)
            {
                Line[LinePos]     = text[i];
                Line[LinePos + 1] = '\0';
                LinePos++;
                WasLineBreak = false;
            }
            else
            {
                drawLineIfVisible();
                if (!WasLineBreak)
                    LineNum++;
                LinePos  = 0;
                Line[0]  = '\0';
                WasLineBreak = false;
            }
        }
        drawLineIfVisible();
        SurfaceMemory = nullptr;
        lpDialogSurf->Unlock(NULL);
        return LineNum + (LinePos == CharsPerLine);
    }
    return 0;
}

// -----------------------------------------------------------------------
// DrawTinyText: 8×8 bitmap font, writes directly into SurfaceMemory.
// -----------------------------------------------------------------------
void DialogBase::DrawTinyText(const char* str, int posx, int posy, char color)
{
    if (!SurfaceMemory || !str)
        return;

    char* SurfMem = (char*)SurfaceMemory;
    const size_t len = strlen(str);
    for (size_t i = 0; i < len; i++)
    {
        const unsigned char ch = static_cast<unsigned char>(str[i]);
        for (int j = 0; j < 8; j++)
        {
            const int y = posy + j;
            if (y < 0 || y >= SurfaceHeight)
                continue;
            const unsigned char rowBits = static_cast<unsigned char>(ThinFont[ch * 8 + j]);
            for (int k = 0; k < 8; k++)
            {
                if (rowBits & (1u << k))
                {
                    const int x = posx + static_cast<int>(i) * 8 + (7 - k);
                    if (x >= 0 && x < SurfaceWidth)
                        SurfMem[x + y * lPitch] = color;
                }
            }
        }
    }
}

// -----------------------------------------------------------------------
// FillRect: fill a rectangle in SurfaceMemory with a colour byte.
// -----------------------------------------------------------------------
void DialogBase::FillRect(int x, int y, int x2, int y2, char color)
{
    if (!SurfaceMemory)
        return;

    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x2 > SurfaceWidth) x2 = SurfaceWidth;
    if (y2 > SurfaceHeight) y2 = SurfaceHeight;
    if (x >= x2 || y >= y2)
        return;

    char* SurfMem = (char*)SurfaceMemory;
    for (int i = y; i < y2; i++)
        memset(&SurfMem[x + i * lPitch], color, static_cast<size_t>(x2 - x));
}
