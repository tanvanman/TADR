#include "UnitStateGuard.h"

#include <windows.h>

#include <cstddef>
#include <cstring>
#include <memory>

#include "StockCode.h"
#include "hook/hook.h"
#include "iddrawsurface.h"
#include "TAbugfix.h"
#include "tamem.h"
#include "UnitStateMessage.h"

// The stubs address these with literal offsets.
static_assert(offsetof(PlayerStruct, LastUnitStateTick) == 0x18, "PlayerStruct::LastUnitStateTick moved");
static_assert(offsetof(PlayerStruct, Units) == 0x67, "PlayerStruct::Units moved");
static_assert(offsetof(PlayerStruct, UnitsAry_End) == 0x6B, "PlayerStruct::UnitsAry_End moved");
static_assert(offsetof(TAdynmemStruct, BeginUnitsArray_p) == 0x14357, "TAdynmemStruct::BeginUnitsArray_p moved");
static_assert(offsetof(TAdynmemStruct, EndOfUnitsArray_p) == 0x1435B, "TAdynmemStruct::EndOfUnitsArray_p moved");
static_assert(offsetof(UnitDefStruct, bmcode) == 0x22F, "UnitDefStruct::bmcode moved");
static_assert(offsetof(UnitDefStruct, UnitTypeMask_0) == 0x241, "UnitDefStruct::UnitTypeMask_0 moved");
static_assert(sizeof(UnitDefStruct) == 0x249, "UnitDefStruct size");
static_assert(sizeof(UnitStruct) == 0x118, "UnitStruct size");
static_assert(sizeof(PlayerStruct) == 0x14B, "PlayerStruct size");

namespace
{
	using namespace UnitStateMessage;

	// The engine's bit reader, as it lies in the receiver's frame at [esp+10h].
	struct BitCursor
	{
		const BYTE* data;
		DWORD dword;
		DWORD bit;
	};

	enum Kind
	{
		kBadBlock,
		kBadSlot,
		kBadEntry,
		kNoMover,
		kBadRoundRobin,
		kNoModel,
		kBadTarget,
		kKinds
	};

	const char* const kKindText[kKinds] =
	{
		"message dropped: sender's slots, GameTime or size",
		"rest of the list dropped: slot outside the unit array",
		"rest of the list dropped: type or length",
		"entry skipped: the unit has no mover",
		"round-robin entry dropped",
		"round-robin entry dropped: the unit has no model",
		"target dropped: outside the unit array",
	};

	unsigned g_count[kKinds] = { 0 };

	// One message is read at a time, on the thread that runs the dispatcher.
	DWORD g_limitBits = 0;
	std::uint32_t g_payloadBits = 0;
	DWORD g_entry = 0;
	bool g_listAbandoned = false;

	TAdynmemStruct* GetTA() { return *reinterpret_cast<TAdynmemStruct**>(0x00511DE8); }

	DWORD Address(const void* p) { return reinterpret_cast<DWORD>(p); }

	DWORD Position(const BitCursor* cursor) { return cursor->dword * 32 + cursor->bit; }

	// The first few of a kind leave a breadcrumb for a later crash report, the first one a log line.
	void Report(Kind kind, unsigned reason, DWORD unit, DWORD type, DWORD position)
	{
		const unsigned count = ++g_count[kind];
		if (count > 4)
			return;
		CrashTrace_RecordEvent(TRACE_CAT_2CBD, (g_entry & 0xFFFFu) | ((0x100u | (kind << 4) | reason) << 16),
			unit, type, ((position + 7) / 8 & 0xFFFFu) | (g_limitBits / 8 << 16));
		if (count == 1)
		{
			TAdynmemStruct* ta = GetTA();
			IDDrawSurface::OutptFmtTxt("[UnitStateGuard] %s (reason %u, entry %u, unit %08X in %08X..%08X, type %u, byte %u of %u, t=%d); further ones are only counted",
				kKindText[kind], reason, g_entry, unit, Address(ta->BeginUnitsArray_p), Address(ta->EndOfUnitsArray_p),
				type, (position + 7) / 8, g_limitBits / 8, ta->GameTime);
		}
	}

