// Lifted from Impure's tagpu_cat.c (github.com/Code-Herder/ta-impure-patch): the unit and feature catalogues, as tacli reads them.
#ifdef TADR_DEBUG_PIPE
/* tagpu_cat.c — on-demand dump of the live unit and feature definition tables.
   Contract: inc/tagpu_cat.h. Why it exists: research/notes/scenario-format.md. */

#include <windows.h>
#include <stdio.h>
#include "PipeJson.h"
#include "tamem.h"
#include "tafunctions.h"


/* `commander` in a unit's FBI: 0x42CB7D reads it, shl 0x12, and 0x42CBAB stores it in
   UnitTypeMask_1 (DISASSEMBLED 2026-09-28). */
#define UD_COMMANDER 0x40000u
#define UNIT_ALIVE   0x10000000u  /* UnitStruct.UnitSelected: the slot holds a live unit */

/* Stock TA declares 512 unit types and a few hundred features; TADR-class mods
   raise the ceiling to 16000. Emit generously but never unboundedly — a garbage
   count must cost a truncated file, not a walk off the end of the world. */
#define MAX_DEFS     16384

static void catlog(const char* s)
{
    PipeLog(s);
}

/* Committed, not guard/no-access. A wrong pointer must cost a log line, never
   the process — same rule as tagpu_peek and tagpu_ui. */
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

/* TA strings are fixed-size, NUL-padded and CP437-ish. Emit strict JSON: escape
   the two mandatory characters and \u-escape anything outside printable ASCII,
   so a stray high byte cannot produce invalid UTF-8 in the output file. */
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

/* A definition name has to look like one before it is worth emitting: the table
   is allocated at its full ceiling and only the loaded entries are filled in, so
   the tail is zeros or leftovers. Printable ASCII, non-empty. */
static BOOL named(const char* s, size_t cap)
{
    size_t i;

    if (!s || !s[0])
        return FALSE;

    for (i = 0; i < cap && s[i]; i++)
        if ((unsigned char)s[i] < 0x20 || (unsigned char)s[i] >= 0x7F)
            return FALSE;

    return TRUE;
}

static JOUT* begin(JOUT* f, const char* what)
{
    jp(f, "{\"ok\":1,\"kind\":\"%s\"", what);
    return f;
}

static void finish(JOUT* f)
{
    jp(f, "}");
}

/* Prove the unit table before trusting it: the first living unit's
   UnitDefStruct* (unit+0x92) must be exactly defs + UnitID*0x249. If it is, the
   base and the stride are both right; if there is no unit yet (the menu), say
   so rather than claiming a proof nobody ran. */
static const char* verify_stride(const TAdynmemStruct* ta, const UnitDefStruct* defs)
{
    const UnitStruct* begin_u;
    unsigned slots, i;

    if (!PipeInPlay())
        return "no units to check against";
    begin_u = ta->BeginUnitsArray_p;
    slots   = ta->UnitArraySlots;
    if (!readable(begin_u, sizeof *begin_u))
        return "no units to check against";

    for (i = 0; i < slots; i++)
    {
        const UnitStruct* u = &begin_u[i];
        const UnitDefStruct* type;
        int idx;

        if (!readable(u, sizeof *u) || !(u->UnitSelected & UNIT_ALIVE))
            continue;

        type = u->UnitType;
        idx  = u->UnitID;

        if (idx < 0 || !readable(type, sizeof *type))
            continue;

        return (type == &defs[idx]) ? "ok" : "MISMATCH";
    }

    return "no units to check against";
}

/* Every living commander, as the engine holds it -- not as Impure draws it: the frame packet
   leaves out what the fog hides, and the other player's commander starts under it -- and every
   seat in the game, so the compat suite can ask "did every player get a commander".
   THE ORDERING the walk stands on: it runs only at the in-play frame callback (PipeInPlay: a Play
   drain, GameTickHook at 0x4969CB). That callback is installed after the loader thread's last
   store (bit 1 of main+0x38D75), and the teardown that frees the array runs on this thread, so no
   walk runs beside either. Outside it the catalogue lists no commanders.
   THE BOUNDS, each on a value read from engine memory: the walk runs to the array's own slot
   count (u16 +0x14351, what 0x4854A0 allocated for), never to `end`; a unit's type is its index
   (+0xA6) checked against the def count the table walk above used, never its +0x92 pointer;
   the owner (+0xFF) is used only below 10. */
static void write_commanders(JOUT* out, const TAdynmemStruct* ta, const UnitDefStruct* defs, unsigned count)
{
    const UnitStruct* begin_u;
    unsigned slots, i, found = 0, owners = 0, k;
    const int in_play = PipeInPlay();

    jp(out, ",\"in_play\":%s,\"commanders\":[", in_play ? "true" : "false");
    begin_u = ta->BeginUnitsArray_p;
    slots   = ta->UnitArraySlots;
    if (in_play && defs && readable(begin_u, sizeof *begin_u))
    {
        for (i = 0; i < slots; i++)
        {
            const UnitStruct* u = &begin_u[i];
            const UnitDefStruct* rec;
            int idx;
            unsigned owner;

            if (!readable(u, sizeof *u) || !(u->UnitSelected & UNIT_ALIVE))
                continue;
            owner = u->cOwnerID;
            if (owner >= 10)
                continue;
            owners |= 1u << owner;
            idx = u->UnitID;
            if (idx < 0 || (unsigned)idx >= count)
                continue;
            rec = &defs[idx];
            if (!readable(rec, sizeof *rec) || !(rec->UnitTypeMask_1 & UD_COMMANDER))
                continue;
            jp(out, "%s{\"owner\":%u", found ? "," : "", owner);
            jfield_str(out, "type", rec->UnitName, sizeof rec->UnitName);
            jp(out, "}");
            found++;
        }
    }
    /* every owner with a living unit of any type */
    jp(out, "],\"unit_owners\":[");
    for (k = 0, found = 0; k < 10; k++)
        if (owners & (1u << k))
            jp(out, "%s%u", found++ ? "," : "", k);
    /* every seat in the game, units or none: a player the game gave nothing is here and not
       above. The records are inline in main, a fixed array. */
    jp(out, "],\"players\":[");
    for (k = 0, found = 0; in_play && k < 10; k++)
    {
        const PlayerStruct* pl = &ta->Players[k];
        const unsigned char type = (unsigned char)pl->My_PlayerType;
        if (pl->PlayerActive && type >= Player_LocalHuman && type <= Player_RemoteAI)
            jp(out, "%s%u", found++ ? "," : "", k);
    }
    jp(out, "]");
}

