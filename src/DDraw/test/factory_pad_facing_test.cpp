// Tests for FactoryPadFacingCore.h (always) and FactoryPadFacing.cpp against stock TotalA.exe
// machine code (when built with -DFACTORY_PAD_FACING_EXE_TEST and passed a TotalA.exe path).
//
// Portable logic test:
//   g++ -std=c++17 -Wall -Wextra -Werror factory_pad_facing_test.cpp -o factory_pad_facing_test
//   ./factory_pad_facing_test
//
// Full 32-bit exe test (MSVC x86):
//   cl /nologo /EHsc /Gz /MT /Zp8 /D_MBCS /DTDRAW_CONFIG_PROTA /DFACTORY_PAD_FACING_EXE_TEST
//      factory_pad_facing_test.cpp ..\FactoryPadFacing.cpp ..\NetTransportGuard.cpp
//      ..\FunctionPatch.cpp ..\hook\etc.cpp ..\hook\Hook.cpp ..\hook\InlineHook.cpp
//      /link /BASE:0x20000000 /STACK:0x10000000,0x10000
//      user32.lib advapi32.lib
//   factory_pad_facing_test.exe TotalA.exe

#ifdef _MSC_VER
#define _CRT_SECURE_NO_WARNINGS
#endif
#include "../FactoryPadFacingCore.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

static int g_failures = 0;
#define CHECK(c, ...) do { if (!(c)) { ++g_failures; std::printf("FAIL line %d: ", __LINE__); std::printf(__VA_ARGS__); std::puts(""); } } while (0)

static std::vector<uint8_t> MakeCreate09(uint16_t defId, uint16_t slot, int32_t x, int32_t yAlt, int32_t zDepth)
{
	std::vector<uint8_t> m(23, 0);
	m[0] = 0x09;
	m[1] = static_cast<uint8_t>(defId & 0xFF);
	m[2] = static_cast<uint8_t>(defId >> 8);
	m[3] = static_cast<uint8_t>(slot & 0xFF);
	m[4] = static_cast<uint8_t>(slot >> 8);
	std::memcpy(&m[5], &x, 4);
	std::memcpy(&m[9], &yAlt, 4);
	std::memcpy(&m[13], &zDepth, 4);
	return m;
}

static std::vector<uint8_t> MakeAttach0A(uint16_t childSlot, uint16_t parentSlot, int8_t piece, uint8_t flags = 1)
{
	std::vector<uint8_t> m(7, 0);
	m[0] = 0x0A;
	m[1] = static_cast<uint8_t>(childSlot & 0xFF);
	m[2] = static_cast<uint8_t>(childSlot >> 8);
	m[3] = static_cast<uint8_t>(parentSlot & 0xFF);
	m[4] = static_cast<uint8_t>(parentSlot >> 8);
	m[5] = static_cast<uint8_t>(piece);
	m[6] = flags;
	return m;
}