	struct SlotHasMover
	{
		const UnitStruct* unit;
		bool operator()(DWORD type, const TypeInfo& info) const
		{
			// Another type is created first, and gets its mover then.
			return info.moves && (unit->UnitID != type || unit->Mover != NULL);
		}
	};

	struct CarrierHasPiece
	{
		const TAdynmemStruct* ta;
		bool operator()(DWORD carrier, int piece) const { return UnitStateGuard::CarriesAt(ta->BeginUnitsArray_p[carrier], piece); }
	};

	// 0x48B960. Nonzero: drop the message.
	int __stdcall BeginMessage(const PlayerStruct* player, const BYTE* message, int gameTime)
	{
		g_listAbandoned = false;
		g_entry = 0;
		g_limitBits = 0;

		TAdynmemStruct* ta = GetTA();
		const DWORD sizeField = message[1] | (message[2] << 8);
		g_limitBits = LimitBits(sizeField, message == reinterpret_cast<const BYTE*>(ta->PacketBuffer_p)
			? ta->PacketBufferSize : 0xFFFFFFFFu);

		// The dispatcher takes a sender it does not know as an eleventh row (0x453E14).
		if (Address(player) - Address(ta->Players) >= sizeof(ta->Players))
		{
			Report(kBadBlock, 1, 0, 0, 0);
			return 1;
		}
		if (player->Units == NULL)
			return 0;       // no block: the engine leaves by itself
		if (!BlockIsGood(Address(player->Units), Address(player->UnitsAry_End), Address(ta->BeginUnitsArray_p),
			Address(ta->EndOfUnitsArray_p), sizeof(UnitStruct), gameTime, static_cast<unsigned short>(ta->PlayerUnitsNumber_Skim)))
		{
			Report(kBadBlock, 2, Address(player->Units), 0, 0);
			return 1;
		}
		if (g_limitBits < kHeaderBits + kDeltaBits)
		{
			Report(kBadBlock, 3, Address(player->Units), 0, kHeaderBits + kDeltaBits);
			return 1;
		}
		return 0;
	}

	// 0x48B985. The entry's unit, or NULL to give up the rest of the list.
	UnitStruct* __stdcall CheckEntry(const PlayerStruct* player, int delta, const BitCursor* cursor)
	{
		TAdynmemStruct* ta = GetTA();
		const DWORD unit = Address(player->Units) + static_cast<DWORD>(delta) * sizeof(UnitStruct);
		const DWORD position = Position(cursor);
		++g_entry;

		std::uint32_t type = 0;
		const Verdict verdict = CheckDirtyEntry(Reader(cursor->data, g_limitBits, position),
			ta->UNITINFOCount_SignificantBitsCount, UnitStateGuard::LookUpType{ ta }, type, g_payloadBits);
		if (UnitIndex(unit, Address(ta->BeginUnitsArray_p), Address(ta->EndOfUnitsArray_p), sizeof(UnitStruct)) == 0)
			Report(kBadSlot, verdict, unit, type, position);
		else if (verdict != Good)
			Report(kBadEntry, verdict, unit, type, position);
		else
			return reinterpret_cast<UnitStruct*>(unit);

		g_listAbandoned = true;
		return NULL;
	}

	// 0x48BA05, the unit has no mover to read the payload: step over it. It is known to fit.
	void __stdcall SkipPayload(BitCursor* cursor, const UnitStruct* unit)
	{
		const DWORD position = Position(cursor) + g_payloadBits;
		Report(kNoMover, 0, Address(unit), unit->UnitID, position);
		cursor->dword = position / 32;
		cursor->bit = position % 32;
	}

