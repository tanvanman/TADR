#include "PlayerInfoGuard.h"

#include "oddraw.h"

#include <cstddef>
#include <cstring>
#include <memory>

#include "Gaf.h"
#include "PlayerInfoRules.h"
#include "StockCode.h"
#include "hook/hook.h"
#include "iddrawsurface.h"
#include "tafunctions.h"
#include "tamem.h"

static_assert(sizeof(PlayerInfoStruct) == PlayerInfoRules::kInfoSize, "PlayerInfoStruct is 185 bytes");
static_assert(offsetof(PlayerInfoStruct, RaceSide) == PlayerInfoRules::kSide, "PlayerInfoStruct::RaceSide moved");
static_assert(offsetof(PlayerInfoStruct, PlayerLogoColor) == PlayerInfoRules::kColour, "PlayerInfoStruct::PlayerLogoColor moved");
static_assert(offsetof(PlayerStruct, Name) == 0x2B && offsetof(PlayerStruct, SecondName) == 0x49, "PlayerStruct's names moved");
static_assert(sizeof(PlayerStruct::Name) == PlayerInfoRules::kNameRoom, "PlayerStruct::Name is 30 bytes");
static_assert(sizeof(PlayerStruct::SecondName) == PlayerInfoRules::kNameRoom, "PlayerStruct::SecondName is 30 bytes");
static_assert(_countof(TAdynmemStruct::RaceSideDataAry) == PlayerInfoRules::kSides, "the engine has five sides");

namespace
{
	const DWORD kGetPlayerName = 0x004CA7C0u;
	const DWORD kMessageDone = 0x00455F50u;       // Packet_Dispatcher's exit of a case
	const DWORD kDataMessageDone = 0x00454600u;   // the same for system message 0x102, which frees a player first
	const DWORD kUnitListDone = 0x0046D842u;      // the exit of 0x46D6C0
	const DWORD kLogoDone = 0x00467CACu;          // the return of 0x467C00, whose arguments it pops

	// Each is said once: a message can come again and again.
	void Say(bool& said, const char* what)
	{
		if (said)
			return;
		said = true;
		IDDrawSurface::OutptFmtTxt("[PlayerInfoGuard] %s", what);
	}

	TAdynmemStruct* Main() { return *TAmainStruct_PtrPtr; }

	// Packet_Dispatcher keeps the message it handles at [esp+10h].
	BYTE* MessageOf(PInlineX86StackBuffer x) { return *reinterpret_cast<BYTE**>(x->Esp + 0x10); }

	int LeaveTo(PInlineX86StackBuffer x, DWORD address)
	{
		x->rtnAddr_Pvoid = reinterpret_cast<LPVOID>(address);
		return X86STRACKBUFFERCHANGE;
	}

	// ---- names ----

	// The names are drawn as text of the ANSI code page (UnicodeSupport.cpp), so that says what a character is.
	bool Leads(BYTE c) { return IsDBCSLeadByte(c) != FALSE; }

	void CopyName(char* to, const char* name)
	{
		static bool said;
		const size_t length = PlayerInfoRules::NameLength(name, PlayerInfoRules::kNameRoom, Leads);
		if (name[length])
			Say(said, "a player's name was longer than the engine's 29 characters: the rest is left out");
		std::memmove(to, name, length);
		std::memset(to + length, 0, PlayerInfoRules::kNameRoom - length);
	}

	struct PlayerNames { DWORD size, flags; const char* shortName; const char* longName; };   // DPNAME

	// For the call at 0x450B6F: the engine copies both names into PlayerStruct with no limit.
	HRESULT __stdcall GetPlayerNames(void* hapinet, DWORD id, PlayerNames* names, DWORD* size)
	{
		typedef HRESULT (__stdcall *Fn)(void*, DWORD, PlayerNames*, DWORD*);
		const HRESULT result = reinterpret_cast<Fn>(kGetPlayerName)(hapinet, id, names, size);
		if (result != 0)
			return result;                            // the engine then leaves the names alone
		static char kept[2][PlayerInfoRules::kNameRoom];
		CopyName(kept[0], names->shortName ? names->shortName : "");
		CopyName(kept[1], names->longName ? names->longName : "");
		names->shortName = kept[0];
		names->longName = kept[1];
		return result;
	}