static void TestCoreLogic()
{
	using namespace FactoryPadFacingCore;

	// 1. Pacer 0x09 + 0x0A pairing predicate
	{
		std::vector<uint8_t> frame = MakeCreate09(12, 7, 100 << 16, 0, 200 << 16);
		const std::vector<uint8_t> attach = MakeAttach0A(7, 20, 3);
		frame.insert(frame.end(), attach.begin(), attach.end());

		CHECK(ShouldKeepCreateAndAttachSameTick(frame.data(), 23, 2, frame.data(), static_cast<uint32_t>(frame.size())),
			"matching 0x09 + 0x0A pair must stay on same tick");
		CHECK(!ShouldKeepCreateAndAttachSameTick(frame.data(), 23, 1, frame.data(), static_cast<uint32_t>(frame.size())),
			"remaining == 1 has no following message");
		CHECK(!ShouldKeepCreateAndAttachSameTick(frame.data(), 22, 2, frame.data(), static_cast<uint32_t>(frame.size())),
			"wrong 0x09 length must be rejected");
		CHECK(!ShouldKeepCreateAndAttachSameTick(frame.data(), 23, 2, frame.data(), 29),
			"truncated buffer capacity must be rejected");
		CHECK(!ShouldKeepCreateAndAttachSameTick(frame.data(), 23, 2, frame.data() + 1, 64),
			"cur before bufBegin must be rejected");

		// Detach (parent == 0) must not pair
		std::vector<uint8_t> detachFrame = MakeCreate09(12, 7, 0, 0, 0);
		const std::vector<uint8_t> detach = MakeAttach0A(7, 0, -1);
		detachFrame.insert(detachFrame.end(), detach.begin(), detach.end());
		CHECK(!ShouldKeepCreateAndAttachSameTick(detachFrame.data(), 23, 2, detachFrame.data(), static_cast<uint32_t>(detachFrame.size())),
			"0x0A detach (parent==0) must not pair");

		// Different child slot must not pair
		std::vector<uint8_t> mismatchFrame = MakeCreate09(12, 7, 0, 0, 0);
		const std::vector<uint8_t> other = MakeAttach0A(8, 20, 3);
		mismatchFrame.insert(mismatchFrame.end(), other.begin(), other.end());
		CHECK(!ShouldKeepCreateAndAttachSameTick(mismatchFrame.data(), 23, 2, mismatchFrame.data(), static_cast<uint32_t>(mismatchFrame.size())),
			"0x0A for different child slot must not pair");

		// Zero created slot must not pair
		std::vector<uint8_t> zeroSlotFrame = MakeCreate09(12, 0, 0, 0, 0);
		const std::vector<uint8_t> zeroAttach = MakeAttach0A(0, 20, 3);
		zeroSlotFrame.insert(zeroSlotFrame.end(), zeroAttach.begin(), zeroAttach.end());
		CHECK(!ShouldKeepCreateAndAttachSameTick(zeroSlotFrame.data(), 23, 2, zeroSlotFrame.data(), static_cast<uint32_t>(zeroSlotFrame.size())),
			"slot 0 must not pair");

		// Non-0x0A next message must not pair
		std::vector<uint8_t> stateFrame = MakeCreate09(12, 7, 0, 0, 0);
		stateFrame.push_back(0x11);
		stateFrame.resize(30, 0);
		CHECK(!ShouldKeepCreateAndAttachSameTick(stateFrame.data(), 23, 2, stateFrame.data(), static_cast<uint32_t>(stateFrame.size())),
			"0x09 followed by 0x11 must not pair");

		// Compensated tick advance on the paired 0x0A keeps later subpackets on stock ticks
		CHECK(ShouldAdvanceTwiceAfterPairedAttach(0x20u, 0u, 0x10u),
			"rate 0x10 (1/tick) must advance twice after paired 0x0A");
		CHECK(ShouldAdvanceTwiceAfterPairedAttach(0x20u, 0u, 0x20u),
			"rate 0x20 (2/tick) at edi=2 must advance twice after paired 0x0A");
		CHECK(!ShouldAdvanceTwiceAfterPairedAttach(0x20u, 0u, 0x30u),
			"rate 0x30 (3/tick) at edi=2 must only advance once after paired 0x0A");
		CHECK(!ShouldAdvanceTwiceAfterPairedAttach(0x20u, 0xFFFFFFF0u, 0x20u),
			"ebx + rate overflow must not advance twice");
	}

	// 2. Candidate builder filtering
	{
		const int32_t cx = 1000 << 16, cz = 1200 << 16;
		CHECK(IsCandidatePadBuilder(kUnitAliveFlag, 0.0f, kUnitDefBuilderFlag, cx, cz, cx, cz),
			"alive finished builder at child pos must qualify");
		CHECK(!IsCandidatePadBuilder(0u, 0.0f, kUnitDefBuilderFlag, cx, cz, cx, cz),
			"dead unit must not qualify");
		CHECK(!IsCandidatePadBuilder(kUnitAliveFlag, 0.5f, kUnitDefBuilderFlag, cx, cz, cx, cz),
			"unfinished builder must not qualify");
		CHECK(!IsCandidatePadBuilder(kUnitAliveFlag, 0.0f, 0u, cx, cz, cx, cz),
			"non-builder must not qualify");
		CHECK(!IsCandidatePadBuilder(kUnitAliveFlag, 0.0f, kUnitDefBuilderFlag, cx + (300 << 16), cz, cx, cz),
			"distant builder must not qualify");
	}

	// 3. Pad piece position matching and tie-breaking
	{
		uint64_t s0 = 0, s1 = 0;
		CHECK(IsFactoryPadPositionMatch(500 << 16, 10 << 16, 600 << 16, 500 << 16, 10 << 16, 600 << 16, s0) && s0 == 0,
			"exact piece match must yield score 0");
		CHECK(IsFactoryPadPositionMatch((502 << 16), (26 << 16), (598 << 16), 500 << 16, 10 << 16, 600 << 16, s1),
			"within 2px horizontal and 16px vertical tolerance must match");
		CHECK(!IsFactoryPadPositionMatch((503 << 16), (10 << 16), (600 << 16), 500 << 16, 10 << 16, 600 << 16, s1),
			"3px horizontal offset must not match");
		CHECK(!IsFactoryPadPositionMatch((500 << 16), (27 << 16), (600 << 16), 500 << 16, 10 << 16, 600 << 16, s1),
			"17px vertical offset must not match");
		CHECK(IsBetterPadPiece(true, 0, 0, 0, 3),
			"non-zero pad piece must beat root base piece 0 on exact tie");
		CHECK(!IsBetterPadPiece(true, 0, 3, 0, 0),
			"root base piece 0 must not beat non-zero pad piece on tie");
		CHECK(IsBetterPadPiece(true, 100, 3, 50, 0),
			"strictly closer score must always win");
	}
}