	// 0x48BA5E. Nonzero: the message ends here.
	int __stdcall EndOfList(const PlayerStruct* player, const BitCursor* cursor, int gameTime)
	{
		if (g_listAbandoned)
			return 1;

		TAdynmemStruct* ta = GetTA();
		const DWORD position = Position(cursor);
		const UnitStruct* unit = player->Units +
			static_cast<DWORD>(gameTime) % static_cast<unsigned short>(ta->PlayerUnitsNumber_Skim);
		const DWORD lastIndex = (Address(ta->EndOfUnitsArray_p) - Address(ta->BeginUnitsArray_p)) / sizeof(UnitStruct);
		bool present = false;
		Reader reader(cursor->data, g_limitBits, position);
		const Verdict verdict = CheckRoundRobin(reader, ta->UNITINFOCount_SignificantBitsCount, lastIndex,
			UnitStateGuard::LookUpType{ ta }, SlotHasMover{ unit }, CarrierHasPiece{ ta }, present);
		if (verdict == Good)
			return !present;
		Report(kBadRoundRobin, verdict, Address(unit), 0, position);
		return 1;
	}

	void __stdcall ReportNoModel(const UnitStruct* unit) { Report(kNoModel, 0, Address(unit), unit->UnitID, 0); }

	void __stdcall ReportBadTarget(DWORD unit) { Report(kBadTarget, 0, unit, 0, 0); }
}

static DWORD g_afterEntryCheck = 0x0048B966u;   // cmp eax,esi: no block, no more
static DWORD g_messageDone     = 0x0048BAC8u;   // the receiver's epilogue
static DWORD g_readType        = 0x0048B99Du;   // mov ecx,[eax+14393h]
static DWORD g_blockSweep      = 0x0048BA28u;   // the end of the list: every unit of the block steps
static DWORD g_readPayload     = 0x0048BA0Du;   // push eax: the reader, for the mover
static DWORD g_nextEntry       = 0x0048BA13u;   // push 10h: read the next delta
static DWORD g_readFlag        = 0x0048BA66u;   // mov esi,[esp+14h]
static DWORD g_modelFound      = 0x0048B4A2u;   // push 10h: read the health
static DWORD g_roundRobinDone  = 0x0048B6FCu;   // 0x48B3F0's epilogue
static DWORD g_setTarget       = 0x0044E0FCu;   // push eax: the unit, or NULL

// Replaces 0x48B960 mov eax,[edi+67h] / mov [edi+18h],ebp. EDI = player, EBP = GameTime, ESI = 0.
static __declspec(naked) void EntryStub()
{
	__asm
	{
		push  ebp
		push  dword ptr [esp + 0x14]     // [esp+10h] before the push: the message
		push  edi
		call  BeginMessage
		test  eax, eax
		jnz   drop
		mov   eax, [edi + 0x67]
		mov   [edi + 0x18], ebp
		jmp   dword ptr [g_afterEntryCheck]
	drop:
		jmp   dword ptr [g_messageDone]
	}
}

// Replaces 0x48B985..0x48B99C, which made the unit's pointer in ESI and left main in EAX. AX = delta;
// EBX, EBP and EDI are kept.
static __declspec(naked) void DirtyEntryStub()
{
	__asm
	{
		lea   edx, [esp + 0x10]
		movsx ecx, ax
		push  edx
		push  ecx
		push  edi
		call  CheckEntry
		test  eax, eax
		jz    giveUp
		mov   esi, eax
		mov   eax, dword ptr ds:[0x00511DE8]
		jmp   dword ptr [g_readType]
	giveUp:
		jmp   dword ptr [g_blockSweep]
	}
}

// Replaces 0x48BA05 mov eax,[esi] / mov ecx,[eax] / lea eax,[esp+10h]. ESI = unit.
static __declspec(naked) void MoverStub()
{
	__asm
	{
		mov   eax, [esi]
		test  eax, eax
		jz    skip
		mov   ecx, [eax]
		test  ecx, ecx
		jz    skip
		lea   eax, [esp + 0x10]
		jmp   dword ptr [g_readPayload]
	skip:
		lea   eax, [esp + 0x10]
		push  esi
		push  eax
		call  SkipPayload
		jmp   dword ptr [g_nextEntry]
	}
}

