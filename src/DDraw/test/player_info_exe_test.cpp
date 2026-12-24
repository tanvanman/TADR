// PlayerInfoGuard.cpp's checks of message 0x1A, the unit types of a battle room, against the engine's own
// machine code, without a game: maps TotalA.exe's sections at their address in this process and hands
// 0x46D6C0 messages. What a room sends must be stored the same with and without the guard; past the most
// types a game can have, nothing more is stored. The other checks are only installed here.
//
// Built as exe_image.h says:
//   cl /nologo /EHsc /Gz /MT /Zp8 /D_MBCS /DTDRAW_CONFIG_OTA player_info_exe_test.cpp
//      ..\PlayerInfoGuard.cpp ..\hook\etc.cpp ..\hook\Hook.cpp ..\hook\InlineHook.cpp
//      /link /BASE:0x10000000 /STACK:0x10000000,0x10000 /FIXED /DYNAMICBASE:NO user32.lib advapi32.lib
//   player_info_exe_test.exe TotalA.exe

#include "../oddraw.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "exe_image.h"
#include "../PlayerInfoGuard.h"
#include "../tafunctions.h"
#include "../iddrawsurface.h"
#include "../tamem.h"

typedef std::vector<BYTE> Bytes;

static int g_failures = 0;
#define CHECK(c, ...) do { if (!(c)) { ++g_failures; std::printf("FAIL line %d: ", __LINE__); std::printf(__VA_ARGS__); std::puts(""); } } while (0)

// ---- what the guard takes from the rest of tdraw ----

TAdynmemStruct** TAmainStruct_PtrPtr = reinterpret_cast<TAdynmemStruct**>(0x00511DE8);
_GAFFrame* __stdcall NoFrame(_GAFSequence*, int) { return nullptr; }
_Index2Frame_InSequence Index2Frame_InSequence = &NoFrame;

static std::vector<std::string> g_log;
void IDDrawSurface::OutptFmtTxt(const char* format, ...)
{
	char line[512];
	va_list args;
	va_start(args, format);
	vsnprintf(line, sizeof(line), format, args);
	va_end(args);
	g_log.push_back(line);
}

// ---- the engine ----

static void* __cdecl Alloc(size_t size) { return std::calloc(1, size); }

static bool MapExe(const char* path)
{
	if (!ExeImage::Map(path))
		return false;
	ExeImage::Replace(0x4B4F10, &Alloc);
	*reinterpret_cast<BYTE*>(0x4E39B0) = 0xC3;            // the lock of the C++ library: taken and given back
	*reinterpret_cast<BYTE*>(0x4E3A70) = 0xC3;
	*TAmainStruct_PtrPtr = static_cast<TAdynmemStruct*>(VirtualAlloc(nullptr, 0x60000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
	return true;
}

// The room's unit types, [main+2A30h]: made by 0x46D040, which starts it with the loaded types, none here.
struct Room
{
	DWORD at[0x68 / 4];

	explicit Room(int host)
	{
		std::memset(at, 0xCC, sizeof(at));
		reinterpret_cast<void* (__fastcall*)(void*, int, int)>(0x46D040)(this, 0, host);
	}
	DWORD& Keys() { return at[0x0C / 4]; }                // in the tree
	DWORD Listed() const { return at[0x28 / 4]; }

	void Message(BYTE kind, DWORD key, DWORD value)
	{
		BYTE message[14] = { 0x1A, kind };
		std::memcpy(message + 6, &key, 4);
		std::memcpy(message + 10, &value, 4);
		reinterpret_cast<void (__fastcall*)(void*, int, BYTE*, int)>(0x46D6C0)(this, 0, message, 0);
	}
	// What is kept for a key; empty when it has none.
	Bytes Kept(DWORD key)
	{
		BYTE* node = nullptr;
		reinterpret_cast<void (__fastcall*)(void*, int, BYTE**, DWORD*)>(0x46E9B0)(this, 0, &node, &key);
		return node == reinterpret_cast<BYTE*>(at[1]) ? Bytes() : Bytes(node + 0x0C, node + 0x20);
	}
};

static const DWORD kTypes = 1000;
static DWORD Key(DWORD i) { return i * 0x9E3779B1u; }     // all different, in no order

static std::vector<Bytes> HonestRoom()
{
	Room room(0);
	for (int again = 0; again < 2; ++again)               // a value can be sent again
		for (DWORD i = 0; i < kTypes; ++i)
			room.Message(3, Key(i), i + again);
	CHECK(room.Keys() == kTypes && room.Listed() == kTypes, "%u keys and %u listed of %u types", room.Keys(), room.Listed(), kTypes);
	std::vector<Bytes> kept;
	for (DWORD i = 0; i < kTypes; ++i)
		kept.push_back(room.Kept(Key(i)));
	CHECK(!kept[0].empty() && room.Kept(Key(kTypes)).empty(), "the search in the tree");
	return kept;
}

int main(int argc, char** argv)
{
	setvbuf(stdout, nullptr, _IONBF, 0);
	if (argc < 2)
		return std::puts("usage: player_info_exe_test TotalA.exe"), 2;
	if (argc == 2)
		return ExeImage::Child(argv[1]);
	if (!MapExe(argv[1]))
		return std::puts("no exe, or its address is taken"), 2;
	const Bytes stockCode(reinterpret_cast<BYTE*>(0x401000), reinterpret_cast<BYTE*>(0x4FC000));

	const std::vector<Bytes> stock = HonestRoom();
	{
		Room room(0);
		room.Keys() = 0x10000;                            // as if so many had come
		room.Message(3, Key(1), 1);
		CHECK(room.Keys() == 0x10001 && room.Listed() == 1, "the engine alone has a limit after all");
	}

	PlayerInfoGuard::Install();
	CHECK(g_log.size() == 1 && g_log[0] == "[PlayerInfoGuard] installed: 14 of 14 checks", "%s", g_log.empty() ? "no log line" : g_log[0].c_str());
	g_log.clear();
	CHECK(HonestRoom() == stock, "an honest room is kept differently with the guard");
	CHECK(g_log.empty(), "an honest room was logged: %s", g_log[0].c_str());
	{
		Room room(0);
		room.Keys() = 0xFFFF;
		room.Message(3, Key(1), 1);
		CHECK(room.Keys() == 0x10000 && room.Listed() == 1, "the last type there is room for was refused");
		for (DWORD i = 2; i < 10; ++i)
			room.Message(3, Key(i), i);
		CHECK(room.Keys() == 0x10000 && room.Listed() == 1 && room.Kept(Key(2)).empty(), "a type past the limit was kept");
		CHECK(g_log.size() == 1, "%u lines logged for one kind", (unsigned)g_log.size());
	}
	{
		Room room(1);                                     // the host, without a record of the sender
		const Bytes before(reinterpret_cast<BYTE*>(&room), reinterpret_cast<BYTE*>(&room + 1));
		for (const BYTE kind : { 1, 2, 4 })
			room.Message(kind, Key(1), 1);
		room.at[0x5C / 4] = 0;                            // the engine counts the messages
		CHECK(before == Bytes(reinterpret_cast<BYTE*>(&room), reinterpret_cast<BYTE*>(&room + 1)), "a report from nobody was kept");
		CHECK(g_log.size() == 2, "%u lines logged for two kinds", (unsigned)g_log.size());
	}

	PlayerInfoGuard::Shutdown();
	CHECK(!std::memcmp(stockCode.data(), reinterpret_cast<BYTE*>(0x401000), stockCode.size()), "the engine's code is not restored");
	std::puts(g_failures ? "FAILED" : "ok");
	return g_failures != 0;
}
