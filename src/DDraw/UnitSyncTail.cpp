#include "UnitSyncTail.h"

#include <windows.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

#include "CommanderInitialSyncLogic.h"
#include "FunctionPatch.h"
#include "LeBytes.h"
#include "SitePatches.h"
#include "UnitMessageGuard.h"
#include "UnitStateGuard.h"
#include "UnitStateMessage.h"
#include "UnitSyncCourse.h"
#include "UnitSyncOrder.h"
#include "UnitTail.h"
#include "iddrawsurface.h"
#include "tafunctions.h"
#include "tamem.h"

using CommanderInitialSyncLogic::ComputeGridPos;
using CommanderInitialSyncLogic::IsFixedCoordInMap;
using CommanderInitialSyncLogic::IsWorldCoordInMap;
using UnitSyncCourse::PathOf;
using UnitSyncCourse::TableOf;
using UnitSyncCourse::kHeldUpBit;
using UnitTail::Changes;
using UnitTail::Path;
using UnitTail::Right;

static_assert(offsetof(UnitStruct, XPos__) == 0x6A && offsetof(UnitStruct, ZPos__) == 0x6E &&
	offsetof(UnitStruct, YPos__) == 0x72, "UnitStruct's position moved");
static_assert(offsetof(UnitStruct, Turn) == 0x64, "UnitStruct::Turn moved");
static_assert(offsetof(UnitStruct, TransporterUnit_p) == 0x86, "UnitStruct::TransporterUnit_p moved");

namespace
{
	const DWORD kSendSite = 0x0048B903u;        // the sender's call of 0x451DF0
	const DWORD kSend = 0x00451DF0u;
	const DWORD kQueue = 0x00513000u;
	typedef int (__fastcall* FlushFn)(DWORD queue, int, int now);                   // __thiscall
	const FlushFn Flush = reinterpret_cast<FlushFn>(0x004618A0u);
	// bytes: a message as long as this goes alone. With a chat, as WeaponFiredExt's shots are, the relay would confirm it
	const int kOwnDatagram = 512;
	// 4618A0h(0) at the end of every tick: send if 6 ticks have passed. A copy steps once a message, and the reader
	// plays what is left of a datagram at once when the next one comes (0x4637C0). So with some ticks sent alone and
	// others six together the copies stood and jumped. All go alone now: but a reader without UnitSyncPace evens out
	// six at a time better, so the engine's own way stays while there is one.
	const DWORD kTickEnd = 0x00495646u;

	const DWORD kEntryAddr = 0x0048B920u;       // sub esp,24h / mov eax,[esp+2Ch]: the unit state receiver
	const DWORD kEntryLen = 7;
	const DWORD kDoneAddr = 0x0048BAC8u;        // pop edi / pop esi / pop ebp / pop ebx / add esp,24h; ret 8 follows

	const StockRange kRelied[] =
	{
		{ 0x0048B80Eu, 0x10F, 0x2AAD787Cu, "the unit state sender's end 0x48B80E" },
		{ 0x0048B205u, 0x1DC, 0xDD160C2Bu, "the full state's writer 0x48B200" },
		{ 0x0048B920u, 0x40,  0x1E47822Bu, "the unit state receiver's start 0x48B920" },
		{ 0x0048BA28u, 0x36,  0x03610F3Cu, "the unit state receiver's step 0x48BA28" },
		{ 0x0048BA99u, 0x39,  0x4944A548u, "the unit state receiver's end 0x48BA99" },
		{ 0x0048B5CAu, 0x132, 0xE11E25FBu, "the round robin's position 0x48B5CA" },
		{ 0x0044F480u, 0xE4,  0x07F73B30u, "the ground course's entry 0x44F4A0" },
		{ 0x0044F5C0u, 0x89,  0x6C247BE4u, "the ground course's reader 0x44F5C0" },
		{ 0x0049563Fu, 0x0C,  0x669B0A87u, "the tick's last send 0x49563F" },
	};