void PipeCatalogueUnits(const PipeFrame* f, JOUT* reply)
{
    const TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
    unsigned count = 0, emitted = 0, i;
    const UnitDefStruct* defs = 0;
    JOUT* out = begin(reply, "units");

    jp(out, ",\"frame\":%u", f ? f->frame_counter : 0);

    if (!readable(ta, offsetof(TAdynmemStruct, UnitDef) + sizeof ta->UnitDef))
    {
        jp(out, ",\"count\":0,\"units\":[],\"note\":\"no game structure yet\"");
        finish(out);
        return;
    }

    count = ta->UNITINFOCount;
    defs  = ta->UnitDef;

    if (count > MAX_DEFS)
    {
        jp(out, ",\"truncated\":%u", count);
        count = MAX_DEFS;
    }

    jp(out, ",\"declared\":%u", count);
    jp(out, ",\"stride_check\":\"%s\"", verify_stride(ta, defs));
    jp(out, ",\"units\":[");

    for (i = 0; i < count; i++)
    {
        const UnitDefStruct* rec = &defs[i];

        if (!readable(rec, sizeof *rec) || !named(rec->UnitName, sizeof rec->UnitName))
            continue;   /* the table is allocated at its ceiling; skip the gaps */

        jp(out, "%s{\"id\":%u", emitted ? "," : "", i);
        jfield_str(out, "name", rec->UnitName, sizeof rec->UnitName);
        jfield_str(out, "display", rec->Name, sizeof rec->Name);
        jfield_str(out, "desc", rec->UnitDescription, sizeof rec->UnitDescription);
        jfield_str(out, "side", rec->Side, sizeof rec->Side);
        /* key: the FBI's checksum, from the menu-time load on; crc_all: the network handshake's
           value, 0 until a lobby fills it (engine/network.md, *The key*) */
        jp(out, ",\"footprint\":[%d,%d],\"builder\":%s,\"key\":\"0x%08X\",\"crc_all\":\"0x%08X\"",
                rec->FootX, rec->FootY,
                rec->CANBUILD_ptr ? "true" : "false",
                (unsigned)rec->CRC_FBI, (unsigned)rec->CRC_all);
        /* the values the engine loaded, which the calibration runner reads rather than the FBI
           files: %.9g prints a float exactly */
        jp(out, ",\"cost\":[%.9g,%.9g],\"maxdamage\":%u,\"buildtime\":%u,"
                     "\"workertime\":%u,\"bmcode\":%u}",
                (double)rec->buildcostmetal, (double)rec->buildcostenergy,
                rec->nMaxHP | (unsigned)rec->data8 << 16, (unsigned)rec->buildtime,
                rec->nWorkerTime, rec->bmcode);
        emitted++;
    }

    jp(out, "],\"count\":%u", emitted);
    write_commanders(out, ta, defs, count);
    finish(out);
}

void PipeCatalogueFeatures(const PipeFrame* f, JOUT* reply)
{
    const TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
    int count = 0;
    unsigned emitted = 0;
    int i;
    const FeatureDefStruct* defs = 0;
    JOUT* out = begin(reply, "features");

    jp(out, ",\"frame\":%u", f ? f->frame_counter : 0);

    if (!readable(ta, offsetof(TAdynmemStruct, FeatureDef) + sizeof ta->FeatureDef))
    {
        jp(out, ",\"count\":0,\"features\":[],\"note\":\"no game structure yet\"");
        finish(out);
        return;
    }

    count = ta->NumFeatureDefs;
    defs  = ta->FeatureDef;

    if (count < 0)
        count = 0;

    if (count > MAX_DEFS)
    {
        jp(out, ",\"truncated\":%d", count);
        count = MAX_DEFS;
    }

    jp(out, ",\"declared\":%d,\"features\":[", count);

    for (i = 0; i < count; i++)
    {
        const FeatureDefStruct* rec = &defs[i];

        if (!readable(rec, sizeof *rec) || !named(rec->Name, sizeof rec->Name))
            continue;

        jp(out, "%s{\"id\":%d", emitted ? "," : "", i);
        jfield_str(out, "name", rec->Name, sizeof rec->Name);
        jfield_str(out, "desc", rec->Description, sizeof rec->Description);
        jp(out, ",\"footprint\":[%d,%d]", rec->FootprintX, rec->FootprintZ);
        jp(out, ",\"metal\":%g,\"energy\":%g", rec->Metal, rec->Energy);
        jp(out, ",\"dead\":%u", rec->FeatureDead);
        jp(out, ",\"mask\":%u}", (unsigned short)rec->FeatureMask);
        emitted++;
    }

    jp(out, "],\"count\":%u", emitted);
    finish(out);
}


#endif // TADR_DEBUG_PIPE