	// For the calls at 0x454720 and 0x454732, a player's new names. The engine's copy leaves a name that fills
	// its field without an end.
	char* __cdecl CopyNewName(char* to, const char* name, size_t)
	{
		if (name)                                     // none given: the player keeps the one it has
			CopyName(to, name);
		return to;
	}

	// ---- what a player tells about itself ----

	void Mend(BYTE* info, const PlayerInfoStruct* now)
	{
		static bool saidMap, saidColour, saidSide;
		const TAdynmemStruct* const ta = Main();
		const bool started = ta->State_GUI_CallBack == 5 || ta->State_GUI_CallBack == 6;   // loading, playing
		const unsigned mended = PlayerInfoRules::MendInfo(info, reinterpret_cast<const BYTE*>(now),
			ta->RaceCounter, started);
		if (mended & PlayerInfoRules::kMendedMapName)
			Say(saidMap, "a player's map name had no end: it is cut");
		if (mended & PlayerInfoRules::kMendedColour)
			Say(saidColour, "a player told a colour there is none of: the one it had is kept");
		if (mended & PlayerInfoRules::kMendedSide)
			Say(saidSide, "a player told a side there is none of: the one it had is kept");
	}

	// 0x454908, message 0x20 once its player is found: edx + eax * 2 + 1B63h is the PlayerStruct. The engine
	// copies the 185 bytes only for an active remote player, which it tests next.
	int __stdcall PlayerInfoMessage(PInlineX86StackBuffer x)
	{
		const PlayerStruct* const player = reinterpret_cast<const PlayerStruct*>(
			x->Edx + x->Eax * 2 + offsetof(TAdynmemStruct, Players));
		if (player->PlayerActive && player->PlayerInfo)
			Mend(MessageOf(x) + 1, player->PlayerInfo);
		return 0;
	}

	// 0x454542, system message 0x102 (DPMSG_SETPLAYERORGROUPDATA): ecx is the player's index. The engine copies
	// 185 bytes from the data whatever its size.
	int __stdcall PlayerDataMessage(PInlineX86StackBuffer x)
	{
		static bool said;
		const BYTE* const message = MessageOf(x);
		BYTE* const data = *reinterpret_cast<BYTE* const*>(message + 0x0C);
		const DWORD size = *reinterpret_cast<const DWORD*>(message + 0x10);
		if (!data || size < PlayerInfoRules::kInfoSize)
		{
			Say(said, "a player's data was shorter than the engine reads: it is ignored");
			return LeaveTo(x, kDataMessageDone);
		}
		if (const PlayerInfoStruct* const now = Main()->Players[x->Ecx].PlayerInfo)
			Mend(data, now);
		return 0;
	}

	// 0x454A58, message 0x18: the host gives this player a colour, always one of the ten (0x45258F).
	int __stdcall ColourMessage(PInlineX86StackBuffer x)
	{
		static bool said;
		if (MessageOf(x)[1] < PlayerInfoRules::kColours)
			return 0;
		Say(said, "a colour was given that there is none of: it is ignored");
		return LeaveTo(x, kMessageDone);
	}

	// ---- colours that are not one of the ten, where they are used ----

	// 0x467C00, the entry of what draws a player's logo: it takes the logo by the colour, untested. A player
	// without a colour can still be in the game, and a mod's logos can be fewer than ten. [esp+8] is the player.
	int __stdcall DrawnLogo(PInlineX86StackBuffer x)
	{
		const PlayerInfoStruct* const info = (*reinterpret_cast<PlayerStruct* const*>(x->Esp + 8))->PlayerInfo;
		_GAFSequence* const logos = Main()->_32xLogos;
		if (logos && info && Index2Frame_InSequence(logos, static_cast<BYTE>(info->PlayerLogoColor)))
			return 0;
		return LeaveTo(x, kLogoDone);
	}

	// For the call at 0x494C80, the list of players: it reads the logo's size without asking if there is one.
	_GAFFrame* __stdcall ListedLogo(_GAFSequence* logos, int colour)
	{
		static BYTE clear;
		static _GAFFrame blank;                       // of one clear pixel
		blank.Width = blank.Height = 1;
		blank.PtrFrameBits = &clear;
		_GAFFrame* const logo = Index2Frame_InSequence(logos, colour);
		return logo ? logo : &blank;
	}

	// ---- the rest ----