	typedef void (__stdcall* SendFn)(DWORD from, const void* message, int bytes);
	const SendFn Send = reinterpret_cast<SendFn>(kSend);
	typedef void (__stdcall* UnitCall)(UnitStruct*);
	const UnitCall UnitStep   = reinterpret_cast<UnitCall>(0x0048A870u);            // fits it to the ground
	const UnitCall LeaveCells = reinterpret_cast<UnitCall>(0x0047D0E0u);
	const UnitCall TakeCells  = reinterpret_cast<UnitCall>(0x0047CC30u);
	const UnitCall See        = reinterpret_cast<UnitCall>(0x004827B0u);

	const unsigned kMostBytes = UnitSyncOrder::kMostBytes;
	const unsigned kMostNowBits = 400 * 8;          // of the tail, for this tick's changes,
	const unsigned kMostHeldUpBits = 200 * 8;       // and of those for the units held up or free again
	const unsigned kMostChangeBits = 640 * 8;       // with the last tick's; the rest is the list's, for players without this
	// Kept free for units put right: those whose turn it is, and more after an order to a whole army
	const unsigned kTurnBytes = 64, kOwedBytes = 17;
	// The list's, for its aircraft: only there are they told where to
	const unsigned kListBytes = 100, kAircraftBytes = 20, kMostListBytes = 560;
	const int kAirPlaceAgain = 60;                  // ticks: an aircraft in a fight may have a goal and drop it in one step, untold

	int& Fixed(unsigned short& fraction) { return *reinterpret_cast<int*>(&fraction); }
	int Fixed(const unsigned short& fraction) { return *reinterpret_cast<const int*>(&fraction); }

	const int kUnsaid = -1;             // in place of Said::heldUp and the points of Said::path, which no unit's own are like

	// What is said of a unit of this machine's.
	struct Said
	{
		short type = 0;                 // 0: none that moves by itself
		bool ground = false;
		bool owed = false;              // its copies are not where it is: it was told late, or put there
		bool astray = false;            // they may be anywhere: it was put there
		bool moved = false;             // since its place was said last
		bool waits = false;             // an aircraft with something new, and the list had no room for it
		int heldUp = kUnsaid;
		Path path;
		const void* course = NULL;
		int x = 0, z = 0;               // 16.16, after the last tick
		int right = 0;                  // the tick its place was said last

		Said() { path.points = kUnsaid; }
	};

	struct Block
	{
		const UnitStruct* first;
		int now;                        // GameTime when it was last used
		std::vector<Said> said;
		Changes changes;                // of the tick `now`
		unsigned nextHeldUp, nextPath, nextTurn, nextAir;
		unsigned nextRight[2];          // ground units, aircraft
		UnitTail::Heard heard;          // of this player's, where he is another machine's
	};
	Block g_blocks[10];

	// Between Begin and the call that sends the message: whose it is, and its tail so far
	Block* g_sending;
	UnitTail::Writer g_written;
	int g_turn = -1, g_airTurn = -1;    // the slots whose places are said in turn
	// Between a message's start and its end
	const PlayerStruct* g_reading;
	UnitTail::Tail g_read;

	SitePatches g_patches;

	Block* BlockOf(const TAdynmemStruct* ta, const PlayerStruct* player)
	{
		if (player < ta->Players || player >= ta->Players + _countof(g_blocks) || !player->Units || player->UnitsAry_End < player->Units)
			return NULL;
		Block& block = g_blocks[player - ta->Players];
		const std::size_t slots = player->UnitsAry_End - player->Units + 1;
		if (block.first != player->Units || block.said.size() != slots || ta->GameTime < block.now)     // a new game
		{
			block = Block();
			block.first = player->Units;
			block.said.resize(slots);
		}
		return &block;
	}

