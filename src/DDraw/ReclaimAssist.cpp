#include "ReclaimAssist.h"

#if RECLAIM_ASSIST_ENABLE

#include <windows.h>

#include <cstddef>
#include <cstdio>
#include <cstring>

#include "GameTickHook.h"
#include "ReclaimAssistCore.h"
#include "hook/hook.h"
#include "iddrawsurface.h"
#include "tafunctions.h"
#include "tamem.h"

// tamem.h is #pragma pack(1). If one of these fires, tamem.h moved: re-derive from the executable first.
static_assert(offsetof(UnitStruct, cOwnerID)            == 0xFF,    "UnitStruct::cOwnerID moved");
static_assert(sizeof(FeatureDefStruct)                  == 0x100,   "FeatureDefStruct stride changed (index = offset >> 8)");
static_assert(offsetof(FeatureDefStruct, FeatureMask)   == 0xFE,    "FeatureDefStruct::FeatureMask moved");
static_assert(offsetof(TAdynmemStruct, NumFeatureDefs)  == 0x14253, "TAdynmemStruct::NumFeatureDefs moved");
static_assert(offsetof(TAdynmemStruct, FeatureDef)      == 0x1426F, "TAdynmemStruct::FeatureDef moved");
static_assert(offsetof(TAdynmemStruct, GameTime)        == 0x38A47, "TAdynmemStruct::GameTime moved");
static_assert(offsetof(TAdynmemStruct, BeginUnitsArray_p) == 0x14357, "TAdynmemStruct::BeginUnitsArray_p moved");
static_assert(sizeof(UnitStruct)                        == 0x118,   "UnitStruct stride changed");
static_assert(offsetof(UnitOrdersStruct, Pos)           == 0x22,    "UnitOrdersStruct::Pos moved");
static_assert(offsetof(UnitOrdersStruct, BuildUnitID)   == 0x36,    "UnitOrdersStruct::BuildUnitID (reclaim counter) moved");

namespace
{
	using namespace ReclaimAssistCore;

	// ---- TotalA.exe addresses ----------------------------------------------------------------------------------------
	// Tick bodies: `mov ecx,[edi+0x36] ; add ecx,-2 ; mov eax,ecx ; mov [edi+0x36],ecx ; test eax,eax ; jg`. The hooks
	// take the 5 bytes `mov eax,ecx ; mov [edi+0x36],ecx` (no branch lands inside them); the router sets ecx and the
	// replayed bytes store it, so the engine's own test decides completion.
	const DWORD kGroundSite = 0x00404C82u;
	const DWORD kVtolSite   = 0x00414964u;
	const DWORD kSiteLen    = 5u;
	// The handlers' own "Reclamation failed" exits (unit speech 7 via 0x47F780, then return code 8 = destroy the order),
	// the path vanilla takes when the feature is gone. Same stack depth as the sites: every call between the handler's
	// entry check and the site is balanced (0x47F780 ret 0xC, 0x439E80 ret 4); the exits read the unit at [esp+0x3C]
	// (ground) / [esp+0x38] (air), the same slots the sites' own code reads (0x404B50, 0x414981).
	const DWORD kGroundEnd8 = 0x00404AF4u;
	const DWORD kVtolEnd8   = 0x00414793u;
	const DWORD kGetFeatureIdAtWorldPos = 0x00421DA0u;   // u16 __stdcall(Position*, DWORD* outKey, DWORD* outFootX)

	// Frame at the sites:
	//   ground: sub esp,0x28 + 4 pushes. The entry call to 0x421DA0 gets &arg2 as its outKey (0x404AD7, 0x404AE4), so
	//           [esp+0x40] holds the root tile key; ebx = unit (0x404B50); esi = FeatureDef* (0x404B28); edi = order.
	//   air:    sub esp,0x28 + 3 pushes: unit [esp+0x38], root tile key [esp+0x3C]; esi = FeatureDef* (0x4147C6); edi = order.
	const DWORD kGroundKeyOff = 0x40u;
	const DWORD kVtolUnitOff  = 0x38u;
	const DWORD kVtolKeyOff   = 0x3Cu;
	const DWORD kOrderCounter = offsetof(UnitOrdersStruct, BuildUnitID);   // a scratch dword: the reclaim counter here
	const DWORD kOrderPos     = offsetof(UnitOrdersStruct, Pos);