// Replaces 0x48BA5E mov ecx,[esp+18h] / mov eax,[esp+10h]. EDI = player, EBP = GameTime.
static __declspec(naked) void EndOfListStub()
{
	__asm
	{
		lea   eax, [esp + 0x10]
		push  ebp
		push  eax
		push  edi
		call  EndOfList
		test  eax, eax
		jnz   done
		mov   ecx, [esp + 0x18]
		mov   eax, [esp + 0x10]
		jmp   dword ptr [g_readFlag]
	done:
		jmp   dword ptr [g_messageDone]
	}
}

// Replaces 0x48B49C mov eax,[edi+9Eh], the model the engine then writes to. EDI = unit.
static __declspec(naked) void ModelStub()
{
	__asm
	{
		mov   eax, [edi + 0x9E]
		test  eax, eax
		jz    none
		jmp   dword ptr [g_modelFound]
	none:
		push  edi
		call  ReportNoModel
		jmp   dword ptr [g_roundRobinDone]
	}
}

// Replaces 0x44E0DE..0x44E0FB, which made the target's pointer in EAX. AX = its index, not 0; ECX and
// EDX are written before they are read again.
static __declspec(naked) void AirTargetStub()
{
	__asm
	{
		movzx eax, ax
		imul  eax, eax, 0x118
		mov   edx, dword ptr ds:[0x00511DE8]
		add   eax, [edx + 0x14357]
		cmp   eax, [edx + 0x1435B]       // the last slot
		ja    outside
		jmp   dword ptr [g_setTarget]
	outside:
		push  eax
		call  ReportBadTarget
		xor   eax, eax
		jmp   dword ptr [g_setTarget]
	}
}

namespace
{
	struct Span
	{
		DWORD addr;
		const BYTE* bytes;
		size_t len;
	};