	// Whether another player reads only the engine's part: he has sent no tail either. That is everyone until his first message
	// with a unit in it: if he gives no order, until the round robin comes by.
	bool OlderReads(const TAdynmemStruct* ta)
	{
		for (int i = 0; i < static_cast<int>(_countof(g_blocks)); ++i)
		{
			const PlayerStruct& player = ta->Players[i];
			// A watcher sends none in any version, so one who has an older version is not noticed
			if (player.PlayerActive && (player.My_PlayerType == Player_RemoteHuman || player.My_PlayerType == Player_RemoteAI) &&
				!(player.PlayerInfo && (player.PlayerInfo->PropertyMask & WATCH)))
			{
				const Block* const block = BlockOf(ta, &player);
				if (block && !block->heard.Any())
					return true;
			}
		}
		return false;
	}

	// A unit that moves by itself, not one that is carried, or stands on its factory's pad.
	bool Moves(const UnitStruct& unit)
	{
		return (unit.UnitSelected & UnitAlive_State) && !(unit.UnitSelected & UnitDying_State) && unit.UnitID != 0 &&
			unit.Mover && unit.Mover->MoveCourse && unit.UnitType && !unit.TransporterUnit_p;
	}

	UnitTail::Place PlaceOf(const PlayerStruct& player, int slot)
	{
		UnitTail::Place place = { 0, 0 };
		if (slot < player.UnitsAry_End - player.Units + 1)
		{
			place.x = Fixed(player.Units[slot].XPos__) >> 16;
			place.z = Fixed(player.Units[slot].YPos__) >> 16;
		}
		return place;
	}

	// ------------------------------------------------------------------------------------------------ the sender

	int HeldUpNow(const UnitStruct& unit) { return (unit.Mover->Flags & kHeldUpBit) != 0; }

	// Gives `tell` the slots, from the one on that had no room the last time. Those it refuses go first the next time.
	template <class Tell>
	void InTurn(const std::vector<int>& slots, unsigned& next, const Tell& tell)
	{
		const std::size_t from = std::lower_bound(slots.begin(), slots.end(), static_cast<int>(next)) - slots.begin();
		bool full = false;
		for (std::size_t i = 0; i < slots.size(); ++i)
		{
			const int slot = slots[from + i < slots.size() ? from + i : from + i - slots.size()];
			if (!tell(slot) && !full)
			{
				full = true;
				next = slot;
			}
		}
	}

	template <class T>
	void SortBySlot(std::vector<T>& units)
	{
		std::sort(units.begin(), units.end(), [](const T& a, const T& b) { return a.slot < b.slot; });
	}