	// 0x4973B5, the level's load: ax is the unit limit the host told.
	int __stdcall HostUnitLimit(PInlineX86StackBuffer x)
	{
		static bool said;
		const unsigned told = x->Eax & 0xFFFF, limit = PlayerInfoRules::UnitLimit(told);
		if (limit != told)
		{
			Say(said, "the host told a unit limit the engine cannot have: the nearest it can is used");
			x->Eax = (x->Eax & 0xFFFF0000u) | limit;
		}
		return 0;
	}

	// The host's record of what one player reported of its units (0x46D6C0): 0x5C bytes, in a vector.
	struct UnitListRecord
	{
		DWORD player;                                 // +0x00
		DWORD unknown_4;
		const DWORD* first;                           // +0x08: the types reported
		const DWORD* last;                            // +0x0C
	};

	// 0x46D71F, a report from a player: esi is that player's record, or the vector's end when there is none,
	// and the engine goes on with it all the same. [esp+10h] is the owner of the vector, whose end is at +18h.
	int __stdcall UnitListMessage(PInlineX86StackBuffer x)
	{
		static bool saidNone, saidMany;
		const BYTE* const owner = *reinterpret_cast<const BYTE* const*>(x->Esp + 0x10);
		const BYTE* const message = *reinterpret_cast<const BYTE* const*>(x->Esp + 0x4C);
		const UnitListRecord* const record = reinterpret_cast<const UnitListRecord*>(x->Esi);
		if (!record || record == *reinterpret_cast<const UnitListRecord* const*>(owner + 0x18))
		{
			Say(saidNone, "a unit list came from a player the host has no record of: it is ignored");
			return LeaveTo(x, kUnitListDone);
		}
		if (message[1] == 2 && static_cast<size_t>(record->last - record->first) >= PlayerInfoRules::kMostUnitTypes)
		{
			Say(saidMany, "a player reported more unit types than there can be: the rest are ignored");
			return LeaveTo(x, kUnitListDone);
		}
		return 0;
	}

	// 0x46D7CF, the same message where this player is not the host: a type the host has, though the engine takes
	// it from anyone. ecx is the owner, which keeps each new type in a tree, whose count is at +0Ch, and in a
	// list it searches from the start each time.
	int __stdcall SharedUnitMessage(PInlineX86StackBuffer x)
	{
		static bool said;
		if (*reinterpret_cast<const DWORD*>(x->Ecx + 0x0C) < PlayerInfoRules::kMostUnitTypes)
			return 0;
		Say(said, "more shared unit types were told than there can be: the rest are ignored");
		return LeaveTo(x, kUnitListDone);
	}

	// 0x45561A, message 0x13: a sound by its number in the interface's sounds.
	int __stdcall SoundMessage(PInlineX86StackBuffer x)
	{
		static bool said;
		const DWORD id = *reinterpret_cast<const DWORD*>(MessageOf(x) + 2);
		if (PlayerInfoRules::SoundExists(id, Main()->GuiSoundCount))
			return 0;
		Say(said, "a sound was asked for that there is none of: it is ignored");
		return LeaveTo(x, kMessageDone);
	}

	// ---- installing ----

	enum Kind { kCall, kObserve, kWrite };

	struct Site
	{
		DWORD at;
		Kind kind;
		BYTE length;                                  // of `stock`, whole instructions
		BYTE stock[7];
		const void* to;                               // kWrite: the bytes that go there
		const char* what;
	};

	// 0x4523F4, jl -> jb: a requested colour of 0x80 and more, negative here, starts the search for a free one
	// at 0 as 10 and more do.
	const BYTE kUnsigned[] = { 0x72 };
	// 0x452679, cmp al,0FFh / je -> cmp al,0Ah / jae: only the ten colours are marked taken in the ten bytes
	// there are for them on the stack.
	const BYTE kOfTen[] = { 0x0A, 0x73 };