#ifdef FACTORY_PAD_FACING_EXE_TEST

#include <windows.h>
#include <deque>
#include <map>
#include <string>

#include "../config.h"
#include "exe_image.h"
#include "../FactoryPadFacing.h"
#include "../NetTransportGuard.h"
#include "../iddrawsurface.h"
#include "../tamem.h"
#if HARDWARE_RENDERER_ENABLE
#include "../ModelCapture.h"
static int g_forgetPoseCalls = 0;
static const void* g_lastForgottenObject = nullptr;
namespace ModelCapture
{
	void ForgetPoseHistory(const void* object)
	{
		++g_forgetPoseCalls;
		g_lastForgottenObject = object;
	}
}
#endif

typedef std::vector<BYTE> Bytes;
using ExeImage::Replace;

const unsigned int* PacketSizeTable = reinterpret_cast<const unsigned int*>(0x512AD8);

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

static const DWORD kMain = 0x00511DE8u, kQueue = 0x0051E300u;
static std::map<void*, void*> g_blocks;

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
	void* const moved = Block(size);
	Release(block);
	return moved;
}
static void* __cdecl Calloc(size_t n, size_t size) { return calloc(n, size); }
static void __cdecl CFree(void* p) { free(p); }
static void __cdecl Print(const char*, ...) {}
static void __stdcall Statistics(DWORD, DWORD, DWORD) {}
static int __cdecl Ticks() { return 0; }
static void __stdcall Nothing() {}
static void __stdcall StubUnlinkSortBucket(void*) {}
static void __stdcall StubLinkSortBucket(void*) {}
static void __stdcall StubClearOrders(int) {}
static void __stdcall StubDeselect(int) {}
static int g_adjustAltitudeCalls = 0;
static uint16_t g_adjustAltitudeSeenTurnY = 0xFFFFu;
static void __stdcall StubAdjustAltitude(UnitStruct* u)
{
	++g_adjustAltitudeCalls;
	g_adjustAltitudeSeenTurnY = u ? u->Turn.Y : 0xFFFFu;
	// Simulate 0x48A870 rewriting altitude (+0x6E) to prove matching already ran on the raw 0x09 position.
	if (u)
	{
		const int32_t alteredY = 999 << 16;
		std::memcpy(&u->ZPos__, &alteredY, 4);
	}
}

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

static TAdynmemStruct* TA() { return *reinterpret_cast<TAdynmemStruct**>(kMain); }

static bool MapExe(const char* path)
{
	if (!ExeImage::Map(path))
		return false;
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
	// Minimal stubs for AttachUnit_Apply's sort-bucket and order-clear side calls
	Replace(0x47CB00, &StubUnlinkSortBucket);
	Replace(0x47CB40, &StubLinkSortBucket);
	Replace(0x4384A0, &StubClearOrders);
	Replace(0x48C9B0, &StubDeselect);
	Replace(0x48A870, &StubAdjustAltitude);
	return true;
}