	// ---- premises --------------------------------------------------------------------------------------------------
	const BYTE kGroundEntry[30]    = { 0x83, 0xEC, 0x28, 0x8D, 0x44, 0x24, 0x00, 0x8D, 0x4C, 0x24, 0x30, 0x53, 0x55, 0x56, 0x57,
	                                   0x8B, 0x7C, 0x24, 0x40, 0x50, 0x51, 0x8D, 0x6F, 0x22, 0x55, 0xE8, 0xB2, 0xD2, 0x01, 0x00 };
	const BYTE kGroundDefPtr[22]   = { 0x8B, 0x0D, 0xE8, 0x1D, 0x51, 0x00, 0x25, 0xFF, 0xFF, 0x00, 0x00, 0xC1, 0xE0, 0x08, 0x03,
	                                   0x81, 0x6F, 0x42, 0x01, 0x00, 0x8B, 0xF0 };
	const BYTE kGroundEnd8B[32]    = { 0x8B, 0x54, 0x24, 0x3C, 0x68, 0x38, 0x16, 0x50, 0x00, 0x6A, 0x07, 0x52, 0xE8, 0x7B, 0xAC,
	                                   0x07, 0x00, 0xB8, 0x08, 0x00, 0x00, 0x00, 0x5F, 0x5E, 0x5D, 0x5B, 0x83, 0xC4, 0x28, 0xC2,
	                                   0x0C, 0x00 };
	const BYTE kGroundDispatch[11] = { 0x8B, 0x5C, 0x24, 0x3C, 0xFF, 0x24, 0x85, 0x8C, 0x4D, 0x40, 0x00 };
	const BYTE kGroundJt34[8]      = { 0x65, 0x4C, 0x40, 0x00, 0x73, 0x4C, 0x40, 0x00 };   // states 3, 4 -> 0x404C65, 0x404C73
	const BYTE kGroundTick[38]     = { 0xC6, 0x47, 0x05, 0x04, 0x6A, 0x00, 0x6A, 0x0B, 0x53, 0xE8, 0x0D, 0xAB, 0x07, 0x00, 0x6A,
	                                   0x02, 0x8B, 0xCF, 0xE8, 0x04, 0x52, 0x03, 0x00, 0x8B, 0x4F, 0x36, 0x83, 0xC1, 0xFE, 0x8B,
	                                   0xC1, 0x89, 0x4F, 0x36, 0x85, 0xC0, 0x7F, 0x0F };
	const BYTE kVtolEntry[29]      = { 0x83, 0xEC, 0x28, 0x8D, 0x44, 0x24, 0x00, 0x8D, 0x4C, 0x24, 0x30, 0x53, 0x56, 0x57, 0x8B,
	                                   0x7C, 0x24, 0x3C, 0x50, 0x51, 0x8D, 0x5F, 0x22, 0x53, 0xE8, 0x13, 0xD6, 0x00, 0x00 };
	const BYTE kVtolDefPtr[22]     = { 0x8B, 0x0D, 0xE8, 0x1D, 0x51, 0x00, 0x25, 0xFF, 0xFF, 0x00, 0x00, 0xC1, 0xE0, 0x08, 0x8B,
	                                   0xB1, 0x6F, 0x42, 0x01, 0x00, 0x03, 0xF0 };
	const BYTE kVtolEnd8B[31]      = { 0x8B, 0x54, 0x24, 0x38, 0x68, 0x38, 0x16, 0x50, 0x00, 0x6A, 0x07, 0x52, 0xE8, 0xDC, 0xAF,
	                                   0x06, 0x00, 0xB8, 0x08, 0x00, 0x00, 0x00, 0x5F, 0x5E, 0x5B, 0x83, 0xC4, 0x28, 0xC2, 0x0C,
	                                   0x00 };
	const BYTE kFailedText[19]     = { 'R', 'e', 'c', 'l', 'a', 'm', 'a', 't', 'i', 'o', 'n', ' ', 'f', 'a', 'i', 'l', 'e', 'd', 0 };
	const BYTE kVtolDispatch[7]    = { 0xFF, 0x24, 0x85, 0x6C, 0x4A, 0x41, 0x00 };
	const BYTE kVtolJt3[4]         = { 0x55, 0x49, 0x41, 0x00 };                           // state 3 -> 0x414955
	const BYTE kVtolTick[24]       = { 0x6A, 0x02, 0x8B, 0xCF, 0xE8, 0x22, 0x55, 0x02, 0x00, 0x8B, 0x4F, 0x36, 0x83, 0xC1, 0xFE,
	                                   0x8B, 0xC1, 0x89, 0x4F, 0x36, 0x85, 0xC0, 0x7F, 0x0E };
	const BYTE kGetIdHead[4]       = { 0x8B, 0x44, 0x24, 0x04 };
	const BYTE kGetIdRet[3]        = { 0xC2, 0x0C, 0x00 };
	const BYTE kSiteBytes[5]       = { 0x8B, 0xC1, 0x89, 0x4F, 0x36 };                     // what the hooks replay