	// Leaves in block.changes what the copies have to be told for this tick's step. Returns how many units are owed their place.
	unsigned Look(const PlayerStruct& player, Block& block)
	{
		const unsigned slots = static_cast<unsigned>(block.said.size());
		static std::vector<int> heldUp, paths;
		heldUp.clear();
		paths.clear();
		unsigned owed = 0;
		for (unsigned slot = 0; slot < slots; ++slot)
		{
			const UnitStruct& unit = player.Units[slot];
			Said& said = block.said[slot];
			if (!Moves(unit) || unit.Nanoframe != 0)
			{
				said.type = 0;
				continue;
			}
			const int x = Fixed(unit.XPos__), z = Fixed(unit.YPos__);
			if (said.type != unit.UnitID || said.course != unit.Mover->MoveCourse)
			{
				said = Said();
				said.type = unit.UnitID;
				said.course = unit.Mover->MoveCourse;
				said.ground = TableOf(said.course) == UnitSyncCourse::kOwnGround;
				said.owed = said.astray = said.moved = true;
			}
			else if (x != said.x || z != said.z)
			{
				said.moved = true;
				// Not by its own step, which goes no further than its speed; that is halved behind it when a cell is refused
				const double wentX = static_cast<double>(x) - said.x, wentZ = static_cast<double>(z) - said.z;
				const double most = 2.0 * unit.Mover->Speed + 0x10000;
				if (said.ground && wentX * wentX + wentZ * wentZ > most * most)
					said.owed = said.astray = true;
			}
			said.x = x;
			said.z = z;
			owed += said.owed;
			if (!said.ground)
				continue;
			const bool turn = slot == static_cast<unsigned>(g_turn);
			if (turn || HeldUpNow(unit) != said.heldUp)
				heldUp.push_back(slot);
			if (turn || !(PathOf(said.course) == said.path))
				paths.push_back(slot);
		}

		// Each in turn, as many as there is room for
		unsigned bits = 64;
		InTurn(heldUp, block.nextHeldUp, [&](int slot)
		{
			Said& said = block.said[slot];
			if (bits + 12 > kMostHeldUpBits)
			{
				said.owed = true;
				return false;
			}
			bits += 12;
			said.heldUp = HeldUpNow(player.Units[slot]);
			block.changes.heldUp.push_back({ slot, said.heldUp != 0 });
			return true;
		});
		static UnitTail::Writer w;
		InTurn(paths, block.nextPath, [&](int slot)
		{
			Said& said = block.said[slot];
			// In its turn too: that is what puts a copy right that is far off for messages lost
			const UnitTail::NewPath change = { slot, PathOf(said.course), said.astray || slot == g_turn };
			const UnitTail::Place place = PlaceOf(player, slot);
			w.Clear();
			UnitTail::PutPath(w, change, place.x, place.z);
			if (bits + w.Bits() + 12 > kMostNowBits)
			{
				said.owed = true;
				return false;
			}
			bits += w.Bits() + 12;
			block.changes.paths.push_back(change);
			said.path = change.path;
			return true;
		});
		SortBySlot(block.changes.heldUp);
		SortBySlot(block.changes.paths);
		return owed;
	}

	// The next unit after `next`, round the slots, that `has` is true of: `next` from now on. -1 if there is none.
	template <class Has>
	int NextAfter(unsigned& next, const PlayerStruct& player, const Block& block, const Has& has)
	{
		const unsigned slots = static_cast<unsigned>(block.said.size());
		for (unsigned i = 1; i <= slots; ++i)
		{
			const unsigned slot = (next + i) % slots;
			const Said& said = block.said[slot];
			if (said.type && said.moved && has(said) && Moves(player.Units[slot]))
				return static_cast<int>(next = slot);
		}
		return -1;
	}

	bool ToldAll(const UnitStruct& unit, const Said& said)
	{
		return said.type && (!said.ground ? !said.waits : HeldUpNow(unit) == said.heldUp && PathOf(said.course) == said.path);
	}

	// Its place, if it is one that a copy can be put to.
	bool RightOf(const TAdynmemStruct* ta, const UnitStruct& unit, int slot, Right& right)
	{
		if (!Moves(unit) || !IsWorldCoordInMap(unit.XPos, unit.YPos, ta->MapSizeX, ta->MapSizeY))
			return false;
		right.slot = slot;
		right.air = (unit.UnitType->UnitTypeMask_0 & canfly) != 0;
		right.x = Fixed(unit.XPos__);
		right.z = Fixed(unit.YPos__);
		right.heading = unit.Turn.Y;
		right.speed = static_cast<int>(unit.Mover->Speed);
		right.height = Fixed(unit.ZPos__);
		right.pitch = unit.Turn.X;
		right.roll = unit.Turn.Z;
		right.velX = unit.Mover->Velocity[0];
		right.velY = unit.Mover->Velocity[1];
		right.velZ = unit.Mover->Velocity[2];
		return true;
	}

	// The tick's changes go without a tail after all: they are said again in the next one.
	void Unsay(Block& block)
	{
		for (const UnitTail::HeldUp& unit : block.changes.heldUp)
			block.said[unit.slot].heldUp = kUnsaid;
		for (const UnitTail::NewPath& unit : block.changes.paths)
			block.said[unit.slot].path.points = kUnsaid;
	}

