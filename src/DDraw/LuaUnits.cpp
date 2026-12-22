#include "config.h"
#include "LuaUnits.h"

#if LUA_UNIT_SCRIPTS_ENABLE

#if !COB_INTERPRETER_ENABLE
#error "LUA_UNIT_SCRIPTS_ENABLE needs COB_INTERPRETER_ENABLE: CobInterpreter.cpp makes every call to the Lua host"
#endif

#include <stdio.h>
#include <string.h>
#include <new>

#include "oddraw.h"
#include "tamem.h"
#include "tafunctions.h"
#include "iddrawsurface.h"
#include "CobInterpreter.h"
#include "CobVm.h"
#include "ScriptTrace.h"
#include "../units/host.h"

struct LuaUnits::Unit
{
	unsigned char* cob;
	uint32_t pieces;        // of the animation block: the .cob's count
	UgUnit* host;
	bool created;           // Create has been asked for
};

volatile long LuaUnits::g_news;

namespace
{
	typedef LuaUnits::Unit Unit;

	// The engine's vtable of a COB object, as its runner calls it (CobInterpreter.cpp, EVERY EFFECT).
	const int GET_PIECE_XZ = 7, GET_PIECE_Y = 8;        // 0x480811, 0x48083F

	typedef int32_t (__thiscall *GetFn)(void* cob, int32_t id, int32_t a, int32_t b, int32_t c, int32_t d);
	typedef void (__thiscall *Effect2Fn)(void* cob, int32_t a, int32_t b);
	typedef void (__thiscall *DoneFn)(void* object, int32_t value);

	void* Slot(const void* object, unsigned offset) { return (*static_cast<void* const* const*>(object))[offset / 4]; }
	Unit* Of(void* unit) { return static_cast<Unit*>(unit); }

	char s_folder[64];              // of the units' scripts, with its backslash: where the last .cob was read
	int s_kinds;                    // made and not dropped

	void UG Log(const char* line)
	{
		IDDrawSurface::OutptFmtTxt("%s", line);
		InterlockedExchange(&LuaUnits::g_news, 1);
	}

	// scripts/a/b.lua, as a script names a file: in the folder the engine reads the units' scripts
	// from, through the engine's reader, so in an archive or loose as every file of the game.
	void* UG Read(const char* path, size_t* size)
	{
		char name[160];
		if (_strnicmp(path, "scripts/", 8) || _snprintf_s(name, _TRUNCATE, "%s%s", s_folder, path + 8) < 0)
			return NULL;
		for (char* c = name; *c; c++)
			if (*c == '/')
				*c = '\\';
		unsigned got = 0;
		void* data = CobInterpreter::ReadFile(name, &got);
		*size = got;
		return data;
	}
	void UG Release(void* data) { CobInterpreter::FreeFile(data); }

	double UG GameTime()
	{
		const TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
		return ta ? ta->GameTime / 30.0 : 0;
	}
	int UG Random(int n) { return CobInterpreter::Random(n); }

	int UG HasPiece(void* u, int piece) { return CobVm::Pieces::Has(Of(u)->cob, Of(u)->pieces, piece); }
	void UG Turn(void* u, int piece, int axis, int angle, int speed, int now) { CobVm::Pieces::Turn(Of(u)->cob, Of(u)->pieces, piece, axis, angle, speed, now != 0); }
	void UG Move(void* u, int piece, int axis, int distance, int speed, int now) { CobVm::Pieces::Move(Of(u)->cob, Of(u)->pieces, piece, axis, distance, speed, now != 0); }
	void UG Spin(void* u, int piece, int axis, int speed, int acceleration) { CobVm::Pieces::Spin(Of(u)->cob, Of(u)->pieces, piece, axis, speed, acceleration); }
	void UG StopSpin(void* u, int piece, int axis, int deceleration) { CobVm::Pieces::StopSpin(Of(u)->cob, Of(u)->pieces, piece, axis, deceleration); }
	void UG SetFlag(void* u, int piece, int flag, int on) { CobVm::Pieces::SetFlag(Of(u)->cob, Of(u)->pieces, piece, (unsigned)flag, on != 0); }
	int UG Angle(void* u, int piece, int axis) { return CobVm::Pieces::Angle(Of(u)->cob, Of(u)->pieces, piece, axis); }
	int UG Offset(void* u, int piece, int axis) { return CobVm::Pieces::Offset(Of(u)->cob, Of(u)->pieces, piece, axis); }
	int UG Turning(void* u, int piece, int axis) { return CobVm::Pieces::Turning(Of(u)->cob, Of(u)->pieces, piece, axis); }
	int UG Moving(void* u, int piece, int axis) { return CobVm::Pieces::Moving(Of(u)->cob, Of(u)->pieces, piece, axis); }
	void UG Rest(void* u) { CobVm::Pieces::Rest(Of(u)->cob, Of(u)->pieces); }
	void UG Step(void* u) { CobVm::Pieces::Step(Of(u)->cob, Of(u)->pieces, 1); }