	struct Premise { DWORD addr; const BYTE* bytes; size_t len; const char* what; };
	const Premise kPremises[] =
	{
		{ 0x00404AD0u, kGroundEntry,    sizeof(kGroundEntry),    "ground handler entry" },
		{ 0x00404B14u, kGroundDefPtr,   sizeof(kGroundDefPtr),   "ground FeatureDef pointer in esi" },
		{ kGroundEnd8, kGroundEnd8B,    sizeof(kGroundEnd8B),    "ground Reclamation failed exit" },
		{ 0x00404B50u, kGroundDispatch, sizeof(kGroundDispatch), "ground unit in ebx, state dispatch" },
		{ 0x00404D98u, kGroundJt34,     sizeof(kGroundJt34),     "ground jump table states 3-4" },
		{ 0x00404C65u, kGroundTick,     sizeof(kGroundTick),     "ground tick body" },
		{ 0x00414770u, kVtolEntry,      sizeof(kVtolEntry),      "air handler entry" },
		{ 0x004147B2u, kVtolDefPtr,     sizeof(kVtolDefPtr),     "air FeatureDef pointer in esi" },
		{ kVtolEnd8,   kVtolEnd8B,      sizeof(kVtolEnd8B),      "air Reclamation failed exit" },
		{ 0x00501638u, kFailedText,     sizeof(kFailedText),     "Reclamation failed text" },
		{ 0x004147EDu, kVtolDispatch,   sizeof(kVtolDispatch),   "air state dispatch" },
		{ 0x00414A78u, kVtolJt3,        sizeof(kVtolJt3),        "air jump table state 3" },
		{ 0x00414955u, kVtolTick,       sizeof(kVtolTick),       "air tick body" },
		{ kGetFeatureIdAtWorldPos, kGetIdHead, sizeof(kGetIdHead), "feature lookup entry" },
		{ 0x00421E4Fu, kGetIdRet,       sizeof(kGetIdRet),       "feature lookup ret 0xC" },
	};

	// ---- state ---------------------------------------------------------------------------------------------------------
	Table g_table;
	int32_t g_unitLast[0x10000];    // per unit slot: GameTime of its last shared step + 1 (ReclaimAssistCore::StepAllowed)
	int32_t g_lastNow;
	bool    g_wasInGame;
	int     g_lastTickSeen;
	bool    g_installed;
	bool    g_active;               // false after a failed frame check: every callback then runs as vanilla
	bool    g_tickRegistered;
	bool    g_frameChecked[2];      // [0] ground, [1] air

	struct Stats { unsigned seeded, joined, held, ended, alone, indestructible, skipped; };
	Stats g_stats;

	InlineSingleHook* g_groundHook = nullptr;
	InlineSingleHook* g_vtolHook   = nullptr;

	typedef unsigned short (__stdcall* GetFeatureId_t)(void* pos, DWORD* outKey, DWORD* outFootX);
	const GetFeatureId_t GetFeatureId = reinterpret_cast<GetFeatureId_t>(kGetFeatureIdAtWorldPos);

	void Log(const char* text)
	{
		IDDrawSurface::OutptTxt(text);
	}