	// In place of the tick's last call of 0x4618A0.
	int __fastcall EndTick(DWORD queue, int, int)
	{
		return Flush(queue, 0, !OlderReads(*TAmainStruct_PtrPtr));
	}

	// In place of the sender's call of 0x451DF0.
	void __stdcall SendWithTail(DWORD from, const BYTE* message, int bytes)
	{
		static std::vector<BYTE> out;
		static std::vector<Right> rights;
		Block* const block = g_sending;
		g_sending = NULL;
		// Recorders take an empty list with anything behind it for a unit's state: none without a unit in either
		if (!block || bytes <= 13)
		{
			if (block)
				Unsay(*block);
			Send(from, message, bytes);
			return;
		}
		const TAdynmemStruct* const ta = *TAmainStruct_PtrPtr;
		const int room = (static_cast<int>(kMostBytes) - bytes) * 8 - static_cast<int>(g_written.Bits()) - 40;

		rights.clear();
		Right right = {};
		int bits = 0;
		const auto add = [&](int slot)
		{
			if (!RightOf(ta, block->first[slot], slot, right))
				return true;
			const int more = right.air ? UnitTail::kAirRightBits : UnitTail::kGroundRightBits;
			if (bits + more > room)
				return false;
			bits += more;
			rights.push_back(right);
			block->said[slot].owed = block->said[slot].astray = block->said[slot].moved = false;
			block->said[slot].right = block->now;
			return true;
		};
		if (g_turn >= 0)
			add(g_turn);
		if (g_airTurn >= 0 && g_airTurn != g_turn)
			add(g_airTurn);
		const unsigned slots = static_cast<unsigned>(block->said.size());
		// Aircraft first: a copy of one goes off five times as fast
		for (int air = 1; air >= 0; --air)
			for (unsigned i = 0; i < slots; ++i)
			{
				const unsigned slot = (block->nextRight[air] + i) % slots;
				const Said& said = block->said[slot];
				if (said.owed && said.ground != (air != 0) && ToldAll(block->first[slot], said) && !add(slot))
				{
					block->nextRight[air] = slot;
					break;
				}
			}
		SortBySlot(rights);
		UnitTail::PutRights(g_written, rights);

		out.assign(message, message + bytes);
		out.insert(out.end(), g_written.Bytes().begin(), g_written.Bytes().end());
		if ((out.size() & 0xFF) == 0x0B)        // a recorder takes such a message for one of 11 bytes
			out.push_back(0);
		if (out.size() > kMostBytes)
		{
			Unsay(*block);
			Send(from, message, bytes);
			return;
		}
		LeBytes::Write16(&out[1], static_cast<std::uint32_t>(out.size()));
		const bool alone = out.size() >= kOwnDatagram && !OlderReads(ta);
		if (alone)
			Flush(kQueue, 0, 1);
		Send(from, &out[0], static_cast<int>(out.size()));
		if (alone)
			Flush(kQueue, 0, 1);
	}

	// ---------------------------------------------------------------------------------------------- the receiver

	// As 0x44F5C0 reads them from an entry.
	void Tell(const PlayerStruct& player, const Changes& changes)
	{
		const int slots = static_cast<int>(player.UnitsAry_End - player.Units) + 1;
		const auto courseOf = [&](int slot) -> GroundCourseCopyStruct*
		{
			if (slot >= slots || !(player.Units[slot].UnitSelected & UnitAlive_State) || !player.Units[slot].Mover)
				return NULL;
			GroundCourseCopyStruct* const course = static_cast<GroundCourseCopyStruct*>(player.Units[slot].Mover->MoveCourse);
			return course && TableOf(course) == UnitSyncCourse::kCopyGround ? course : NULL;
		};
		for (const UnitTail::HeldUp& unit : changes.heldUp)
			if (courseOf(unit.slot))
			{
				UnitMoverStruct& mover = *player.Units[unit.slot].Mover;
				mover.Flags = static_cast<BYTE>((mover.Flags & ~kHeldUpBit) | (unit.held ? kHeldUpBit : 0));
			}
		for (const UnitTail::NewPath& unit : changes.paths)
			if (GroundCourseCopyStruct* const course = courseOf(unit.slot))
			{
				course->PointCount = unit.path.points;
				for (int i = 0; i < unit.path.points; ++i)
				{
					course->Points[i][0] = unit.path.x[i];
					course->Points[i][1] = unit.path.z[i];
				}
			}
	}