static void ResetNet(DWORD gameTime)
{
	g_network.clear();
	if (!TA())
	{
		*reinterpret_cast<BYTE**>(kMain) = static_cast<BYTE*>(VirtualAlloc(nullptr, 0x60000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
		reinterpret_cast<void (__stdcall*)(BYTE*)>(0x451FD0)(reinterpret_cast<BYTE*>(TA()) + 0x12EF);
		*reinterpret_cast<void**>(0x5129F8) = Block(0x6D60);
	}
	Release(TA()->PacketBuffer_p);
	TA()->PacketBuffer_p = static_cast<char*>(Block(0x2000));
	TA()->PacketBufferSize = 0x2000;
	TA()->WorkStatusMask = 1;
	TA()->GameTime = static_cast<int>(gameTime);
	BYTE* const row = reinterpret_cast<BYTE*>(TA()->Players);
	*reinterpret_cast<DWORD*>(row) = 1;
	*reinterpret_cast<DWORD*>(row + 4) = 77;
	row[0x73] = 1;
	*reinterpret_cast<DWORD*>(0x512A00) = 0;
	*reinterpret_cast<int*>(0x506DBC) = 1;
	BYTE* const queue = reinterpret_cast<BYTE*>(kQueue);
	std::memset(queue, 0, 0x240);
	for (int i = 0; i < 10; ++i)
		*reinterpret_cast<DWORD*>(queue + 0x20 + i * 0x34) = 0xFFFFFFFF;
	reinterpret_cast<int (__fastcall*)(void*)>(0x462ED0)(queue);
}

static Bytes MakeFrame(const std::vector<Bytes>& messages, DWORD seq)
{
	Bytes body(reinterpret_cast<const BYTE*>(&seq), reinterpret_cast<const BYTE*>(&seq) + 4);
	for (const Bytes& m : messages)
		body.insert(body.end(), m.begin(), m.end());
	Bytes frame(3, 0);
	frame[0] = 0x03;
	frame.insert(frame.end(), body.begin(), body.end());
	WORD sum = 0;
	for (size_t i = 3; i + 3 < frame.size(); ++i)
		sum = static_cast<WORD>(sum + (frame[i] ^= static_cast<BYTE>(i)));
	std::memcpy(&frame[1], &sum, 2);
	return frame;
}

static std::vector<BYTE> DrainCurrentTick()
{
	std::vector<BYTE> opcodes;
	while (reinterpret_cast<int (__stdcall*)()>(0x4534E0)())
	{
		const BYTE* const p = reinterpret_cast<const BYTE*>(TA()->PacketBuffer_p);
		opcodes.push_back(p[0]);
	}
	return opcodes;
}

static Bytes MakeUnitState11(uint16_t slot, uint8_t state, uint8_t val)
{
	return { 0x11, static_cast<BYTE>(slot & 0xFF), static_cast<BYTE>(slot >> 8), static_cast<BYTE>((state << 1) | (val & 1)) };
}

static Bytes MakeMinimal2C(uint32_t tick)
{
	Bytes m(11, 0);
	m[0] = 0x2C;
	m[1] = 11;
	m[2] = 0;
	std::memcpy(&m[3], &tick, 4);
	m[7] = 0xFF;
	m[8] = 0xFF;
	return m;
}

struct FakeModel2Parts
{
	Object3doStruct hdr;
	PrimitiveStruct parts[2];
	Model3DONode nodes[2];
};

static void InitFakeFactoryModel(FakeModel2Parts& m, int32_t padOffX, int32_t padOffY, int32_t padOffZ, uint16_t padYTurn)
{
	std::memset(&m, 0, sizeof(m));
	m.hdr.NumParts = 2;
	m.hdr.BaseObject = &m.parts[0];
	m.nodes[0].OffsetX = 0;
	m.nodes[0].OffsetY = 0;
	m.nodes[0].OffsetZ = 0;
	m.nodes[1].OffsetX = padOffX;
	m.nodes[1].OffsetY = padOffY;
	m.nodes[1].OffsetZ = padOffZ;
	m.parts[0].PrimitiveInfo = &m.nodes[0];
	m.parts[0].ParrentObject = nullptr;
	m.parts[1].PrimitiveInfo = &m.nodes[1];
	m.parts[1].ParrentObject = &m.parts[0];
	// PrimitiveStruct+0x12 (Object3do+0x34 + piece*0x36) is added to carrier->Turn.Y by 0x43E180
	m.parts[1].ZTurn = padYTurn;
}

static void SetUnitPosFx(UnitStruct& u, int32_t x, int32_t yAlt, int32_t zDepth)
{
	std::memcpy(&u.XPos__, &x, 4);
	std::memcpy(&u.ZPos__, &yAlt, 4);
	std::memcpy(&u.YPos__, &zDepth, 4);
}

static void TestAgainstExe(const char* exePath)
{
	if (!MapExe(exePath))
	{
		CHECK(false, "could not map %s", exePath);
		return;
	}

	// Capture stock bytes before installing hooks so we can verify Shutdown() restores cleanly.
	BYTE origAttach[6], origPacer[6], origCreateCall[5];
	std::memcpy(origAttach, reinterpret_cast<const void*>(0x0048ACA7u), sizeof(origAttach));
	std::memcpy(origPacer, reinterpret_cast<const void*>(0x00463A82u), sizeof(origPacer));
	std::memcpy(origCreateCall, reinterpret_cast<const void*>(0x00486306u), sizeof(origCreateCall));

	// --- Test A1: Reproduce stock bug in TotalA.exe's real 0x462F30 / 0x463790 pacer ---
	{
		ResetNet(100);
		const Bytes frame = MakeFrame({
			MakeCreate09(12, 7, 500 << 16, 0, 600 << 16),
			MakeAttach0A(7, 20, 1),
			MakeUnitState11(20, 8, 1),
			MakeMinimal2C(100)
		}, 0); // seq == 0 matches TaReplayer::sendUdp!
		g_network.push_back({ 88, frame });

		const std::vector<BYTE> t100 = DrainCurrentTick();
		CHECK(t100.size() == 1 && t100[0] == 0x09,
			"stock pacer should split 0x09 and 0x0A across ticks (got %u msgs on tick 100)",
			static_cast<unsigned>(t100.size()));

		TA()->GameTime = 101;
		const std::vector<BYTE> t101 = DrainCurrentTick();
		CHECK(t101.size() == 1 && t101[0] == 0x0A,
			"stock pacer should delay 0x0A to tick 101 (got %u msgs)",
			static_cast<unsigned>(t101.size()));
	}

	// --- Install NetTransportGuard + FactoryPadFacing together (verifies disjointness) ---
	g_log.clear();
	NetTransportGuard::Install();
	FactoryPadFacing::Install();
	for (const std::string& line : g_log)
	{
		CHECK(line.find("[FactoryPadFacing]") == std::string::npos || line.find("disabled") == std::string::npos,
			"unexpected FactoryPadFacing install failure: %s", line.c_str());
	}

#if FACTORY_PAD_FACING_PACER_ENABLE
	// --- Test A2: With pacer enabled, 0x09 + 0x0A share tick 100 and later messages keep exact stock ticks ---
	{
		ResetNet(100);
		const Bytes frame = MakeFrame({
			MakeCreate09(12, 7, 500 << 16, 0, 600 << 16),
			MakeAttach0A(7, 20, 1),
			MakeUnitState11(20, 8, 1),
			MakeMinimal2C(100)
		}, 0);
		g_network.push_back({ 88, frame });

		const std::vector<BYTE> t100 = DrainCurrentTick();
		CHECK(t100.size() == 2 && t100[0] == 0x09 && t100[1] == 0x0A,
			"patched pacer must deliver 0x09 and 0x0A together on tick 100 (got %u msgs)",
			static_cast<unsigned>(t100.size()));

		TA()->GameTime = 101;
		const std::vector<BYTE> t101 = DrainCurrentTick();
		CHECK(t101.empty(),
			"tick 101 must be empty so later messages keep their stock ticks (got %u msgs)",
			static_cast<unsigned>(t101.size()));

		TA()->GameTime = 102;
		const std::vector<BYTE> t102 = DrainCurrentTick();
		CHECK(t102.size() == 1 && t102[0] == 0x11,
			"patched pacer must keep 0x11 on its exact stock tick 102 (got %u msgs)",
			static_cast<unsigned>(t102.size()));

		TA()->GameTime = 103;
		const std::vector<BYTE> t103 = DrainCurrentTick();
		CHECK(t103.size() == 1 && t103[0] == 0x2C,
			"patched pacer must keep 0x2C on its exact stock tick 103 (got %u msgs)",
			static_cast<unsigned>(t103.size()));
	}

	// --- Test A3: Two consecutive (0x09, 0x0A) pairs keep stock ticks 100, 102, and trailing 0x11 on 104 ---
	{
		ResetNet(100);
		const Bytes frame = MakeFrame({
			MakeCreate09(12, 7, 500 << 16, 0, 600 << 16),
			MakeAttach0A(7, 20, 1),
			MakeCreate09(12, 8, 700 << 16, 0, 600 << 16),
			MakeAttach0A(8, 21, 1),
			MakeUnitState11(21, 8, 1)
		}, 0);
		g_network.push_back({ 88, frame });

		const std::vector<BYTE> t100 = DrainCurrentTick();
		CHECK(t100.size() == 2 && t100[0] == 0x09 && t100[1] == 0x0A,
			"first (0x09, 0x0A) pair must arrive together on tick 100 (got %u)", static_cast<unsigned>(t100.size()));

		TA()->GameTime = 101;
		CHECK(DrainCurrentTick().empty(), "tick 101 must remain empty between paired builds");

		TA()->GameTime = 102;
		const std::vector<BYTE> t102 = DrainCurrentTick();
		CHECK(t102.size() == 2 && t102[0] == 0x09 && t102[1] == 0x0A,
			"second (0x09, 0x0A) pair must arrive together on stock tick 102 (got %u)", static_cast<unsigned>(t102.size()));

		TA()->GameTime = 103;
		CHECK(DrainCurrentTick().empty(), "tick 103 must remain empty after second paired build");

		TA()->GameTime = 104;
		const std::vector<BYTE> t104 = DrainCurrentTick();
		CHECK(t104.size() == 1 && t104[0] == 0x11,
			"trailing 0x11 must stay on its exact stock tick 104 (got %u)", static_cast<unsigned>(t104.size()));
	}

	// --- Test A4: Non-matching 0x09 + 0x0A (different child or detach) keeps normal pacing ---
	{
		ResetNet(100);
		const Bytes frame = MakeFrame({
			MakeCreate09(12, 7, 500 << 16, 0, 600 << 16),
			MakeAttach0A(8, 20, 1)
		}, 0);
		g_network.push_back({ 88, frame });

		const std::vector<BYTE> t100 = DrainCurrentTick();
		CHECK(t100.size() == 1 && t100[0] == 0x09,
			"non-matching 0x0A must keep stock pacing (got %u on tick 100)", static_cast<unsigned>(t100.size()));
	}
#else
	// --- When FACTORY_PAD_FACING_PACER_ENABLE is 0, 0x00463A82 stays stock ---
	CHECK(std::memcmp(origPacer, reinterpret_cast<const void*>(0x00463A82u), sizeof(origPacer)) == 0,
		"0x00463A82 must remain stock when FACTORY_PAD_FACING_PACER_ENABLE is 0");
#endif

	// --- Test B: Real AttachUnit_Apply (0x48AB70) + 0x43E180 ---
	{
		static UnitStruct units[32];
		std::memset(units, 0, sizeof(units));
		TA()->BeginUnitsArray_p = units;
		TA()->EndOfUnitsArray_p = &units[31];
		TA()->UnitArraySlots = 32;

		static UnitDefStruct factoryDef = {};
		static UnitDefStruct mobileFactoryDef = {};
		static UnitDefStruct childDef = {};
		factoryDef.UnitTypeMask_0 = FactoryPadFacingCore::kUnitDefBuilderFlag;
		mobileFactoryDef.UnitTypeMask_0 = FactoryPadFacingCore::kUnitDefBuilderFlag;

		static FakeModel2Parts shipyardModel;
		InitFakeFactoryModel(shipyardModel, 0, 4 << 16, 0, 0x4000);

		static BYTE dummyMover[0x30] = {};
		static PlayerStruct remotePlayer = {};
		remotePlayer.PlayerActive = 1;
		remotePlayer.My_PlayerType = 3; // remote

		// Slot 20: south-facing shipyard (structure, Turn.Y = 0x8000, pad piece 1 ZTurn = 0x4000 -> 0xC000)
		units[20].UnitInGameIndex = 20;
		units[20].UnitSelected = UnitAlive_State | UnitStructure_State;
		units[20].UnitType = &factoryDef;
		units[20].Object3do = &shipyardModel.hdr;
		units[20].Owner_PlayerPtr0 = &remotePlayer;
		units[20].Turn.Y = 0x8000;
		units[20].Nanoframe = 0.0f;

		// Slot 7: newly created unfinished skeeter facing north (0x0000)
		static FakeModel2Parts childModel;
		InitFakeFactoryModel(childModel, 0, 0, 0, 0);
		units[7].UnitInGameIndex = 7;
		units[7].UnitSelected = UnitAlive_State;
		units[7].UnitType = &childDef;
		units[7].Object3do = &childModel.hdr;
		units[7].Owner_PlayerPtr0 = &remotePlayer;
		units[7].Nanoframe = 1.0f;
		units[7].Turn.Y = 0x0000;
		*reinterpret_cast<void**>(&units[7]) = dummyMover;

#if HARDWARE_RENDERER_ENABLE
		g_forgetPoseCalls = 0;
		g_lastForgottenObject = nullptr;
#endif
		Bytes attachPkt = MakeAttach0A(7, 20, 1, 1);
		reinterpret_cast<void (__stdcall*)(const BYTE*)>(0x0048AB70u)(attachPkt.data());
		CHECK(units[7].Turn.Y == 0xC000,
			"structure factory attach must set child Turn.Y to 0x8000+0x4000=0xC000 (got 0x%04X)", units[7].Turn.Y);
#if HARDWARE_RENDERER_ENABLE
		CHECK(g_forgetPoseCalls == 1 && g_lastForgottenObject == &childModel.hdr,
			"attach hook must clear HW pose history for child Object3do");
#endif

		// Slot 21: non-structure carrier (e.g. scripted attach), west-facing 0x4000 + pad 0x4000 -> 0x8000
		units[21].UnitInGameIndex = 21;
		units[21].UnitSelected = UnitAlive_State;
		units[21].UnitType = &mobileFactoryDef;
		units[21].Object3do = &shipyardModel.hdr;
		units[21].Owner_PlayerPtr0 = &remotePlayer;
		units[21].Turn.Y = 0x4000;
		units[21].Nanoframe = 0.0f;

		// Slot 8: unfinished unit attached to non-structure carrier
		units[8].UnitInGameIndex = 8;
		units[8].UnitSelected = UnitAlive_State;
		units[8].UnitType = &childDef;
		units[8].Owner_PlayerPtr0 = &remotePlayer;
		units[8].Nanoframe = 1.0f;
		units[8].Turn.Y = 0x0000;
		*reinterpret_cast<void**>(&units[8]) = dummyMover;

		Bytes mobileAttachPkt = MakeAttach0A(8, 21, 1, 1);
		reinterpret_cast<void (__stdcall*)(const BYTE*)>(0x0048AB70u)(mobileAttachPkt.data());
		CHECK(units[8].Turn.Y == 0x8000,
			"non-structure carrier attach must set child Turn.Y to 0x4000+0x4000=0x8000 (got 0x%04X)", units[8].Turn.Y);

		// Slot 9: finished unit (transport cargo / repair pad / save-game load) must keep its heading
		units[9].UnitInGameIndex = 9;
		units[9].UnitSelected = UnitAlive_State;
		units[9].UnitType = &childDef;
		units[9].Owner_PlayerPtr0 = &remotePlayer;
		units[9].Nanoframe = 0.0f;
		units[9].Turn.Y = 0x1234;
		*reinterpret_cast<void**>(&units[9]) = dummyMover;

		Bytes cargoAttachPkt = MakeAttach0A(9, 20, 1, 1);
		reinterpret_cast<void (__stdcall*)(const BYTE*)>(0x0048AB70u)(cargoAttachPkt.data());
		CHECK(units[9].Turn.Y == 0x1234,
			"finished unit attach must preserve existing Turn.Y (got 0x%04X)", units[9].Turn.Y);

		// Slot 10: hidden piece (-1 / 0xFF) must keep its heading
		units[10].UnitInGameIndex = 10;
		units[10].UnitSelected = UnitAlive_State;
		units[10].UnitType = &childDef;
		units[10].Owner_PlayerPtr0 = &remotePlayer;
		units[10].Nanoframe = 1.0f;
		units[10].Turn.Y = 0x2222;
		*reinterpret_cast<void**>(&units[10]) = dummyMover;

		Bytes hiddenAttachPkt = MakeAttach0A(10, 20, -1, 1);
		reinterpret_cast<void (__stdcall*)(const BYTE*)>(0x0048AB70u)(hiddenAttachPkt.data());
		CHECK(units[10].Turn.Y == 0x2222,
			"hidden piece (-1) attach must preserve existing Turn.Y (got 0x%04X)", units[10].Turn.Y);

		// --- Test C: Real 0x486306 redirected call (CreateFromNetwork fallback for separate-packet 0x09) ---
		TA()->Players[0].Units = &units[1];
		TA()->Players[0].UnitsAry_End = &units[30];
		SetUnitPosFx(units[20], 500 << 16, 10 << 16, 600 << 16);

		// Unattached unfinished remote mobile unit spawned right on shipyard 20's pad piece 1 (0, +4, 0)
		units[11].UnitInGameIndex = 11;
		units[11].UnitSelected = UnitAlive_State;
		units[11].UnitType = &childDef;
		units[11].cOwnerID = 0;
		units[11].Nanoframe = 1.0f;
		units[11].Turn.Y = 0x0000;
		SetUnitPosFx(units[11], 500 << 16, 14 << 16, 600 << 16);

		g_adjustAltitudeCalls = 0;
		g_adjustAltitudeSeenTurnY = 0xFFFFu;
		// Invoke the exact patched call target from 0x00486306
		const LONG rel = *reinterpret_cast<const LONG*>(0x00486307u);
		typedef void (__stdcall* AdjustFn)(UnitStruct*);
		AdjustFn patchedTarget = reinterpret_cast<AdjustFn>(0x00486306u + 5u + rel);
		patchedTarget(&units[11]);
		CHECK(g_adjustAltitudeCalls == 1, "CreateFromNetwork hook must forward to AdjustUnitAltitude");
		CHECK(g_adjustAltitudeSeenTurnY == 0x0000,
			"AdjustUnitAltitude (0x48A870) must see stock BuildAngle 0x0000 so ground altitude stays stock (saw 0x%04X)",
			g_adjustAltitudeSeenTurnY);
		CHECK(units[11].Turn.Y == 0xC000,
			"separate-packet 0x09 on factory pad must align Turn.Y to 0xC000 after 0x48A870 (got 0x%04X)", units[11].Turn.Y);

		// Unattached unfinished unit spawned away from any factory keeps BuildAngle (0)
		units[12].UnitInGameIndex = 12;
		units[12].UnitSelected = UnitAlive_State;
		units[12].UnitType = &childDef;
		units[12].cOwnerID = 0;
		units[12].Nanoframe = 1.0f;
		units[12].Turn.Y = 0x0000;
		SetUnitPosFx(units[12], 900 << 16, 10 << 16, 900 << 16);
		patchedTarget(&units[12]);
		CHECK(units[12].Turn.Y == 0x0000,
			"remote unit away from factories must keep Turn.Y 0x0000 (got 0x%04X)", units[12].Turn.Y);

		// Finished unit (e.g. promoted commander) keeps its heading even if near a factory
		units[13].UnitInGameIndex = 13;
		units[13].UnitSelected = UnitAlive_State;
		units[13].UnitType = &childDef;
		units[13].cOwnerID = 0;
		units[13].Nanoframe = 0.0f;
		units[13].Turn.Y = 0x3333;
		SetUnitPosFx(units[13], 500 << 16, 14 << 16, 600 << 16);
		patchedTarget(&units[13]);
		CHECK(units[13].Turn.Y == 0x3333,
			"finished remote unit must keep Turn.Y 0x3333 (got 0x%04X)", units[13].Turn.Y);
	}

	// --- Test D: Shutdown restores all three hook sites cleanly ---
	FactoryPadFacing::Shutdown();
	NetTransportGuard::Shutdown();
	CHECK(std::memcmp(origAttach, reinterpret_cast<const void*>(0x0048ACA7u), sizeof(origAttach)) == 0,
		"Shutdown must restore 0x0048ACA7");
	CHECK(std::memcmp(origPacer, reinterpret_cast<const void*>(0x00463A82u), sizeof(origPacer)) == 0,
		"Shutdown must restore 0x00463A82");
	CHECK(std::memcmp(origCreateCall, reinterpret_cast<const void*>(0x00486306u), sizeof(origCreateCall)) == 0,
		"Shutdown must restore 0x00486306");
}

#endif // FACTORY_PAD_FACING_EXE_TEST

#ifdef _MSC_VER
int __cdecl main(int argc, char** argv)
#else
int main(int argc, char** argv)
#endif
{
#ifdef FACTORY_PAD_FACING_EXE_TEST
	if (argc < 2)
	{
		std::puts("usage: factory_pad_facing_test.exe TotalA.exe");
		return 2;
	}
	if (argc < 3 || std::strcmp(argv[2], "child") != 0)
		return ExeImage::Child(argv[1]);
	TestCoreLogic();
	TestAgainstExe(argv[1]);
#else
	(void)argc;
	(void)argv;
	TestCoreLogic();
#endif
	if (g_failures == 0)
		std::puts("factory_pad_facing_test: OK");
	else
		std::printf("factory_pad_facing_test: %d failure(s)\n", g_failures);
	return g_failures == 0 ? 0 : 1;
}