	// 0x48B920..0x48B99C: the frame, the reader at [esp+10h], the header, the block test, the delta.
	const BYTE kReceive[] = {
		0x83, 0xEC, 0x24, 0x8B, 0x44, 0x24, 0x2C, 0x53, 0x55, 0x56, 0x57, 0x33, 0xF6, 0x6A, 0x08, 0x8D,
		0x4C, 0x24, 0x14, 0x89, 0x44, 0x24, 0x14, 0x89, 0x74, 0x24, 0x18, 0x89, 0x74, 0x24, 0x1C, 0xE8,
		0x7C, 0xA4, 0xF8, 0xFF, 0x6A, 0x10, 0x8D, 0x4C, 0x24, 0x14, 0xE8, 0x71, 0xA4, 0xF8, 0xFF, 0x6A,
		0x20, 0x8D, 0x4C, 0x24, 0x14, 0xE8, 0x66, 0xA4, 0xF8, 0xFF, 0x8B, 0xE8, 0x8B, 0x7C, 0x24, 0x38,
		0x8B, 0x47, 0x67, 0x89, 0x6F, 0x18, 0x3B, 0xC6, 0x0F, 0x84, 0x5A, 0x01, 0x00, 0x00, 0x6A, 0x10,
		0x8D, 0x4C, 0x24, 0x14, 0xE8, 0x47, 0xA4, 0xF8, 0xFF, 0x66, 0x3D, 0xFF, 0xFF, 0x0F, 0x84, 0xA5,
		0x00, 0x00, 0x00, 0xB3, 0x09, 0x0F, 0xBF, 0xC8, 0x8B, 0x57, 0x67, 0x8B, 0xC1, 0xC1, 0xE0, 0x03,
		0x2B, 0xC1, 0x8D, 0x0C, 0x80, 0xA1, 0xE8, 0x1D, 0x51, 0x00, 0x8D, 0x34, 0xCA,
	};
	// 0x48BA05..0x48BAD1: the mover's read, the next delta, the block's step, the flag, the round
	// robin's slot and the epilogue.
	const BYTE kReceiveEnd[] = {
		0x8B, 0x06, 0x8B, 0x08, 0x8D, 0x44, 0x24, 0x10, 0x50, 0x8B, 0x11, 0xFF, 0x52, 0x24, 0x6A, 0x10,
		0x8D, 0x4C, 0x24, 0x14, 0xE8, 0xA2, 0xA3, 0xF8, 0xFF, 0x66, 0x3D, 0xFF, 0xFF, 0x0F, 0x85, 0x5D,
		0xFF, 0xFF, 0xFF, 0x8B, 0x77, 0x67, 0x8B, 0x47, 0x6B, 0x3B, 0xF0, 0x77, 0x2C, 0xBB, 0x00, 0x00,
		0x00, 0x10, 0x85, 0x9E, 0x10, 0x01, 0x00, 0x00, 0x74, 0x12, 0x8B, 0x0E, 0x85, 0xC9, 0x74, 0x0C,
		0x56, 0xE8, 0xD5, 0x22, 0xFB, 0xFF, 0x56, 0xE8, 0x1F, 0xEE, 0xFF, 0xFF, 0x8B, 0x47, 0x6B, 0x81,
		0xC6, 0x18, 0x01, 0x00, 0x00, 0x3B, 0xF0, 0x76, 0xD9, 0x8B, 0x4C, 0x24, 0x18, 0x8B, 0x44, 0x24,
		0x10, 0x8B, 0x74, 0x24, 0x14, 0xBA, 0x01, 0x00, 0x00, 0x00, 0xD3, 0xE2, 0x8B, 0x04, 0xB0, 0x23,
		0xC2, 0xF7, 0xD8, 0x1B, 0xC0, 0xF7, 0xD8, 0x41, 0x83, 0xF9, 0x20, 0x89, 0x4C, 0x24, 0x18, 0x75,
		0x0F, 0x8B, 0xCE, 0xC7, 0x44, 0x24, 0x18, 0x00, 0x00, 0x00, 0x00, 0x41, 0x89, 0x4C, 0x24, 0x14,
		0x85, 0xC0, 0x74, 0x2F, 0x8B, 0x15, 0xE8, 0x1D, 0x51, 0x00, 0x33, 0xC9, 0x8B, 0xC5, 0x66, 0x8B,
		0x8A, 0xE6, 0x7E, 0x03, 0x00, 0x99, 0xF7, 0xF9, 0x8B, 0x4F, 0x67, 0x8B, 0xC2, 0xC1, 0xE0, 0x03,
		0x2B, 0xC2, 0x8D, 0x04, 0x80, 0x8D, 0x14, 0xC1, 0x8D, 0x44, 0x24, 0x10, 0x52, 0x50, 0xE8, 0x28,
		0xF9, 0xFF, 0xFF, 0x5F, 0x5E, 0x5D, 0x5B, 0x83, 0xC4, 0x24, 0xC2, 0x08, 0x00,
	};
	// 0x48B49C..0x48B4AD and 0x48B6FC..0x48B705, in 0x48B3F0: the write to the model; the epilogue.
	const BYTE kRoundRobinModel[] = {
		0x8B, 0x87, 0x9E, 0x00, 0x00, 0x00, 0x6A, 0x10, 0x8B, 0xCE, 0x89, 0x68, 0x10, 0xE8, 0x12, 0xA9,
		0xF8, 0xFF,
	};
	const BYTE kRoundRobinEnd[] = {
		0x5F, 0x5E, 0x5D, 0x5B, 0x83, 0xC4, 0x20, 0xC2, 0x08, 0x00,
	};
	// 0x44E0D0..0x44E103, in 0x44E080: the target's index, its pointer, the reference set to it.
	const BYTE kAirTarget[] = {
		0xE8, 0xEB, 0x7C, 0xFC, 0xFF, 0x66, 0x3B, 0xC5, 0x75, 0x04, 0x33, 0xC0, 0xEB, 0x1E, 0x8B, 0x15,
		0xE8, 0x1D, 0x51, 0x00, 0x25, 0xFF, 0xFF, 0x00, 0x00, 0x8B, 0xC8, 0xC1, 0xE0, 0x03, 0x2B, 0xC1,
		0x8D, 0x0C, 0x80, 0x8B, 0x82, 0x57, 0x43, 0x01, 0x00, 0x8D, 0x04, 0xC8, 0x50, 0x8B, 0xCB, 0xE8,
		0x8C, 0xB5, 0x03, 0x00,
	};
	// 0x43DC59..0x43DC6C and 0x4862CF..0x4862D7: which payload a mover reads, and who has a mover.
	const BYTE kAirOrGround[] = {
		0x8B, 0x87, 0x92, 0x00, 0x00, 0x00, 0x8B, 0x88, 0x41, 0x02, 0x00, 0x00, 0xC1, 0xE9, 0x0B, 0xF6,
		0xC1, 0x01, 0x74, 0x23,
	};
	const BYTE kHasMover[] = {
		0x80, 0xBF, 0x2F, 0x02, 0x00, 0x00, 0x01, 0x75, 0x2D,
	};