	int32_t Get(Unit* u, int32_t id, int32_t a) { return reinterpret_cast<GetFn>(Slot(u->cob, CobVm::VT_GET))(u->cob, id, a, 0, 0, 0); }

	// GET's PIECE_XZ is x in its high word and z in its low, whole map pixels; PIECE_Y is 16.16.
	int UG PiecePosition(void* u, int piece, double xyz[3])
	{
		if (!HasPiece(u, piece))
			return 0;
		const uint32_t xz = (uint32_t)Get(Of(u), GET_PIECE_XZ, piece);
		xyz[0] = xz >> 16;
		xyz[1] = Get(Of(u), GET_PIECE_Y, piece) / 65536.0;
		xyz[2] = xz & 0xFFFFu;
		return 1;
	}

	// As OP_EXPLODE and OP_EMIT_SFX make them (CobVm.cpp), for a piece the model has.
	void Effect(void* u, unsigned slot, int piece, int word)
	{
		if (!HasPiece(u, piece))
			return;
		SCRIPT_TRACE(Line(Of(u)->cob, "%c %d %d", slot == CobVm::VT_EMIT_SFX ? 'E' : 'X', piece, word));
		reinterpret_cast<Effect2Fn>(Slot(Of(u)->cob, slot))(Of(u)->cob, piece, word);
	}
	void UG Explode(void* u, int piece, int flags) { Effect(u, CobVm::VT_EXPLODE, piece, flags); }
	void UG Emit(void* u, int piece, int type) { Effect(u, CobVm::VT_EMIT_SFX, piece, type); }
	int UG Value(void* u, int id) { return Get(Of(u), id, 0); }

	// A start's result, to the engine's object that waits for it (0x4B19D0, RETURN's call).
	void UG Answer(void* u, unsigned callback, int value)
	{
		SCRIPT_TRACE(Done(Of(u)->cob, callback, value));
		void* object = reinterpret_cast<void*>(callback);
		reinterpret_cast<DoneFn>(Slot(object, 0))(object, value);
	}

	const UgGame GAME = { Log, Read, Release, GameTime, Random, HasPiece, Turn, Move, Spin, StopSpin, SetFlag, Angle, Offset, Turning,
	                      Moving, Rest, Step, PiecePosition, Explode, Emit, Value, Answer };

	// The engine asks nothing of a unit before its Create but when a saved game made it; then Create
	// comes first, so a script always starts there.
	void Begin(Unit* u, const char* name)
	{
		if (u->created)
			return;
		u->created = true;
		if (!name || _stricmp(name, "Create"))
			UgHostCall(u->host, "Create", 0, NULL, 0, 1);
	}

	void Say(const char* format, ...)
	{
		char line[64];                      // the chat keeps 63 characters a line
		va_list args;
		va_start(args, format);
		_vsnprintf_s(line, _TRUNCATE, format, args);
		va_end(args);
		SendText(line, 0);
	}
}

