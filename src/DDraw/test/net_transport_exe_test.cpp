// NetTransportGuard.cpp against the engine's own machine code, without a game: maps TotalA.exe's
// sections at their address in this process, stands in for the few functions around the receive path,
// and hands it frames. Ordinary traffic must come out the same with and without the guard; what does
// not fit must be dropped, with the messages after it still delivered. Every engine buffer ends at a
// page that cannot be touched, so a step past one faults.
//
// 32-bit, linked away from 0x400000, with a stack too large to be put there
// (cl on Windows, msvc-wine and Wine on Linux):
//   cl /nologo /EHsc /Gz /MT /Zp8 /D_MBCS /DTDRAW_CONFIG_OTA net_transport_exe_test.cpp
//      ..\NetTransportGuard.cpp ..\FunctionPatch.cpp ..\hook\etc.cpp ..\hook\Hook.cpp
//      ..\hook\InlineHook.cpp /link /BASE:0x10000000 /STACK:0x10000000,0x10000
//      /FIXED /DYNAMICBASE:NO user32.lib advapi32.lib
//   net_transport_exe_test.exe TotalA.exe

#include <windows.h>

#include <cstdio>
#include <cstring>
#include <deque>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "../NetTransportGuard.h"
#include "../iddrawsurface.h"
#include "../tamem.h"

typedef std::vector<BYTE> Bytes;

static int g_failures = 0;
#define CHECK(c, ...) do { if (!(c)) { ++g_failures; std::printf("FAIL line %d: ", __LINE__); std::printf(__VA_ARGS__); std::puts(""); } } while (0)

const unsigned int* PacketSizeTable = reinterpret_cast<const unsigned int*>(0x512AD8);     // HardCodeFunctions.cpp's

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

// ---- what stands in for the engine around the receive path ----

static const DWORD kImageSize = 0x12E000;
static const DWORD kMain = 0x00511DE8u, kQueue = 0x0051E300u;
static std::map<void*, void*> g_blocks;     // what the engine was given -> its pages