	void Flush(DWORD addr, size_t len)
	{
		FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<LPCVOID>(addr), len);
	}

	bool ReadBytes(DWORD addr, BYTE* out, size_t len)
	{
		__try
		{
			std::memcpy(out, reinterpret_cast<const void*>(addr), len);
			return true;
		}
		__except (EXCEPTION_EXECUTE_HANDLER)
		{
			return false;
		}
	}

	bool VerifyPremises()
	{
		char msg[160];
		for (const Premise& p : kPremises)
		{
			BYTE cur[64];
			if (p.len <= sizeof(cur) && ReadBytes(p.addr, cur, p.len) && std::memcmp(cur, p.bytes, p.len) == 0)
				continue;
			snprintf(msg, sizeof(msg), "[ReclaimAssist] DISABLED: unexpected TotalA.exe bytes at 0x%08X (%s)",
				static_cast<unsigned>(p.addr), p.what);
			Log(msg);
			return false;
		}
		return true;
	}

	// ---- self-test: the decision logic on a private table, before anything is patched ---------------------------------
	bool Check(bool ok, const char* what)
	{
		if (!ok)
		{
			char msg[160];
			snprintf(msg, sizeof(msg), "[ReclaimAssist] DISABLED: self-test failed: %s", what);
			Log(msg);
		}
		return ok;
	}

	bool Is(const Decision& d, Action a, int32_t counter)
	{
		return d.action == a && (a == kEndOrder || d.counter == counter);
	}

	bool RunSelfTest()
	{
		static Table t;   // 40 KB: kept off the stack
		std::memset(&t, 0, sizeof(t));
		const uint32_t k = 0x00230011u;
		bool ok = true;
		ok = ok && Check(Is(Decide(t, 0, k, 7, 31, 100), kStore, 29),  "a unit alone seeds from its own counter");
		ok = ok && Check(Is(Decide(t, 0, k, 7, 29, 102), kStore, 27),  "a unit alone continues its own counter");
		ok = ok && Check(Is(Decide(t, 0, k, 7, 99, 103), kStore, 25),  "a second unit joins the shared counter");
		ok = ok && Check(Is(Decide(t, 1, k, 7, 50, 103), kStore, 48),  "another player's unit is not shared with");
		ok = ok && Check(Is(Decide(t, 0, k, 8, 40, 103), kStore, 38),  "another feature type on the tile is its own job");
		std::memset(&t, 0, sizeof(t));
		ok = ok && Check(Is(Decide(t, 0, k, 7, 3, 200), kStore, 1),    "seed");
		ok = ok && Check(Is(Decide(t, 0, k, 7, 9, 201), kStore, -1),   "the unit that takes it to <= 0 completes");
		ok = ok && Check(Is(Decide(t, 0, k, 7, 1, 202), kEndOrder, 0), "a unit meeting a completed job ends its order");
		ok = ok && Check(Is(Decide(t, 0, k, 9, 1, 203), kEndOrder, 0), "a completed job ends the order of a unit on the next stage");
		ok = ok && Check(Is(Decide(t, 0, k, 9, 60, 210), kStore, 58),  "after the stale window the tile is free again");
		std::memset(&t, 0, sizeof(t));
		ok = ok && Check(Is(Decide(t, 0, 0u, 7, 31, 5), kStore, 29),   "tile key 0 is a real tile");
		ok = ok && Check(Is(Decide(t, 0, 0xFFFFFFFFu, 7, 31, 5), kVanilla, 29), "an impossible tile key runs as vanilla");
		ok = ok && Check(Is(Decide(t, 10, k, 7, 31, 5), kVanilla, 29), "an owner out of range runs as vanilla");
		std::memset(&t, 0, sizeof(t));
		int32_t a = 0, b = 0;
		ok = ok && Check(Is(Decide(t, 0, k, 7, 31, 300, &a), kStore, 29), "rate: seed");
		ok = ok && Check(Is(Decide(t, 0, k, 7, 31, 301, &a), kHold, 29),  "rate: a second step 1 tick later holds");
		ok = ok && Check(Is(Decide(t, 0, k, 7, 99, 301, &b), kStore, 27), "rate: another unit still steps");
		ok = ok && Check(Is(Decide(t, 0, k, 7, 29, 302, &a), kStore, 25), "rate: 2 ticks later steps again");
		return ok;
	}

	// ---- per-callback work -----------------------------------------------------------------------------------------
	void WipeTable()
	{
		std::memset(&g_table, 0, sizeof(g_table));
		std::memset(g_unitLast, 0, sizeof(g_unitLast));
	}

	// The unit's slot in the unit array; out of range (never, after the frame check) shares one record: may hold, never skips.
	int32_t* UnitLast(const TAdynmemStruct* ta, const UnitStruct* unit)
	{
		const ptrdiff_t off = reinterpret_cast<const BYTE*>(unit) - reinterpret_cast<const BYTE*>(ta->BeginUnitsArray_p);
		const ptrdiff_t idx = off / static_cast<ptrdiff_t>(sizeof(UnitStruct));
		if (!ta->BeginUnitsArray_p || off < 0 || off % static_cast<ptrdiff_t>(sizeof(UnitStruct)) != 0 || idx >= 0xFFFF)
			return &g_unitLast[0xFFFF];
		return &g_unitLast[idx];
	}

	void LogStats(const char* when)
	{
		const Stats& s = g_stats;
		if (s.seeded + s.joined + s.held + s.ended + s.alone + s.indestructible + s.skipped == 0)
			return;
		char msg[220];
		snprintf(msg, sizeof(msg),
			"[ReclaimAssist] %s: seeded=%u joined=%u held=%u ended=%u alone=%u indestructible=%u skipped=%u",
			when, s.seeded, s.joined, s.held, s.ended, s.alone, s.indestructible, s.skipped);
		Log(msg);
		std::memset(&g_stats, 0, sizeof(g_stats));
	}

	// First callback of each path: the frame's tile key and FeatureDef must equal what 0x421DA0 returns for the
	// order's position. A mismatch means the frame is not what the premises promise: stop sharing, log once.
	bool FrameMatches(BYTE* order, uint32_t frameKey, uint32_t frameDef, bool air)
	{
		if (g_frameChecked[air])
			return true;
		g_frameChecked[air] = true;
		DWORD key = 0, foot = 0;
		const unsigned short def = GetFeatureId(order + kOrderPos, &key, &foot);
		if (def != 0xFFFFu && key == frameKey && def == frameDef)
			return true;
		char msg[200];
		snprintf(msg, sizeof(msg),
			"[ReclaimAssist] DISABLED: %s frame check failed (frame key %08X def %u, lookup key %08X def %u); reclaim runs as vanilla",
			air ? "air" : "ground", frameKey, frameDef, static_cast<unsigned>(key), static_cast<unsigned>(def));
		Log(msg);
		g_active = false;
		return false;
	}

	int Route(PInlineX86StackBuffer buf, bool air)
	{
		if (!g_active)
			return 0;

		const TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
		UnitStruct* unit = air ? *reinterpret_cast<UnitStruct**>(buf->Esp + kVtolUnitOff) : reinterpret_cast<UnitStruct*>(buf->Ebx);
		BYTE* order = reinterpret_cast<BYTE*>(buf->Edi);
		const BYTE* featDef = reinterpret_cast<const BYTE*>(buf->Esi);
		const uint32_t tileKey = *reinterpret_cast<const uint32_t*>(buf->Esp + (air ? kVtolKeyOff : kGroundKeyOff));
		if (!ta || !ta->FeatureDef || !unit || !order || !featDef)
		{
			++g_stats.skipped;
			return 0;
		}

		// The handler computed esi = FeatureDef base + (index << 8) from its own lookup.
		const ptrdiff_t off = featDef - reinterpret_cast<const BYTE*>(ta->FeatureDef);
		if (off < 0 || (off & 0xFF) != 0 || (off >> 8) >= ta->NumFeatureDefs)
		{
			++g_stats.skipped;
			return 0;
		}
		const uint32_t def = static_cast<uint32_t>(off >> 8);
		if (!FrameMatches(order, tileKey, def, air))
			return 0;

		// An indestructible feature stays after a completed reclaim and pays again (ENGINE_NOTES 9.6): sharing its
		// counter would let every helper collect. Vanilla for those.
		const FeatureDefStruct* fd = reinterpret_cast<const FeatureDefStruct*>(featDef);
		if (fd->FeatureMask & static_cast<short>(FeatureMasks::indestructible))
		{
			++g_stats.indestructible;
			return 0;
		}

		const int32_t now = ta->GameTime;
		if (now < g_lastNow)
			WipeTable();            // time went backwards: a new game or a loaded save
		g_lastNow = now;

		const int32_t current = *reinterpret_cast<const int32_t*>(order + kOrderCounter);
		const Decision d = Decide(g_table, unit->cOwnerID, tileKey, def, current, now, UnitLast(ta, unit));
		switch (d.action)
		{
		case kHold:
			++g_stats.held;
			buf->Ecx = static_cast<DWORD>(d.counter);
			return 0;
		case kStore:
			if (current - kDecrement == d.counter)
				++g_stats.seeded;   // includes a unit continuing alone
			else
				++g_stats.joined;
			buf->Ecx = static_cast<DWORD>(d.counter);
			return 0;
		case kEndOrder:                 // the engine's "Reclamation failed" + return 8
			++g_stats.ended;
			buf->rtnAddr_Pvoid = reinterpret_cast<LPVOID>(air ? kVtolEnd8 : kGroundEnd8);
			return X86STRACKBUFFERCHANGE;
		case kVanilla:
		default:
			++g_stats.alone;        // ecx already holds current - 2
			return 0;
		}
	}

	int __stdcall GroundRouter(PInlineX86StackBuffer buf) { return Route(buf, false); }
	int __stdcall VtolRouter(PInlineX86StackBuffer buf)   { return Route(buf, true); }

	// A new game starts with an empty table. GameTickHook fires several times per tick with the same GameTime.
	void OnGameTick(int gameTime)
	{
		if (!g_installed || gameTime == g_lastTickSeen)
			return;
		bool newGame = gameTime < g_lastTickSeen;
		g_lastTickSeen = gameTime;
		const bool inGame = DataShare != nullptr && DataShare->TAProgress == TAInGame;
		if (inGame && !g_wasInGame)
			newGame = true;
		g_wasInGame = inGame;
		if (!newGame)
			return;
		LogStats("previous game");
		WipeTable();
		g_lastNow = gameTime;
	}

	// ---- install -----------------------------------------------------------------------------------------------------
	bool HookTook(InlineSingleHook* h, DWORD site)
	{
		BYTE b[kSiteLen];
		return h && h->RtnAddrOfHook() == reinterpret_cast<LPVOID>(site + kSiteLen) && h->RedirectedOrgOpcodes() &&
			std::memcmp(h->RedirectedOrgOpcodes(), kSiteBytes, kSiteLen) == 0 && ReadBytes(site, b, kSiteLen) && b[0] == 0xE9;
	}

	void RemoveAllHooks()
	{
		delete g_groundHook; g_groundHook = nullptr;
		delete g_vtolHook;   g_vtolHook   = nullptr;
		Flush(kGroundSite, kSiteLen);
		Flush(kVtolSite, kSiteLen);
	}
}