namespace
{
	// What the game is: gameingstate::MENU where it is not known.
	unsigned GameType()
	{
		const TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
		const GameingState* game = ta ? ta->GameingState_Ptr : NULL;
		return game ? game->State : (unsigned)gameingstate::MENU;
	}
}

bool LuaUnits::Enabled()
{
	const unsigned type = GameType();
	return type == gameingstate::SKIRMISH || type == gameingstate::CAMPAIGN;
}

int LuaUnits::LoadKind(const char* cobPath, const void* blob, uint32_t pieces, bool relocated)
{
	const char* slash = strrchr(cobPath, '\\');
	const char* file = slash ? slash + 1 : cobPath;
	const char* dot = strrchr(file, '.');
	const size_t folder = (size_t)(file - cobPath), length = dot ? (size_t)(dot - file) : strlen(file);
	char name[32];
	// Only a game whose units can run a Lua script reads one: a file's own lines run as it is read.
	// The game's type is set (0x434AB0(type): 2 pushed at 0x4273ED and 0x430B8B, 1 at 0x42753B and
	// 0x427563, 3 at 0x427125, a saved game's own at 0x49268F) before its level loads: measured for
	// a skirmish, a network game and a saved skirmish (docs/engine-map/cob.md), not for a campaign.
	if (!Enabled())
		return 0;
	if (!length || length >= sizeof name || folder >= sizeof s_folder || pieces > CobVm::kMostPieces)
		return 0;
	memcpy(name, file, length);
	name[length] = 0;
	memcpy(s_folder, cobPath, folder);
	s_folder[folder] = 0;

	// Most types have no Lua file: the host is not started to find that out.
	if (!UgHostStarted())
	{
		char lua[sizeof s_folder + sizeof name + 4];
		unsigned size = 0;
		_snprintf_s(lua, _TRUNCATE, "%s%s.lua", s_folder, name);
		void* found = CobInterpreter::ReadFile(lua, &size);
		if (!found)
			return 0;
		CobInterpreter::FreeFile(found);
	}

	// The pieces' names, where the .cob has them: offsets in the file as it is read, pointers once
	// the engine's load has relocated them (0x4B24E4). CobVm's Loadable() has proven each a whole
	// text in the file.
	const char** names = new (std::nothrow) const char*[pieces + 1];
	if (!names)
		return 0;
	const unsigned char* b = static_cast<const unsigned char*>(blob);
	const CobHeader* h = static_cast<const CobHeader*>(blob);
	const uint32_t* table = relocated ? reinterpret_cast<const uint32_t*>(h->PieceNameOffsets)
	                                  : reinterpret_cast<const uint32_t*>(b + (uint32_t)(uintptr_t)h->PieceNameOffsets);
	for (uint32_t i = 0; i < pieces; i++)
		names[i] = relocated ? reinterpret_cast<const char*>(table[i]) : reinterpret_cast<const char*>(b + table[i]);

	if (!UgHostStarted() && !UgHostStart(&GAME))
	{
		delete[] names;
		IDDrawSurface::OutptFmtTxt("[Units] no memory for the Lua host; every unit runs its COB script");
		return 0;
	}
	const int kind = UgHostLoadKind(name, names, (int)pieces);
	delete[] names;
	if (kind)
	{
		s_kinds++;
		IDDrawSurface::OutptFmtTxt("[Units] %s%s.lua %s", s_folder, name, UgHostKindRuns(kind)
			? "loaded: the type's units run it" : "failed: the type's units run its COB script");
	}
	else if (!s_kinds)
		UgHostStop();
	return kind;
}

bool LuaUnits::ReloadKind(int kind) { return UgHostReloadKind(kind) != 0; }
bool LuaUnits::KindRuns(int kind) { return UgHostKindRuns(kind) != 0; }

void LuaUnits::DropKind(int kind)
{
	if (!UgHostStarted() || !UgHostKindName(kind))
		return;
	UgHostDropKind(kind);
	if (!--s_kinds)
		UgHostStop();                       // the next game starts with nothing of this one
}