static void* Block(size_t size)
{
	const size_t pages = (size + 0xFFF) / 0x1000 * 0x1000;
	BYTE* const base = static_cast<BYTE*>(VirtualAlloc(nullptr, pages + 0x1000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
	DWORD old;
	VirtualProtect(base + pages, 0x1000, PAGE_NOACCESS, &old);
	g_blocks[base + pages - size] = base;
	return base + pages - size;
}
static void Release(void* block)
{
	if (block)
	{
		VirtualFree(g_blocks[block], 0, MEM_RELEASE);
		g_blocks.erase(block);
	}
}

static void* __cdecl Alloc(size_t size) { return Block(size); }
static void __cdecl Free(void* block) { Release(block); }
static void* __cdecl AllocNamed(const char*, size_t size) { return Block(size); }
static void* __cdecl GrowNamed(void* block, const char*, size_t size) 
{
	void* const moved = Block(size);        // while the old one is still there, so never at its address
	Release(block);
	return moved;
}
static void* __cdecl Calloc(size_t n, size_t size) { return calloc(n, size); }
static void __cdecl CFree(void* p) { free(p); }
static void __cdecl Print(const char*, ...) {}
static void __stdcall Statistics(DWORD, DWORD, DWORD) {}
static int __cdecl Ticks() { return 0; }
static void __stdcall Nothing() {}

struct Datagram { DWORD from; Bytes bytes; };
static std::deque<Datagram> g_network;

static DWORD __stdcall Receive(HAPINETStruct* net, BYTE* buffer, DWORD* size)
{
	net->fromDpid = net->toDpid = 0xFFFFFFFF;
	if (g_network.empty())
		return 0x887700BE;
	const Datagram& next = g_network.front();
	if (*size < next.bytes.size())
	{
		net->fromDpid = next.from;
		*size = next.bytes.size();
		return 0x8877001E;
	}
	net->fromDpid = next.from;
	net->toDpid = 77;
	*size = next.bytes.size();
	std::memcpy(buffer, next.bytes.data(), next.bytes.size());
	g_network.pop_front();
	return 0;
}

static void Replace(DWORD at, const void* with)
{
	BYTE* const p = reinterpret_cast<BYTE*>(at);
	p[0] = 0xE9;
	*reinterpret_cast<LONG*>(p + 1) = reinterpret_cast<LONG>(with) - static_cast<LONG>(at + 5);
}

static bool MapExe(const char* path)
{
	FILE* const f = std::fopen(path, "rb");
	if (!f)
		return false;
	Bytes file(1 << 21);
	file.resize(std::fread(file.data(), 1, file.size(), f));
	std::fclose(f);
	const IMAGE_NT_HEADERS32* const nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(&file[*reinterpret_cast<DWORD*>(&file[0x3C])]);
	if (!VirtualAlloc(reinterpret_cast<void*>(0x400000), kImageSize, MEM_COMMIT, PAGE_EXECUTE_READWRITE))
		return false;
	const IMAGE_SECTION_HEADER* s = IMAGE_FIRST_SECTION(nt);
	for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i, ++s)
		std::memcpy(reinterpret_cast<void*>(0x400000 + s->VirtualAddress), &file[s->PointerToRawData], min(s->SizeOfRawData, s->Misc.VirtualSize));

	*reinterpret_cast<const void**>(0x4FC190) = &GetCurrentThreadId;
	*reinterpret_cast<const void**>(0x4FC0C8) = &WaitForSingleObject;
	*reinterpret_cast<const void**>(0x4FC174) = GetProcAddress(GetModuleHandleA("kernel32"), "InterlockedExchange");
	*reinterpret_cast<const void**>(0x4FC170) = &SetEvent;
	*reinterpret_cast<HANDLE*>(0x52A4F8) = CreateEventA(nullptr, FALSE, FALSE, nullptr);
	Replace(0x4B4F10, &Alloc);
	Replace(0x4B4F20, &Free);
	Replace(0x4D83B0, &AllocNamed);
	Replace(0x4D84A0, &GrowNamed);
	Replace(0x4E8EA0, &Calloc);
	Replace(0x4E8820, &CFree);
	Replace(0x4E8F50, &Print);
	Replace(0x4E42B0, &Print);
	Replace(0x415EF0, &Statistics);
	Replace(0x415F40, &Statistics);
	Replace(0x4B6340, &Ticks);
	Replace(0x450980, &Nothing);
	Replace(0x453C20, &Nothing);
	Replace(0x4C9840, &Receive);
	return true;
}

static TAdynmemStruct* TA() { return *reinterpret_cast<TAdynmemStruct**>(kMain); }

// The receive path as a session leaves it: empty, with its first buffers.
static void Reset()
{
	g_network.clear();
	if (!TA())
	{
		*reinterpret_cast<BYTE**>(kMain) = static_cast<BYTE*>(VirtualAlloc(nullptr, 0x60000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
		reinterpret_cast<void (__stdcall*)(BYTE*)>(0x451FD0)(reinterpret_cast<BYTE*>(TA()) + 0x12EF);     // the message table and buffer
		*reinterpret_cast<void**>(0x5129F8) = Block(0x6D60);
	}
	Release(TA()->PacketBuffer_p);
	TA()->PacketBuffer_p = static_cast<char*>(Block(0x2000));
	TA()->PacketBufferSize = 0x2000;
	TA()->WorkStatusMask = 1;
	BYTE* const row = reinterpret_cast<BYTE*>(TA()->Players);
	*reinterpret_cast<DWORD*>(row) = 1;
	*reinterpret_cast<DWORD*>(row + 4) = 77;
	row[0x73] = 1;
	*reinterpret_cast<DWORD*>(0x512A00) = 0;
	BYTE* const queue = reinterpret_cast<BYTE*>(kQueue);
	std::memset(queue, 0, 0x240);
	for (int i = 0; i < 10; ++i)
		*reinterpret_cast<DWORD*>(queue + 0x20 + i * 0x34) = 0xFFFFFFFF;
	reinterpret_cast<int (__fastcall*)(void*)>(0x462ED0)(queue);
}

// Every message the dispatcher would get, until the network is empty.
static std::vector<Bytes> Take()
{
	std::vector<Bytes> messages;
	for (int idle = 0; idle < 3; )
	{
		if (!reinterpret_cast<int (__stdcall*)()>(0x4534E0)())
		{
			idle += g_network.empty();
			continue;
		}
		idle = 0;
		const BYTE* const p = reinterpret_cast<BYTE*>(TA()->PacketBuffer_p);
		const size_t length = p[0] == 0x2C ? p[1] | p[2] << 8 : reinterpret_cast<DWORD*>(0x512AD8)[p[0]] & 0xFFFF;
		messages.push_back(Bytes(p, p + min(length, (size_t)TA()->PacketBufferSize)));
	}
	return messages;
}

// ---- frames ----

static DWORD g_sequence = 0;

static Bytes Finish(BYTE kind, Bytes body)
{
	Bytes frame(3, 0);
	frame[0] = kind;
	frame.insert(frame.end(), body.begin(), body.end());
	WORD sum = 0;
	for (size_t i = 3; i + 3 < frame.size(); ++i)
		sum = static_cast<WORD>(sum + (frame[i] ^= static_cast<BYTE>(i)));
	std::memcpy(&frame[1], &sum, 2);
	return frame;
}

static Bytes Body(const std::vector<Bytes>& messages)
{
	++g_sequence;
	Bytes body(reinterpret_cast<BYTE*>(&g_sequence), reinterpret_cast<BYTE*>(&g_sequence) + 4);
	for (const Bytes& m : messages)
		body.insert(body.end(), m.begin(), m.end());
	return body;
}

// The engine's own packer, with its dictionary flag, as its sender calls it (0x44FC1D-0x44FC38).
static Bytes Packed(Bytes body)
{
	Bytes out(body.size() * 2 + 64);
	*reinterpret_cast<int*>(0x526FFC) = 1;
	const int n = reinterpret_cast<int (__stdcall*)(BYTE*, const BYTE*, int)>(0x4D0F60)(out.data(), body.data(), body.size());
	*reinterpret_cast<int*>(0x526FFC) = 0;
	out.resize(n);
	return out;
}

static Bytes Message(BYTE code, size_t length, std::mt19937& rng)
{
	Bytes m(length);
	for (BYTE& b : m) b = static_cast<BYTE>(rng() % 5);
	m[0] = code;
	if (code == 0x2C) { m[1] = static_cast<BYTE>(length); m[2] = static_cast<BYTE>(length >> 8); }
	return m;
}

static void Arrive(const Bytes& frame, DWORD from = 88) { g_network.push_back({ from, frame }); }

// ---- tests ----

static std::vector<Bytes> Ordinary(unsigned seed, std::vector<Bytes>* sent)
{
	std::mt19937 rng(seed);
	Reset();
	g_sequence = 0;
	const DWORD* const table = reinterpret_cast<DWORD*>(0x512AD8);
	for (int f = 0; f < 60; ++f)
	{
		std::vector<Bytes> messages;
		for (int n = 1 + rng() % 12; n; --n)
		{
			BYTE code = static_cast<BYTE>(2 + rng() % 0x2B);
			if (!table[code]) code = 0x2C;
			messages.push_back(Message(code, code == 0x2C ? 9 + rng() % 200 : table[code] & 0xFFFF, rng));
			if (sent) sent->push_back(messages.back());
		}
		const Bytes body = Body(messages);
		if (rng() % 2) Arrive(Finish(4, Packed(body)));
		else Arrive(Finish(3, body));
	}
	return Take();
}

// With the queue off, each datagram is one message.
static void Direct(std::mt19937& rng)
{
	Reset();
	*reinterpret_cast<int*>(0x506DBC) = 0;
	const Bytes good = Message(0x05, 65, rng);
	Bytes overlong = Message(0x2C, 40, rng);
	overlong[1] = 41;
	Arrive(good);
	Arrive(Bytes(good.begin(), good.begin() + 64));
	Arrive(overlong);
	Arrive(Message(0x2C, 40, rng));
	Arrive(good);
	const std::vector<Bytes> got = Take();
	*reinterpret_cast<int*>(0x506DBC) = 1;
	CHECK(got.size() == 3 && got[0] == good && got[1].size() == 40 && got[2] == good, "%u messages with the queue off", (unsigned)got.size());
}

static void Drops(const char* what, const Bytes& frame, std::mt19937& rng, size_t before = 0)
{
	Reset();
	g_sequence = 0;
	const Bytes good = Message(0x05, 65, rng);
	Arrive(Finish(3, Body({ good })));
	Arrive(frame);
	Arrive(Finish(3, Body({ good, good })));
	const std::vector<Bytes> got = Take();
	CHECK(got.size() == 3 + before, "%s: %u messages, expected %u", what, (unsigned)got.size(), (unsigned)(3 + before));
	CHECK(got.size() < 1 || (got.front() == good && got.back() == good), "%s: the good messages changed", what);
}

static void List(const std::vector<const char*>& names, GameListRow* rows)
{
	struct { DWORD d[20]; } game;
	for (size_t i = 0; i < sizeof(game) / 4; ++i) game.d[i] = 0x1000 + i;
	TA()->hapinet.GameList = rows;
	TA()->hapinet.GameCount = 0;
	for (const char* name : names)
	{
		game.d[12] = reinterpret_cast<DWORD>(name);
		const int more = reinterpret_cast<int (__stdcall*)(void*, DWORD*, DWORD, void*)>(0x4C9C50)(&game, nullptr, 0, &TA()->hapinet);
		CHECK(more == 1, "the search for games stopped");
	}
	CHECK(reinterpret_cast<int (__stdcall*)(void*, DWORD*, DWORD, void*)>(0x4C9C50)(nullptr, nullptr, 1, &TA()->hapinet) == 0, "the time-out");
}

static bool DispatcherReturns()
{
	__try
	{
		reinterpret_cast<int (__stdcall*)()>(0x453D40)();
		return true;
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		return false;
	}
}

// One of DirectPlay's own that makes the engine move its message buffer.
static bool LongSystemMessage(int queued)
{
	Reset();
	*reinterpret_cast<int*>(0x506DBC) = queued;
	Bytes m(0x3000, 0);
	m[0] = 1; m[1] = 1;                     // DPSYS_HOST, which the engine has no case for
	Arrive(m, 0);
	const bool returned = DispatcherReturns();
	*reinterpret_cast<int*>(0x506DBC) = 1;
	return returned;
}

// This process again, with the exe's address reserved before Windows can put a heap there.
static int Child(const char* exe)
{
	char self[MAX_PATH];
	GetModuleFileNameA(nullptr, self, MAX_PATH);
	std::string line = "\"" + std::string(self) + "\" \"" + exe + "\" child";
	STARTUPINFOA start = { sizeof(start) };
	PROCESS_INFORMATION child;
	if (!CreateProcessA(self, &line[0], nullptr, nullptr, TRUE, CREATE_SUSPENDED, nullptr, nullptr, &start, &child))
		return 2;
	if (!VirtualAllocEx(child.hProcess, reinterpret_cast<void*>(0x400000), kImageSize, MEM_RESERVE, PAGE_EXECUTE_READWRITE))
		std::puts("the exe's address is taken");
	ResumeThread(child.hThread);
	WaitForSingleObject(child.hProcess, INFINITE);
	DWORD code = 2;
	GetExitCodeProcess(child.hProcess, &code);
	return code;
}

int main(int argc, char** argv)
{
	setvbuf(stdout, nullptr, _IONBF, 0);
	if (argc < 2)
		return std::puts("usage: net_transport_exe_test TotalA.exe"), 2;
	if (argc == 2)
		return Child(argv[1]);
	if (!MapExe(argv[1]))
		return std::puts("no exe, or its address is taken"), 2;
	Reset();
	const Bytes stockCode(reinterpret_cast<BYTE*>(0x401000), reinterpret_cast<BYTE*>(0x4FB92A));

	std::printf("codes without a length:");
	for (int code = 2; code < 0x2D; ++code)
		if (!(reinterpret_cast<DWORD*>(0x512AD8)[code] & 0xFFFF)) std::printf(" 0x%02X", code);
	std::puts("");

	std::vector<std::vector<Bytes>> stock;
	for (unsigned seed = 0; seed < 40; ++seed)
	{
		std::vector<Bytes> sent;
		stock.push_back(Ordinary(seed, &sent));
		CHECK(stock.back() == sent, "seed %u: the engine alone delivers %u of %u", seed, (unsigned)stock.back().size(), (unsigned)sent.size());
	}
	std::vector<const char*> names(20, "Two players     Two Continents");
	names[3] = "";
	names[7] = "exactly thirty-one characters..";
	GameListRow* const stockRows = static_cast<GameListRow*>(Block(0x690));
	List(names, stockRows);
	CHECK(LongSystemMessage(1), "the engine alone reads the moved buffer with its queue on");
	CHECK(!LongSystemMessage(0), "the engine alone survives the moved buffer: the test shows nothing");

	NetTransportGuard::Install();
	for (const std::string& line : g_log) std::puts(line.c_str());
	CHECK(!g_log.empty() && g_log.back().find("installed 6 of 6") != std::string::npos, "not all placed");
	g_log.clear();

	size_t count = 0;
	for (unsigned seed = 0; seed < 40; ++seed)
	{
		const std::vector<Bytes> guarded = Ordinary(seed, nullptr);
		CHECK(guarded == stock[seed], "seed %u: other messages than the engine alone", seed);
		count += guarded.size();
	}
	GameListRow* const rows = static_cast<GameListRow*>(Block(0x690));
	List(names, rows);
	CHECK(!std::memcmp(rows, stockRows, 0x690), "the list of games changed");
	CHECK(g_log.empty(), "ordinary traffic was dropped: %s", g_log.empty() ? "" : g_log[0].c_str());
	std::printf("ordinary: %u messages the same as the engine alone\n", (unsigned)count);

	std::mt19937 rng(5);
	const Bytes good = Message(0x05, 65, rng);
	Drops("a raw frame too long", Finish(3, Bytes(0x6D61, 6)), rng);
	Drops("a packed frame too long", Finish(4, Packed(Bytes(0x6D61, 6))), rng);
	Bytes cut = Packed(Body({ good }));
	cut.resize(cut.size() - 4);
	Drops("a packed frame cut short", Finish(4, cut), rng);
	Drops("a unit update of length 0", Finish(3, Body({ good, Bytes{ 0x2C, 0, 0, 1, 2 } })), rng, 1);
	Drops("a unit update of length 2", Finish(3, Body({ good, Bytes{ 0x2C, 2, 0, 1, 2 } })), rng, 1);
	Drops("a code without a length", Finish(3, Body({ good, Bytes{ 4, 1, 2 } })), rng, 1);
	Drops("a short unit update", Finish(3, Body({ Message(0x2C, 8, rng), good })), rng, 1);
	Drops("a unit update longer than the buffer", Finish(3, Body({ Message(0x2C, 0x2001, rng), good })), rng, 1);
	Drops("a unit update as long as the buffer", Finish(3, Body({ Message(0x2C, 0x2000, rng) })), rng, 1);
	CHECK(g_log.size() == 3, "%u lines logged, expected one for each of 3 kinds", (unsigned)g_log.size());

	Direct(rng);
	CHECK(g_log.size() == 3, "a kind logged again");
	Reset();
	Arrive(Bytes{ 2, 1, 0, 0, 1, 0, 0, 0 }, 0);         // DPSYS_SETPLAYERORGROUPDATA without its data
	CHECK(!reinterpret_cast<int (__stdcall*)()>(0x4534E0)(), "a short system message was delivered");
	CHECK(LongSystemMessage(1) && LongSystemMessage(0), "the dispatcher still reads the moved buffer");

	const std::string endless(5000, 'x');
	std::vector<const char*> many(30, endless.c_str());
	many[1] = nullptr;
	many[2] = "plain";
	List(many, rows);
	CHECK(TA()->hapinet.GameCount == 20, "%d games listed", TA()->hapinet.GameCount);
	CHECK(std::string(rows[0].Name) == endless.substr(0, 31) && !rows[1].Name[0] && !std::strcmp(rows[19].Name, rows[0].Name), "names in the list");

	NetTransportGuard::Shutdown();
	CHECK(!std::memcmp(stockCode.data(), reinterpret_cast<BYTE*>(0x401000), stockCode.size()), "the engine's code is not restored");
	std::puts(g_failures ? "FAILED" : "ok");
	return g_failures != 0;
}