	// A message, before the engine reads any of it. Nonzero: it is dropped.
	int __stdcall Begun(const PlayerStruct* player, const BYTE* message)
	{
		const TAdynmemStruct* const ta = *TAmainStruct_PtrPtr;
		g_reading = NULL;
		Block* const block = BlockOf(ta, player);
		if (!block)
			return 0;
		block->now = ta->GameTime;
		const int tick = static_cast<int>(LeBytes::Read32(message + 3));
		int missed;
		if (!block->heard.Next(tick, missed))
			return 1;

		const std::uint32_t bytes = LeBytes::Read16(message + 1);
		const std::uint32_t end = UnitStateMessage::End(message, bytes, ta->UNITINFOCount_SignificantBitsCount, UnitStateGuard::LookUpType{ ta });
		const std::uint32_t start = end ? (end + 7) / 8 : bytes;
		const bool tail = start < bytes && UnitTail::Get(message + start, bytes - start,
			[&](int slot) { return PlaceOf(*player, slot); }, g_read);
		// The steps of the messages that did not come. What only they said is lost, but for the last one's.
		for (; missed > 0; --missed)
		{
			if (missed == 1 && tail)
				Tell(*player, g_read.before);
			UnitMessageGuard::StepUnits(*player);
		}
		if (tail)                               // none from an older version, or when he has nothing to say
		{
			block->heard.WithTail(tick);
			Tell(*player, g_read.now);
			g_reading = player;
		}
		return 0;
	}

	void Put(const TAdynmemStruct* ta, UnitStruct& unit, const Right& right)
	{
		if (!Moves(unit) || right.air != ((unit.UnitType->UnitTypeMask_0 & canfly) != 0) ||
			!IsFixedCoordInMap(right.x, right.z, ta->MapSizeX, ta->MapSizeY))
			return;
		// As the round robin's reader does it, 0x48B619..0x48B6F9
		const short cellX = ComputeGridPos(right.x, unit.SizeFootX), cellZ = ComputeGridPos(right.z, unit.SizeFootZ);
		const bool otherCell = cellX != unit.XGridPos || cellZ != unit.YGridPos;
		if (otherCell)
			LeaveCells(&unit);
		Fixed(unit.XPos__) = right.x;
		Fixed(unit.YPos__) = right.z;
		if (right.air)
		{
			Fixed(unit.ZPos__) = right.height;
			unit.Turn.X = right.pitch;
			unit.Turn.Z = right.roll;
			unit.Mover->Velocity[0] = right.velX;
			unit.Mover->Velocity[1] = right.velY;
			unit.Mover->Velocity[2] = right.velZ;
		}
		if (otherCell)
		{
			unit.XGridPos = cellX;
			unit.YGridPos = cellZ;
			TakeCells(&unit);
			See(&unit);
		}
		unit.UnitSelected |= UnitTerrainConform_State;
		unit.Turn.Y = right.heading;
		unit.Mover->Speed = right.speed;
		if (!right.air)
			UnitStep(&unit);                // its slope, which its next step's speed goes by
	}