LuaUnits::Unit* LuaUnits::Create(int kind, unsigned char* cob, uint32_t pieces)
{
	if (!Enabled() || !UgHostKindRuns(kind))
		return NULL;
	Unit* u = new (std::nothrow) Unit();
	if (!u)
		return NULL;
	u->cob = cob;
	u->pieces = pieces;
	const Object3doStruct* model = *reinterpret_cast<Object3doStruct* const*>(cob + CobVm::kModel);
	const UnitStruct* unit = model ? model->ThisUnit : NULL;
	u->host = UgHostCreate(kind, u, unit ? unit->UnitInGameIndex : 0);
	if (!u->host)
	{
		delete u;
		return NULL;
	}
	return u;
}

void LuaUnits::Destroy(Unit* u)
{
	UgHostDestroy(u->host);
	delete u;
}

void LuaUnits::Restart(Unit* u)
{
	Rest(u);
	u->created = false;
	Begin(u, NULL);
}

int LuaUnits::Start(Unit* u, const char* name, int argc, const int32_t* args, uint32_t callback, int now)
{
	Begin(u, name);
	return UgHostCall(u->host, name, argc, reinterpret_cast<const int*>(args), callback, now);
}

int LuaUnits::Query(Unit* u, const char* name, int32_t io[4])
{
	Begin(u, name);
	return UgHostQuery(u->host, name, reinterpret_cast<int*>(io));
}

void LuaUnits::Tick(Unit* u)
{
	Begin(u, NULL);
	UgHostTick(u->host);
}

void LuaUnits::Announce()
{
	if (!InterlockedExchange(&g_news, 0))
		return;
	char line[200], shown[64];
	const bool show = Enabled();            // a network game's chat says nothing of what it does not run
	while (UgHostNews(line, sizeof line))
	{
		if (!show)
			continue;
		_snprintf_s(shown, _TRUNCATE, "Lua: %s", line);
		NewChatText(shown, 1, 0, 10);
		if (strlen(line) > sizeof shown - 6)        // the rest of a long one, on a line of its own
		{
			_snprintf_s(shown, _TRUNCATE, "  %s", line + sizeof shown - 6);
			NewChatText(shown, 1, 0, 10);
		}
	}
}

// +units reload [NAME], +units errors, +units time
void __stdcall LuaUnits::Command(char* argv[])
{
	const int count = *(const int*)(argv + 52);     // TA's token line: up to 52 texts, then how many
	const char* verb = count > 1 ? argv[1] : "";
	if (!Enabled())
		Say("Lua unit scripts are for single-player games.");
	else if (!_stricmp(verb, "reload"))
	{
		int loaded = 0, failed = 0;
		CobInterpreter::ReloadLua(count > 2 ? argv[2] : NULL, &loaded, &failed);
		if (failed)
			Say("Lua: unit scripts reloaded: %d, failed: %d (+units errors)", loaded, failed);
		else if (loaded || count <= 2)
			Say("Lua: unit scripts reloaded: %d", loaded);
		else
			Say("Lua: no %.20s.lua beside a unit's .cob", argv[2]);
	}
	else if (!_stricmp(verb, "errors"))
	{
		UgError e;
		int i = 0;
		for (; i < 6 && UgHostStarted() && UgHostErrors(i, &e); i++)
		{
			const char* end = strchr(e.text, '\n');
			Say("%s x%d: %.*s", e.kind, e.count, end ? (int)(end - e.text) : (int)strlen(e.text), e.text);
		}
		Say(i ? "Lua: the newest first; each in full in the log" : "Lua: no error in this game");
	}
	else if (!_stricmp(verb, "time"))
	{
		UgTime t = {};
		if (UgHostStarted())
			UgHostTime(&t);
		Say("Lua: unit scripts %d, units %d, threads %d, memory %u KB", t.kinds, t.units, t.threads, (unsigned)(t.memory >> 10));
		Say("Lua: %.3f ms a game tick for all unit scripts", t.msPerTick);
	}
	else
		Say("+units reload [NAME], +units errors, +units time");
}

#endif