	const Span kSpans[] =
	{
		{ 0x0048B920u, kReceive,         sizeof(kReceive) },
		{ 0x0048BA05u, kReceiveEnd,      sizeof(kReceiveEnd) },
		{ 0x0048B49Cu, kRoundRobinModel, sizeof(kRoundRobinModel) },
		{ 0x0048B6FCu, kRoundRobinEnd,   sizeof(kRoundRobinEnd) },
		{ 0x0044E0D0u, kAirTarget,       sizeof(kAirTarget) },
		{ 0x0043DC59u, kAirOrGround,     sizeof(kAirOrGround) },
		{ 0x004862CFu, kHasMover,        sizeof(kHasMover) },
	};

	struct Splice
	{
		DWORD addr;
		DWORD len;         // whole instructions
		void (*stub)();
	};

	const Splice kSplices[] =
	{
		{ 0x0048B960u, 6, EntryStub },
		{ 0x0048B985u, 6, DirtyEntryStub },
		{ 0x0048BA05u, 8, MoverStub },
		{ 0x0048BA5Eu, 8, EndOfListStub },
		{ 0x0048B49Cu, 6, ModelStub },
		{ 0x0044E0DEu, 6, AirTargetStub },
	};
	const size_t kSpliceCount = sizeof(kSplices) / sizeof(kSplices[0]);

	bool g_installed = false;
	std::unique_ptr<SingleHook> g_hooks[kSpliceCount];

	void RemoveHooks()
	{
		for (std::unique_ptr<SingleHook>& hook : g_hooks)
			hook.reset();
	}
}

namespace UnitStateGuard
{
	UnitStateMessage::TypeInfo LookUpType::operator()(std::uint32_t type) const
	{
		UnitStateMessage::TypeInfo info = { type != 0 && type < ta->UNITINFOCount, false, false };
		if (info.valid)
		{
			const UnitDefStruct& def = ta->UnitDef[type];
			info.moves = def.bmcode == 1;
			info.air = (def.UnitTypeMask_0 & canfly) != 0;
		}
		return info;
	}

	bool CarriesAt(const UnitStruct& carrier, int piece)
	{
		return !(carrier.UnitSelected & UnitAlive_State) ||
			(carrier.Object3do != NULL && piece >= -1 && piece < carrier.Object3do->NumParts);
	}

	void Install()
	{
		if (g_installed)
			return;

		for (const Span& span : kSpans)
		{
			if (std::memcmp(reinterpret_cast<const void*>(span.addr), span.bytes, span.len) != 0)
			{
				IDDrawSurface::OutptFmtTxt("[UnitStateGuard] DISABLED: unexpected TotalA.exe bytes in 0x%08X..0x%08X",
					span.addr, span.addr + static_cast<DWORD>(span.len));
				return;
			}
		}

		for (size_t i = 0; i < kSpliceCount; ++i)
		{
			const Splice& splice = kSplices[i];
			if (!StockCode::Jump(g_hooks[i], splice.addr, splice.len, splice.stub))
			{
				RemoveHooks();
				IDDrawSurface::OutptFmtTxt("[UnitStateGuard] DISABLED: the splice at 0x%08X did not read back; all restored", splice.addr);
				return;
			}
		}

		g_installed = true;
		IDDrawSurface::OutptFmtTxt("[UnitStateGuard] installed: %u splices, read back OK", static_cast<unsigned>(kSpliceCount));
	}

	void Shutdown()
	{
		RemoveHooks();
		g_installed = false;
	}
}