	void __cdecl Done()
	{
		const PlayerStruct* const player = g_reading;
		g_reading = NULL;
		if (!player)
			return;
		const TAdynmemStruct* const ta = *TAmainStruct_PtrPtr;
		const int slots = static_cast<int>(player->UnitsAry_End - player->Units) + 1;
		for (const Right& right : g_read.rights)
			if (right.slot < slots)
				Put(ta, player->Units[right.slot], right);
	}

	const DWORD g_receive = kEntryAddr + kEntryLen;     // push ebx
}

// The player at [esp+4], the message at [esp+8]; EAX, ECX and EDX are written before they are read.
static __declspec(naked) void EntryStub()
{
	__asm
	{
		push  dword ptr [esp + 8]
		push  dword ptr [esp + 8]
		call  Begun
		test  eax, eax
		jnz   drop
		sub   esp, 0x24
		mov   eax, [esp + 0x2C]
		jmp   dword ptr [g_receive]
	drop:
		ret   8
	}
}

static __declspec(naked) void DoneStub()
{
	__asm
	{
		call  Done
		pop   edi
		pop   esi
		pop   ebp
		pop   ebx
		add   esp, 0x24
		ret   8
	}
}

namespace UnitSyncTail
{
	Room Begin(const PlayerStruct* player, unsigned aircraft)
	{
		Room room = { 0, true };
		g_sending = NULL;
		if (!g_patches.Any())
			return room;
		const TAdynmemStruct* const ta = *TAmainStruct_PtrPtr;
		Block* const block = BlockOf(ta, player);
		if (!block)
			return room;
		// The room is the list's while someone needs it: then what was said is not said twice, and few are put right
		const bool older = OlderReads(ta), follows = block->now == ta->GameTime - 1 && !older;
		Changes before;
		std::swap(before, block->changes);
		block->now = ta->GameTime;
		// All of these is said in turn, for whatever was lost
		g_turn = NextAfter(block->nextTurn, *player, *block, [](const Said&) { return true; });
		g_airTurn = NextAfter(block->nextAir, *player, *block,
			[&](const Said& said) { return !said.ground && !said.waits && block->now - said.right >= kAirPlaceAgain; });
		const unsigned owed = Look(*player, *block);

		const unsigned most = kMostBytes - (std::min)(kListBytes + aircraft * kAircraftBytes, kMostListBytes);
		g_written.Clear();
		UnitTail::PutBoth(g_written, block->changes, follows ? &before : NULL, [&](int slot) { return PlaceOf(*player, slot); },
			(std::min)(kMostChangeBits, (most - kTurnBytes) * 8));
		g_sending = block;
		const unsigned changes = (g_written.Bits() + 7) / 8;
		room.tail = older ? changes + kTurnBytes : (std::min)(changes + kTurnBytes + owed * kOwedBytes, most);
		room.groundReads = older;
		return room;
	}

	void Aircraft(unsigned slot, bool told)
	{
		if (!g_sending || slot >= g_sending->said.size())
			return;
		Said& said = g_sending->said[slot];
		said.waits = !told;
		if (!told)
			said.owed = true;
	}

	void Install()
	{
		if (g_patches.Any())
			return;
		if (const StockRange* const changed = FirstNotStock(kRelied, _countof(kRelied)))
		{
			IDDrawSurface::OutptFmtTxt("[UnitSyncTail] DISABLED: %s is not the stock code", changed->what);
			return;
		}
		g_patches.Jump(kEntryAddr, &EntryStub);
		g_patches.Jump(kDoneAddr, &DoneStub);
		g_patches.Call(kSendSite, &SendWithTail);
		g_patches.Call(kTickEnd, &EndTick);
		if (g_patches.Placed("[UnitSyncTail]"))
			IDDrawSurface::OutptFmtTxt("[UnitSyncTail] installed at 0x%08X, 0x%08X, 0x%08X and 0x%08X, read back OK", kSendSite,
				kEntryAddr, kDoneAddr, kTickEnd);
	}

	void Shutdown()
	{
		g_patches.Remove();
	}
}