	const Site kSites[] = {
		{ 0x00450B6Fu, kCall,    5, { 0xE8, 0x4C, 0x9C, 0x07, 0x00 },             &GetPlayerNames,    "a player's name" },
		{ 0x00454720u, kCall,    5, { 0xE8, 0x3B, 0x00, 0x09, 0x00 },             &CopyNewName,       "a player's new name" },
		{ 0x00454732u, kCall,    5, { 0xE8, 0x29, 0x00, 0x09, 0x00 },             &CopyNewName,       "a player's new second name" },
		{ 0x00454908u, kObserve, 7, { 0x8B, 0x8C, 0x42, 0x63, 0x1B, 0x00, 0x00 }, &PlayerInfoMessage, "what a player tells about itself" },
		{ 0x00454542u, kObserve, 6, { 0x8B, 0x44, 0x24, 0x10, 0x03, 0xD1 },       &PlayerDataMessage, "a player's data" },
		{ 0x00454A58u, kObserve, 5, { 0xA1, 0xE8, 0x1D, 0x51, 0x00 },             &ColourMessage,     "a given colour" },
		{ 0x004523F4u, kWrite,   1, { 0x7C },                                     kUnsigned,          "a requested colour" },
		{ 0x00452679u, kWrite,   2, { 0xFF, 0x74 },                               kOfTen,             "the colours taken" },
		{ 0x00467C00u, kObserve, 7, { 0x83, 0xEC, 0x40, 0x8B, 0x44, 0x24, 0x48 }, &DrawnLogo,         "a player's logo" },
		{ 0x00494C80u, kCall,    5, { 0xE8, 0xAB, 0x32, 0x02, 0x00 },             &ListedLogo,        "the logo in the list of players" },
		{ 0x004973B5u, kObserve, 7, { 0x66, 0x89, 0x81, 0xE6, 0x7E, 0x03, 0x00 }, &HostUnitLimit,     "the host's unit limit" },
		{ 0x0046D71Fu, kObserve, 6, { 0x8B, 0x5C, 0x24, 0x4C, 0x33, 0xC0 },       &UnitListMessage,   "a player's unit list" },
		{ 0x0046D7CFu, kObserve, 5, { 0x66, 0x0F, 0xB6, 0x56, 0x0A },             &SharedUnitMessage, "the host's unit list" },
		{ 0x0045561Au, kObserve, 6, { 0x8B, 0x54, 0x24, 0x10, 0x6A, 0x00 },       &SoundMessage,      "a sound" },
	};

	std::unique_ptr<SingleHook> g_hooks[_countof(kSites)];
	std::unique_ptr<InlineSingleHook> g_observers[_countof(kSites)];
	BYTE g_calls[_countof(kSites)][4];                // SingleHook keeps a pointer to what it writes
	bool g_installed = false;

	bool Place(size_t i)
	{
		const Site& site = kSites[i];
		if (site.kind == kCall)
			return StockCode::Redirect(g_hooks[i], g_calls[i], site.at, site.to);
		if (site.kind == kObserve)
			return StockCode::Observe(g_observers[i], site.at, site.length,
				reinterpret_cast<InlineX86HookRouter>(const_cast<void*>(site.to)));
		g_hooks[i].reset(new SingleHook(site.at, site.length, INLINE_UNPROTECTEVINMENT,
			static_cast<BYTE*>(const_cast<void*>(site.to))));
		FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<LPCVOID>(site.at), site.length);
		return StockCode::Placed(g_hooks[i].get(), site.length);
	}
}

namespace PlayerInfoGuard
{
	// Each check stands alone, so one whose code another patch has changed leaves the others in place.
	void Install()
	{
		if (g_installed)
			return;
		g_installed = true;
		size_t placed = 0;
		for (size_t i = 0; i < _countof(kSites); ++i)
		{
			const Site& site = kSites[i];
			if (std::memcmp(reinterpret_cast<const void*>(site.at), site.stock, site.length) != 0)
				IDDrawSurface::OutptFmtTxt("[PlayerInfoGuard] %s is NOT checked: 0x%X is not the stock code", site.what, site.at);
			else if (!Place(i))
			{
				g_hooks[i].reset();
				g_observers[i].reset();
				IDDrawSurface::OutptFmtTxt("[PlayerInfoGuard] %s is NOT checked: the patch at 0x%X did not read back", site.what, site.at);
			}
			else
				++placed;
		}
		IDDrawSurface::OutptFmtTxt("[PlayerInfoGuard] installed: %u of %u checks", static_cast<unsigned>(placed),
			static_cast<unsigned>(_countof(kSites)));
	}

	void Shutdown()
	{
		for (size_t i = 0; i < _countof(kSites); ++i)
		{
			g_hooks[i].reset();                       // each restores the engine's bytes
			g_observers[i].reset();
		}
		g_installed = false;
	}
}
