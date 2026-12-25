// Lifted from Impure's tagpu_gui_snap.c (github.com/Code-Herder/ta-impure-patch): the gadget tree, as tacli ui reads it.
#ifdef TADR_DEBUG_PIPE
/* tagpu_gui_snap.c — on-demand snapshot of the live GUI gadget tree (the read
   half of `tacli ui`, one of the tagpu_gui_* family, gui-renderer.md 4).
   Contract: inc/tagpu_ui.h. Offsets and evidence: research/notes/gui-gadgets.md. */

#include <windows.h>
#include <stdio.h>
#include "PipeJson.h"
#include "tamem.h"
#include "tafunctions.h"
#include "config.h"
#if LUA_WIDGETS_ENABLE
#include "FloatingHud.h"
#endif


/* The GUI's records are tamem.h's: GUIInfo, GUIMEMSTRUCT and the GUI*IDControl gadget records,
   whose offsets are held there by static_asserts. The font chain the listbox measures with has
   no type in the tree, so its offsets stay here. */
#define TA_GFXP     0x0051FBA4u   /* the draw context the GUI renders through */
#define GFX_FONTSET 0x14          /* -> font set                             */
#define FS_FONT     0x0C          /* -> the font the listbox measures with    */
#define FONT_COUNT  0x00          /* u16 glyph count                          */
#define FONT_GLYPHS 0x28          /* glyph[i] = *(void**)(font + i*8 + 0x28)  */
#define GLYPH_H     0x02          /* i16                                      */

#define L_ATTR_TEXT 0x10          /* listbox attribs bit: items are the itemtext blob   */
#define S_ATTR_HORZ 0x01          /* slider attribs bit: knob travels along x           */
#define S_ATTR_DEAF 0x10          /* slider attribs bit: ignore the mouse entirely      */

#define MAX_GADGETS 512
#define MAX_STACK   16
#define MAX_ITEMS   256           /* per listbox                              */
#define MAX_ITEMLEN 128
#define MAX_BLOB    0x8000        /* how far into the item blob we will walk  */

static void ulog(const char* s)
{
    PipeLog(s);
}

/* Committed, not guard/no-access. A wrong pointer must cost a log line, never
   the process — same rule as tagpu_peek. */
