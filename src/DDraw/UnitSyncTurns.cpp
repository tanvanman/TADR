#include "UnitSyncTurns.h"

#include <windows.h>

#include <cstddef>
#include <vector>

#include "FunctionPatch.h"
#include "SitePatches.h"
#include "UnitSyncCourse.h"
#include "UnitSyncOrder.h"
#include "UnitSyncTail.h"
#include "iddrawsurface.h"
#include "tafunctions.h"
#include "tamem.h"

using UnitSyncCourse::PathOf;
using UnitSyncCourse::kHeldUpBit;

static_assert(offsetof(PlayerStruct, UnitsIndex_Begin) == 0x6F, "PlayerStruct::UnitsIndex_Begin moved");

namespace
{
	const DWORD kListAddr = 0x0048B76Cu;    // cmp esi,[edi+6Bh] / ja 0x48B80E
	// cmp [esi+20h],42Ah / jae 462728h: a message joins those that wait in the queue as long as there are fewer bytes of
	// those, and so makes the datagram longer than that by all of its own
	const DWORD kQueueAddr = 0x00462716u;

	// All of it as the exe has it: the sender, the bit writer, and what bounds an entry and the message's end.
	const StockRange kRelied[] =
	{
		{ 0x0048B710u, 0x20D, 0x3A8E06D5u, "the unit state sender 0x48B710" },
		{ 0x00415B60u, 0x23,  0xAC5D922Au, "the bit writer's start 0x415B60" },
		{ 0x00415C10u, 0x18B, 0x74E72E93u, "the bit writer 0x415C10" },
		{ 0x0044F480u, 0xE4,  0x07F73B30u, "the ground course's entry 0x44F4A0" },
		{ 0x004908B0u, 0x8D,  0x6413A752u, "the air mover's entry 0x4908C0" },
		{ 0x0044DDC0u, 0xBD,  0xB3FB3B58u, "the air mover's entry 0x44DDC0" },
		{ 0x0044E930u, 0x81,  0x5680975Du, "the air mover's entry 0x44E930" },
		{ 0x00462710u, 0x144, 0x93CDE3EBu, "the send queue 0x462710" },
		// Not its first 5 bytes, where RepairHealthSync looks on
		{ 0x0048B205u, 0x1DC, 0xDD160C2Bu, "the full state's writer 0x48B200" },
	};

	// A mover's course. The engine's own, so called through its table.
	struct Course
	{
		void** table;

		bool OnGround() const { return UnitSyncCourse::TableOf(this) == UnitSyncCourse::kOwnGround; }
		// Something to send: 0x44F480 on the ground, 0x4908B0 in the air. It changes nothing.
		bool Dirty() { return reinterpret_cast<int (__thiscall*)(Course*)>(table[0x1C / 4])(this) != 0; }
		// 0x44F4A0, 0x4908C0. It also marks the course as sent.
		void Write(PacketBuilderStruct* message)
		{
			reinterpret_cast<void (__thiscall*)(Course*, PacketBuilderStruct*)>(table[0x20 / 4])(this, message);
		}
	};

	Course* CourseOf(const UnitStruct& unit)
	{
		return (unit.UnitSelected & UnitAlive_State) && unit.Mover ? static_cast<Course*>(unit.Mover->MoveCourse) : NULL;
	}

	// An aircraft in a fight flies to a point that moves. 0x44EA60 moves it in each step, the owner's before it is
	// written here and the copy's after it is read, so a copy flew one step ahead of it: sent as it was before the step.
	// Its height stays (0x44EA89..0x44EA99).
	const DWORD kMovingGoal = 0x004FD3F8u;

	void WriteEntry(Course* course, PacketBuilderStruct* message)
	{
		void* const goal = course->OnGround() ? NULL : reinterpret_cast<AirCourseStruct*>(course)->Goal;
		if (!goal || UnitSyncCourse::TableOf(goal) != kMovingGoal)
		{
			course->Write(message);
			return;
		}
		MovingGoalStruct& point = *static_cast<MovingGoalStruct*>(goal);
		const int x = point.X, z = point.Z;
		point.X -= point.VelX;
		point.Z -= point.VelZ;
		course->Write(message);
		point.X = x;
		point.Z = z;
	}

	struct Slot
	{
		const Course* course;               // whose path `told` is, or whose goal is to go `again`; NULL: nothing is known of the slot
		UnitTail::Path told;                // sent last
		bool again;                         // an aircraft's
		std::uint32_t waited;               // the ticks its unit was left out for
		UnitSyncOrder::Kind kind;           // this tick
	};

	// Each player's, and only of units that this machine runs. It orders what is sent, and changes none of it.
	struct Turns
	{
		std::vector<Slot> slots;
		std::uint32_t next[UnitSyncOrder::kKinds];
	};
	Turns g_turns[10];