namespace ReclaimAssist
{
	void Install()
	{
		if (g_installed)
			return;
		if (!VerifyPremises())
			return;                 // logged inside; refuse to patch an unexpected build
		if (!RunSelfTest())
			return;                 // logged inside

		WipeTable();
		std::memset(&g_stats, 0, sizeof(g_stats));
		g_frameChecked[0] = g_frameChecked[1] = false;
		g_lastNow = 0;
		g_lastTickSeen = 0;
		g_wasInGame = false;
		g_active = true;

		g_groundHook = new InlineSingleHook(kGroundSite, kSiteLen, INLINE_5BYTESLAGGERJMP, GroundRouter);
		Flush(kGroundSite, kSiteLen);
		g_vtolHook = new InlineSingleHook(kVtolSite, kSiteLen, INLINE_5BYTESLAGGERJMP, VtolRouter);
		Flush(kVtolSite, kSiteLen);

		if (!HookTook(g_groundHook, kGroundSite) || !HookTook(g_vtolHook, kVtolSite))
		{
			RemoveAllHooks();
			g_active = false;
			Log("[ReclaimAssist] DISABLED: patched bytes did not read back; everything restored");
			return;
		}

		if (!g_tickRegistered)
		{
			GameTickHook::GetInstance()->addCallback(OnGameTick);
			g_tickRegistered = true;
		}
		g_installed = true;
		Log("[ReclaimAssist] installed: shared feature reclaim counter, ground @0x00404C82, air @0x00414964");
	}

	void Shutdown()
	{
		if (!g_installed)
			return;
		RemoveAllHooks();
		g_installed = false;
		g_active = false;
		WipeTable();
	}
}

#endif // RECLAIM_ASSIST_ENABLE