static BOOL readable(const void* p, size_t n)
{
    MEMORY_BASIC_INFORMATION mbi;
    const char* c = (const char*)p;

    if (!p)
        return FALSE;

    while (n)
    {
        size_t span;

        if (!VirtualQuery(c, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
            return FALSE;

        if (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD))
            return FALSE;

        span = (size_t)((const char*)mbi.BaseAddress + mbi.RegionSize - c);

        if (span >= n)
            return TRUE;

        n -= span;
        c += span;
    }

    return TRUE;
}

/* How many bytes from p are readable, up to max. The item blob has no length
   field — the engine walks it until it has counted `count` separators — so a
   corrupt pointer must be bounded by the mapping, not by trust. */
static size_t readable_span(const char* p, size_t max)
{
    MEMORY_BASIC_INFORMATION mbi;
    size_t have = 0;

    if (!p)
        return 0;

    while (have < max)
    {
        const char* c = p + have;
        size_t span;

        if (!VirtualQuery(c, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT)
            break;

        if (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD))
            break;

        span = (size_t)((const char*)mbi.BaseAddress + mbi.RegionSize - c);
        have += span;
    }

    return have > max ? max : have;
}

static const char* type_name(int id)
{
    switch (id)
    {
        case 0:  return "panel";
        case 1:  return "button";
        case 2:  return "listbox";
        case 3:  return "field";
        case 4:  return "slider";
        case 5:  return "label";
        case 6:  return "surface";
        case 7:  return "resource";   /* a font or GAF another gadget indexes */
        case 11: return "picture";
        case 12: return "button2";
        case 13: return "timer";
        default: return "unknown";
    }
}

/* TA strings are fixed-size, NUL-padded, and CP437-ish. Emit strict JSON: escape
   the two mandatory characters and \u-escape anything outside printable ASCII, so
   a stray high byte cannot produce invalid UTF-8 in the output file. */
static void jstr(JOUT* f, const char* src, size_t cap)
{
    size_t i;

    jc(f, '"');

    for (i = 0; i < cap && src[i]; i++)
    {
        unsigned char c = (unsigned char)src[i];

        if (c == '"' || c == '\\')
            jp(f, "\\%c", c);
        else if (c >= 0x20 && c < 0x7F)
            jc(f, (char)c);
        else
            jp(f, "\\u%04X", c);
    }

    jc(f, '"');
}

static void jfield_str(JOUT* f, const char* key, const char* src, size_t cap)
{
    jp(f, ",\"%s\":", key);
    jstr(f, src, cap);
}

/* The pitch of one listbox row, or 0 if it cannot be established.

   A row is not `height / count`: the engine lays rows out at a fixed pitch from
   the top, so selecting item k means clicking `rect.y + 2 + k*pitch`. The pitch
   is the gadget's own itemheight when it sets one — and across the whole stock
   .GUI corpus exactly one gadget does — otherwise the height of the glyph 'I'
   in the GUI font plus 3. That is what GUI_ListboxBuild computes at 0x4A1C0D,
   mirrored here rather than called: every step is a plain read. */
static int row_pitch(const GUI2IDControl* g)
{
    char* gfx;
    char* fontset;
    char* font;
    char* glyph;
    int   ih = g->itemheight;

    if (ih > 0)
        return ih;

    gfx = *(char**)TA_GFXP;

    if (!readable(gfx, GFX_FONTSET + 4))
        return 0;

    fontset = *(char**)(gfx + GFX_FONTSET);

    if (!readable(fontset, FS_FONT + 4))
        return 0;

    font = *(char**)(fontset + FS_FONT);

    if (!readable(font, FONT_GLYPHS + ('I' + 1) * 8))
        return 0;

    if ((unsigned short)*(short*)(font + FONT_COUNT) <= 'I')
        return 0;

    glyph = *(char**)(font + 'I' * 8 + FONT_GLYPHS);

    if (!readable(glyph, GLYPH_H + 2))
        return 0;

    return *(short*)(glyph + GLYPH_H) + 3;
}

/* Listbox items.

   TA keeps them as one flat char blob at +0xC2 whose entries are separated by
   '\0' or '\n' — that is exactly the rule the engine's own item locator
   (0x4B6AF0) walks — with the entry count in the i16 at +0xC0. The draw path
   only reads that blob when attribs bit 0x10 is set (0x4A1C5C); bits 0x20/0x80
   select the picture flavour instead, whose entries at +0xC6 are GAF frame
   headers holding no text at all. So "has items" is a property of attribs, not
   of the pointer, and the two cases must not be conflated: a picture list is
   reported as unknown, never as an empty text list.

   A leading "&G" marks a NON-SELECTABLE separator row. The engine strips the
   two characters before drawing (0x4A1E17) and refuses to leave the selection
   on such a row (0x4A39EA, 0x4A3BA3, 0x4A996A). Both halves matter to a caller,
   so the text is reported stripped — what is on screen — and the marker is
   reported separately. */
static const char* item_at(const char* blob, size_t avail, int k,
                           size_t* len, int* marked)
{
    size_t at = 0;
    int i;

    for (i = 0; ; i++)
    {
        const char* item = blob + at;
        size_t raw = 0;

        if (at >= avail)
            return NULL;

        while (at + raw < avail && item[raw] && item[raw] != '\n')
            raw++;

        if (i == k)
        {
            *marked = (raw >= 2 && item[0] == '&' && item[1] == 'G');
            *len = *marked ? raw - 2 : raw;

            if (*len > MAX_ITEMLEN)
                *len = MAX_ITEMLEN;

            return *marked ? item + 2 : item;
        }

        at += raw + 1;
    }
}

static int item_count(const GUI2IDControl* g, const char** blob, size_t* avail)
{
    int count = g->count;
    int attr  = g->attribs;

    if (!(attr & L_ATTR_TEXT) || count < 0)
        return -1;                       /* unknown: not a text list at all */

    if (count > MAX_ITEMS)
        count = MAX_ITEMS;

    *blob  = g->itemtext;
    *avail = count ? readable_span(*blob, MAX_BLOB) : 0;

    return (count && !*avail) ? -1 : count;
}

static void write_items(JOUT* out, const GUI2IDControl* g)
{
    const char* blob;
    size_t avail;
    int count = item_count(g, &blob, &avail);
    int k;

    if (count < 0)
    {
        jp(out, ",\"items\":null,\"separator\":null");
        return;
    }

    jp(out, ",\"items\":[");

    for (k = 0; k < count; k++)
    {
        size_t len = 0;
        int marked = 0;
        const char* item = item_at(blob, avail, k, &len, &marked);

        if (!item)
            break;

        if (k)
            jc(out, ',');

        jstr(out, item, len);
    }

    jp(out, "],\"separator\":[");

    for (k = 0; k < count; k++)
    {
        size_t len = 0;
        int marked = 0;

        if (!item_at(blob, avail, k, &len, &marked))
            break;

        jp(out, "%s%d", k ? "," : "", marked);
    }

    jc(out, ']');
}

/* Per-item flags, each byte as it is.

   GUIGADGET_SetListText takes a fifth argument — a u8 array, one byte per item,
   stored at +0xD6 with attribs bit 0x800 set (0x4A33A8). The restriction screen
   stores its own block there without that bit (0x44C899, 0x44C8B7), a byte per
   row, from the row's 0x62-byte record in the table at 0x5129B4. Its drawing
   path writes the rows it shows (top +0xBC plus the row, 0x44BF4C): bit 0 when
   the record holds 0 at +0x5E (0x44BF79), then bit 1 when it holds 0 at +0x5A
   (0x44BFB8). 0x44BFD0 writes rows from the top with bit 0 alone, set as well
   when 0x457A50 returns 0 (0x44C076). 0x44C220 stores the values it is given
   at +0x5E and +0x5A of every row whose unit matches, and sets both bits from
   them (0x44C2D0, 0x44C30A). A row none of them wrote holds what the allocator
   left there (MEASURED, OTA on Windows). No reader tests 0x800: a list of text
   reads the pointer when it is non-NULL and draws a row grey when its byte is
   exactly 1 (0x4A1DFF); a list of pictures reads it without a test and draws a
   row grey when bit 0 is set (0x4A21F4, 0x4A21FD). A grey row can be selected
   all the same: the list box reads the flags nowhere but in its drawing. */
static void write_itemflags(JOUT* out, const GUI2IDControl* g)
{
    const unsigned char* flags = g->itemflags;
    int count = g->count;
    int k;

    if (!flags || count <= 0 || !readable(flags, (size_t)count))
    {
        jp(out, ",\"itemflags\":null");
        return;
    }

    if (count > MAX_ITEMS)
        count = MAX_ITEMS;

    jp(out, ",\"itemflags\":[");

    for (k = 0; k < count; k++)
        jp(out, "%s%d", k ? "," : "", flags[k]);

    jc(out, ']');
}

void PipeGuiSnapshot(const PipeFrame* f, JOUT* out)
{
    TAdynmemStruct*      main_p;
    GUIInfo*             gi;
    GUIMEMSTRUCT*        top;
    GUIMEMSTRUCT*        level;
    GUI0IDControl*       ctrls;
    int    total, i, depth, px, py;


    main_p = *TAmainStruct_PtrPtr;

    if (!readable(main_p, offsetof(TAdynmemStruct, desktopGUI) + sizeof(GUIInfo)))
    {
        jp(out, "{\"ok\":false,\"error\":\"no game struct\"}");
        goto done;
    }

    gi  = &main_p->desktopGUI;
    top = gi->TheActive_GUIMEM;

    if (!readable(top, offsetof(GUIMEMSTRUCT, ControlsAry) + sizeof(top->ControlsAry)))
    {
        jp(out, "{\"ok\":false,\"error\":\"no active gui\"}");
        goto done;
    }

    ctrls = top->ControlsAry;

    if (!readable(ctrls, sizeof(GUI0IDControl)))
    {
        jp(out, "{\"ok\":false,\"error\":\"no controls array\"}");
        goto done;
    }

    total = ctrls->totalgadgets;

    if (total < 0)
        total = 0;

    if (total > MAX_GADGETS)
    {
        char b[96];
        _snprintf_s(b, sizeof b, _TRUNCATE, "ui: totalgadgets=%d clamped to %d", total, MAX_GADGETS);
        ulog(b);
        total = MAX_GADGETS;
    }

    jp(out, "{\"ok\":true,\"frame\":%u,\"surface\":[%d,%d]",
            f ? f->frame_counter : 0u,
            f ? f->game_width : 0,
            f ? f->game_height : 0);

    /* The letterboxed viewport in WINDOW pixels. `surface` above is the
       engine's logical screen and every gadget rect below is in it; this is
       where that screen is actually drawn, so the two together are what a
       harness needs to aim a DEVICE-space click at a gadget — which is the
       only kind of click that exercises the pointer unscale at all. */
    jp(out, ",\"viewport\":[%d,%d,%d,%d]",
            f ? f->vp_x : 0, f ? f->vp_y : 0,
            f ? f->vp_w : 0, f ? f->vp_h : 0);

    jp(out, ",\"gui\":");
    jstr(out, ctrls->name, sizeof ctrls->name);

    jfield_str(out, "enter", ctrls->crdefault,    sizeof ctrls->crdefault);
    jfield_str(out, "esc",   ctrls->escdefault,   sizeof ctrls->escdefault);
    jfield_str(out, "focus", ctrls->defaultfocus, sizeof ctrls->defaultfocus);

    jp(out, ",\"uichange\":%d", gi->UIChange_f);

    /* Inline main-block values, copied on its owning game thread at the flip.
       Indices are output data; neither is used to address the gadget array.
       edit_index is the gadget holding the GUI's input: the field being edited, or
       the gadget a mouse button is held on (tamem.h, GUIInfo::PressedGadgetIndex). */
    jp(out, ",\"edit_index\":%d,\"caret\":%d",
            gi->PressedGadgetIndex, gi->EditCaret);

    /* The panel record's own rect. Shell menus are full-screen panels at 0,0 so
       their gadget coords read as absolute; the in-game panel is not, and this is
       the candidate origin its gadgets are measured from. */
    jp(out, ",\"panel\":[%d,%d,%d,%d]",
            ctrls->xpos, ctrls->ypos, ctrls->width, ctrls->height);

    /* breadcrumb: the screens this one covers, top-down. Only the top GUI is
       interactive, so they are named but their gadgets are deliberately not
       listed — see gui-gadgets.md §1.3. */
    jp(out, ",\"under\":[");
    level = top->per_active;

    for (depth = 0; depth < MAX_STACK
            && readable(level, offsetof(GUIMEMSTRUCT, ControlsAry) + sizeof(level->ControlsAry)); depth++)
    {
        const GUI0IDControl* lc = level->ControlsAry;

        if (!readable(lc, sizeof(GUI0IDControl)))
            break;

        if (depth)
            jc(out, ',');

        jstr(out, lc->name, sizeof lc->name);
        level = level->per_active;
    }

    jp(out, "],\"gadgets\":[");

    /* Gadget coordinates are relative to the panel record's own origin. Shell
       menus are full-screen panels at (0,0) so the distinction is invisible
       there, but the in-game build panel sits at (0,128) — below the minimap —
       and its gadgets are measured from that corner. Reported rects and click
       points are therefore screen-space; "panel" above keeps the raw origin so
       nothing is lost. Measured live 2026-09-01: ARMSOLAR raw [0,27,64,64] +
       (0,128) lands on the solar icon in a `tacli shot`. */
    px = ctrls->xpos;
    py = ctrls->ypos;

    for (i = 1; i <= total; i++)
    {
        const GUI0IDControl* g = &ctrls[i];
        int   id, x, y, w, h;

        if (!readable(g, sizeof *g))
            break;

        id = (unsigned char)g->id;
        x  = px + g->xpos;
        y  = py + g->ypos;
        w  = g->width;
        h  = g->height;

        if (i > 1)
            jc(out, ',');

        jp(out, "{\"i\":%d,\"id\":%d,\"type\":\"%s\"", i, id, type_name(id));
        jp(out, ",\"name\":");
        jstr(out, g->name, sizeof g->name);
        jp(out, ",\"assoc\":%d", (unsigned char)g->assoc);
        jp(out, ",\"rect\":[%d,%d,%d,%d]", x, y, w, h);
        jp(out, ",\"click\":[%d,%d]", x + w / 2, y + h / 2);
#if LUA_WIDGETS_ENABLE
        POINT drawn = { x + w / 2, y + h / 2 };
        if (FloatingHud::Active() && FloatingHud::FrameToScreen(&drawn))
            jp(out, ",\"device\":[%ld,%ld]", drawn.x, drawn.y);
#endif
        jp(out, ",\"active\":%d", (unsigned char)g->active);
        jp(out, ",\"attribs\":%d", g->attribs);
        /* Always empty in practice: GUI_ParseCommonFields reads the TDF's help
           text into +0x33 and then memsets the field before re-copying it
           through the (usually absent) translation table — 0x4AD49B. The offset
           is right, the engine wipes the value. gui-gadgets.md §7. */
        jfield_str(out, "help", g->help, sizeof g->help);

        /* Past +0x33 the type structs are a union over the same bytes — +0xB6 is
           totalgadgets in a panel but text[128] in a button — so the record is taken
           as its type's struct only after switching on id. */
        if (id == 1 || id == 12)
        {
            const GUI1IDControl* b = (const GUI1IDControl*)g;

            jfield_str(out, "text", b->text, sizeof b->text);
            jp(out, ",\"stages\":%d",   (unsigned char)b->stages);
            jp(out, ",\"stage\":%d",    (unsigned char)b->status_curnt);
            jp(out, ",\"quickkey\":%d", b->quickkey);
            jp(out, ",\"grayed\":%d",   b->grayedout ? 1 : 0);
        }
        else if (id == 2)
        {
            const GUI2IDControl* l = (const GUI2IDControl*)g;

            jp(out, ",\"selected\":%d",   l->selected_i);
            jp(out, ",\"top\":%d",        l->top_i);
            jp(out, ",\"maxtop\":%d",     l->maxtop);
            jp(out, ",\"count\":%d",      l->count);
            jp(out, ",\"itemheight\":%d", l->itemheight);
            jp(out, ",\"rowpitch\":%d", row_pitch(l));
            write_items(out, l);
            write_itemflags(out, l);
        }
        else if (id == 3)
        {
            const GUI3_4IDControl* t = (const GUI3_4IDControl*)g;

            jfield_str(out, "text", t->text, sizeof t->text);
            jp(out, ",\"maxchars\":%d", t->maxchars);
        }
        else if (id == 5)
        {
            const GUI5IDControl* t = (const GUI5IDControl*)g;

            jfield_str(out, "text", t->text, sizeof t->text);
        }
        else if (id == 4)
        {
            /* Two different numbers, and conflating them is the whole trap.
               `pos` (knobpos) is a raw pixel offset of the knob along the track,
               bounded by range-1. `value` is what the engine actually acts on —
               GUI_SliderGetValue 0x45BA20 computes pos*thick/(range-1),
               truncating — and it is the number a caller means by "set the
               volume to 32". range/thick can both be rewritten at load time by
               the screen that owns the slider, so neither may be taken from the
               .GUI file. */
            const GUI3_4IDControl* sl = (const GUI3_4IDControl*)g;
            int  rng   = sl->range;
            int  pos   = sl->knobpos;
            int  thick = sl->thick;
            int  attr  = sl->attribs;

            jp(out, ",\"pos\":%d",      pos);
            jp(out, ",\"range\":%d",    rng);
            jp(out, ",\"knobsize\":%d", sl->knobsize);
            jp(out, ",\"thick\":%d",    thick);
            jp(out, ",\"horizontal\":%d", (attr & S_ATTR_HORZ) ? 1 : 0);
            jp(out, ",\"nomouse\":%d",
                    ((attr & S_ATTR_DEAF) || sl->scrollbarDisabled) ? 1 : 0);

            if (rng > 1)
                jp(out, ",\"value\":%d", (int)(((long long)pos * thick) / (rng - 1)));
            else
                jp(out, ",\"value\":null");
        }

        jc(out, '}');
    }

    jp(out, "]}");

done:
    return;
}


#endif // TADR_DEBUG_PIPE