	UnitSyncOrder::Kind KindOf(const UnitStruct& unit, Slot& slot)
	{
		Course* const course = CourseOf(unit);
		if (!course || !course->Dirty())
		{
			slot.waited = 0;
			if (slot.course != course)
				slot.course = NULL;
			return slot.course && !course->OnGround() && slot.again ? UnitSyncOrder::kAirAgain : UnitSyncOrder::kNothing;
		}
		UnitSyncOrder::Kind kind = UnitSyncOrder::kAir;
		if (course->OnGround())
			kind = (unit.Mover->Flags ^ reinterpret_cast<const GroundCourseStruct*>(course)->Flags) & kHeldUpBit ? UnitSyncOrder::kHeldUp :
				slot.course != course || !(slot.told == PathOf(course)) ? UnitSyncOrder::kPath : UnitSyncOrder::kRepeat;
		return UnitSyncOrder::WithWait(kind, slot.waited);
	}

	// In place of the engine's list, 0x48B76C..0x48B80D.
	void __cdecl WriteList(const PlayerStruct* player, PacketBuilderStruct* message)
	{
		const TAdynmemStruct* const ta = *TAmainStruct_PtrPtr;
		UnitStruct* const first = player->Units;
		if (!first || first > player->UnitsAry_End || player < ta->Players || player >= ta->Players + _countof(g_turns))
			return;
		const std::uint32_t typeBits = ta->UNITINFOCount_SignificantBitsCount;
		Turns& turns = g_turns[player - ta->Players];
		const std::uint32_t slots = static_cast<std::uint32_t>(player->UnitsAry_End - first) + 1;
		turns.slots.resize(slots);
		unsigned aircraft = 0;              // with something new to send
		for (std::uint32_t slot = 0; slot < slots; ++slot)
		{
			turns.slots[slot].kind = KindOf(first[slot], turns.slots[slot]);
			aircraft += turns.slots[slot].kind == UnitSyncOrder::kAir;
		}
		const UnitSyncTail::Room room = UnitSyncTail::Begin(player, aircraft);
		UnitSyncOrder::Fill(slots, turns.next, typeBits,
			[&](std::uint32_t slot) { return turns.slots[slot].kind; },
			[&] { return message->dword_count * 32 + message->bit_count; },
			[&](std::uint32_t slot)
			{
				const UnitStruct& unit = first[slot];
				Course* const course = CourseOf(unit);
				PacketBuilder_AppendBits(message, 0, static_cast<WORD>(unit.UnitInGameIndex) -
					static_cast<WORD>(unit.Owner_PlayerPtr0->UnitsIndex_Begin), 16);
				PacketBuilder_AppendBits(message, 0, static_cast<WORD>(unit.UnitID), typeBits);
				turns.slots[slot].course = course;
				if (course->OnGround())
					turns.slots[slot].told = PathOf(course);
				turns.slots[slot].again = turns.slots[slot].kind == UnitSyncOrder::kAir;
				turns.slots[slot].waited = 0;
				turns.slots[slot].kind = UnitSyncOrder::kNothing;
				WriteEntry(course, message);
			}, (UnitSyncOrder::kMostBytes - room.tail) * 8, room.groundReads ? 25 : 0);

		for (std::uint32_t slot = 0; slot < slots; ++slot)
		{
			const Course* const course = CourseOf(first[slot]);
			if (course && !course->OnGround())
				UnitSyncTail::Aircraft(slot, turns.slots[slot].kind != UnitSyncOrder::kAir);
		}
	}

	const DWORD g_listEnd = 0x0048B80Eu;    // the 0xFFFF that ends the list; EBX and ESI are written before they are read
	const DWORD g_queueSend = 0x00462728u;  // what waits goes first
	const DWORD g_queueOn = 0x0046271Fu;    // cmp [esi+38h],400h: nor may more than that many messages wait
	const DWORD g_mostQueued = UnitSyncOrder::kMostQueued;

	SitePatches g_patches;
}

// EDI = player, kept; the message's writer lies at [esp+0Ch].
static __declspec(naked) void ListStub()
{
	__asm
	{
		lea   eax, [esp + 0x0C]
		push  eax
		push  edi
		call  WriteList
		add   esp, 8
		jmp   dword ptr [g_listEnd]
	}
}

// ESI = the queue's channel, the message's length at [esp+1Ch]; EAX is written before it is read.
static __declspec(naked) void QueueStub()
{
	__asm
	{
		mov   eax, [esi + 0x20]
		add   eax, [esp + 0x1C]
		cmp   eax, g_mostQueued
		ja    full
		jmp   dword ptr [g_queueOn]
	full:
		jmp   dword ptr [g_queueSend]
	}
}

namespace UnitSyncTurns
{
	void Install()
	{
		if (g_patches.Any())
			return;
		if (const StockRange* const changed = FirstNotStock(kRelied, _countof(kRelied)))
		{
			IDDrawSurface::OutptFmtTxt("[UnitSyncTurns] DISABLED: %s is not the stock code", changed->what);
			return;
		}
		g_patches.Jump(kQueueAddr, &QueueStub);
		g_patches.Jump(kListAddr, &ListStub);
		if (g_patches.Placed("[UnitSyncTurns]"))
			IDDrawSurface::OutptFmtTxt("[UnitSyncTurns] installed at 0x%08X and 0x%08X, read back OK", kListAddr, kQueueAddr);
	}

	void Shutdown()
	{
		g_patches.Remove();
	}
}
