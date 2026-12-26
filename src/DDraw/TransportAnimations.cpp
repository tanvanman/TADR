#include "TransportAnimations.h"
#include "config.h"

#if TRANSPORT_ANIMATIONS_ENABLE

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <vector>

#include "ChatHijackIds.h"
#include "PacketChatRouter.h"
#include "TenPlayerReplay.h"
#include "iddrawsurface.h"
#include "tafunctions.h"

namespace
{
	constexpr unsigned kMaxPieces = 512;
	constexpr unsigned kMaxCarriedDraw = 64;
	constexpr unsigned kPacketsPerTick = 4; // 260 B/tick ceiling (4 * 65-byte pose frames)
	constexpr int kSampleInterval = 2;
	constexpr int kFirstRefresh = 6;
	constexpr int kSecondRefresh = 12;
	constexpr int kMaxTrackTicks = 300;
	constexpr int kIdleRetireTicks = 60;
	constexpr int kReceiveRetireTicks = 30;
	constexpr int kMaxBlendTicks = 5;
	constexpr int kReleaseMaxAge = 2;
	constexpr size_t kMaxPendingReleases = 64;
	constexpr uint8_t kPoseMask = 0x7f;
	constexpr unsigned kAlive = 0x10000000;
	constexpr unsigned kDying = 0x4000;
	constexpr int32_t kMinReleaseHeight = -512 * 65536;
	constexpr int32_t kMaxReleaseHeight = 2048 * 65536;

	// Bits 0..2: XYZ translation, bits 3..5: XYZ turn, bit 6: visibility.
	// Values use native 16.16 fixed-point translations and 16-bit turns.
	#pragma pack(push, 1)
	struct Pose
	{
		int32_t move[3];
		uint16_t turn[3];
		uint8_t visible;
	};

	struct PieceSample
	{
		uint16_t piece;
		uint8_t mask;
		Pose pose;
	};

	struct PoseFramePacket
	{
		uint8_t chat, empty, id, size;
		uint16_t slot, type;
		int32_t tick;
		uint16_t fragment, fragments;
		uint8_t records[48];
		uint8_t trailingZero;
	};

	struct CargoLinkPacket
	{
		uint8_t type;
		uint16_t cargo, carrier;
		uint8_t piece, mode;
	};

	struct CargoReleasePacket
	{
		uint8_t chat, empty, id, size;
		uint16_t cargo, cargoType, carrier, carrierType;
		int32_t x, height, z;
		uint8_t mode;
		uint8_t padding[40];
	};
	#pragma pack(pop)

	static_assert(sizeof(PoseFramePacket) == 65, "Native chat frame size");
	static_assert(offsetof(PoseFramePacket, records) == 16, "Compact pose header size");
	static_assert(sizeof(CargoLinkPacket) == 7, "Native cargo link size");
	static_assert(sizeof(CargoReleasePacket) == 65, "Native chat frame size");

	struct PendingRelease
	{
		CargoReleasePacket packet;
		unsigned sender;
		int receivedAt;
	};

	struct RecentDetach
	{
		uint16_t cargoType, carrier, carrierType;
		uint8_t mode;
		int detachedAt;
	};

	std::map<uint16_t, PendingRelease> g_pendingReleases;
	std::map<uint16_t, RecentDetach> g_recentDetaches;

	struct PieceState
	{
		Pose pose = {};
		uint8_t mask = 0;
	};

	struct PendingPoseFrame
	{
		int tick = -1;
		unsigned received = 0;
		std::vector<uint8_t> fragments;
		std::vector<PieceState> pieces;
	};

	struct Transport
	{
		Object3doStruct* model = nullptr;
		uint16_t type = 0;
		uint8_t owner = 0;
		std::vector<PieceState> pieces;
		std::vector<Pose> baseline;

		bool tracking = false;
		int trackUntil = 0;
		int settledAt = -1;
		bool changed = false;
		int nextSample = 0;
		int refreshAt = 0;
		unsigned refreshes = 0;
		size_t nextFragment = 0;
		std::vector<PoseFramePacket> outgoing;

		PendingPoseFrame incoming;
		bool hasPose = false;
		int lastComplete = -1;
		int blendStart = -1;
		int blendTicks = 0;
		UnitStruct* cargoAtBlendStart = nullptr;
		std::vector<Pose> blendFrom;
		std::vector<Pose> stockAtCommit;
	};

	std::map<uint16_t, Transport> g_send;
	std::map<uint16_t, Transport> g_receive;
	uint16_t g_lastServed = 0;
	TAdynmemStruct* g_session = nullptr;
	UnitStruct* g_pool = nullptr;
	int g_tick = -1;
	bool g_replay = false;

	// The renderer's sprite cache stores back-pointers to BodyImage and ShadowImage.
	// Keeping g_view at a fixed address preserves cache eviction invariants across draws.
	#pragma pack(push, 1)
	struct DrawModel
	{
		Object3doStruct header;
		PrimitiveStruct pieces[kMaxPieces];
	};
	#pragma pack(pop)

	DrawModel g_view = {};
	const Object3doStruct* g_viewSource = nullptr;
	std::vector<int32_t> g_vertices;

	struct CallSite
	{
		DWORD address;
		BYTE stock[5];
		BYTE replacement[5];
		std::unique_ptr<SingleHook> hook;
	};

	constexpr DWORD kDrawAddress = 0x0045AE73;
	constexpr DWORD kTickAddress = 0x004954F2;
	const BYTE kTickBytes[] = { 0x8B, 0x15, 0xE8, 0x1D, 0x51, 0x00 };
	constexpr DWORD kFreeAddress = 0x00486D9E;
	CallSite g_draw = { kDrawAddress, { 0xE8, 0x98, 0xD9, 0xFF, 0xFF } };
	std::unique_ptr<InlineSingleHook> g_update;
	CallSite g_free = { kFreeAddress, { 0xE8, 0xFD, 0x3C, 0xFD, 0xFF } };

	CallSite g_sendRelease = { 0x0048AB58, { 0xE8, 0x93, 0x72, 0xFC, 0xFF } };
	CallSite g_receiveRelease = { 0x00455403, { 0xE8, 0x68, 0x57, 0x03, 0x00 } };

	constexpr DWORD kApplyPositionAddress = 0x0048A9F0;
	const BYTE kApplyPositionBytes[] = { 0x51, 0x53, 0x55, 0x56, 0x8B, 0x74, 0x24, 0x14 };
	constexpr DWORD kFindScriptAddress = 0x004B07C0;
	const BYTE kFindScriptBytes[] = { 0x8B, 0x49, 0x08, 0x53, 0x55, 0x33, 0xED };
	constexpr DWORD kPosePiecesAddress = 0x0045B0A0;
	const BYTE kPosePiecesBytes[] = { 0x83, 0xEC, 0x14, 0x53, 0x56, 0x8B, 0xF2 };
	constexpr DWORD kBoundsAddress = 0x004581E0;
	const BYTE kBoundsBytes[] = { 0x83, 0xEC, 0x10, 0x8B, 0x54, 0x24, 0x24, 0x53, 0x55 };
	constexpr DWORD kBoundsForShadowAddress = 0x0045A510;
	const BYTE kBoundsForShadowBytes[] = { 0x83, 0xEC, 0x0C, 0x8B, 0x44, 0x24, 0x1C, 0x8B, 0x4C, 0x24, 0x18 };
	constexpr DWORD kAttachmentPointAddress = 0x0043E060;
	const BYTE kAttachmentPointBytes[] = { 0x8B, 0x44, 0x24, 0x0C, 0x83, 0xEC, 0x0C, 0x8D, 0x4C, 0x24, 0x00, 0x53 };
	constexpr DWORD kCacheUnregisterAddress = 0x00437C90;
	const BYTE kCacheUnregisterBytes[] = { 0x8B, 0x41, 0x04, 0x56, 0x8B, 0x31, 0x33, 0xD2 };

	using ApplyPositionFn = void (__stdcall*)(UnitStruct*, int32_t, int32_t, int32_t, unsigned);
	using ApplyCargoLinkFn = void (__stdcall*)(const CargoLinkPacket*);
	using FreeModelFn = void (__stdcall*)(Object3doStruct*);
	using LookupScriptFn = int (__thiscall*)(void*, const char*);
	using PoseModelFn = void (__fastcall*)(Object3doStruct*, PrimitiveStruct*, int);
	using ModelBoundsFn = void (__stdcall*)(int*, int*, int*, int*, Object3doStruct*, const void*);
	using ShadowBoundsFn = void (__stdcall*)(int*, int*, int*, int*, Object3doStruct*);
	using AttachmentPointFn = int32_t* (__stdcall*)(int32_t*, const UnitStruct*, int);
	using CacheUnregisterFn = void (__thiscall*)(void*, void**);

	DWORD g_drawTarget = 0x00458810;
	const auto ApplyPosition = reinterpret_cast<ApplyPositionFn>(kApplyPositionAddress);
	const auto ApplyCargoLink = reinterpret_cast<ApplyCargoLinkFn>(0x0048AB70);
	const auto Free = reinterpret_cast<FreeModelFn>(0x0045AAA0);
	const auto FindScript = reinterpret_cast<LookupScriptFn>(kFindScriptAddress);
	const auto PosePieces = reinterpret_cast<PoseModelFn>(kPosePiecesAddress);
	const auto Bounds = reinterpret_cast<ModelBoundsFn>(kBoundsAddress);
	const auto BoundsForShadow = reinterpret_cast<ShadowBoundsFn>(kBoundsForShadowAddress);
	const auto GetAttachmentPoint = reinterpret_cast<AttachmentPointFn>(kAttachmentPointAddress);
	const auto CacheUnregister = reinterpret_cast<CacheUnregisterFn>(kCacheUnregisterAddress);

	TAdynmemStruct* Session()
	{
		auto* ta = *TAmainStruct_PtrPtr;
		if (!ta || !DataShare || DataShare->TAProgress != TAInGame)
		{
			g_session = nullptr;
			return nullptr;
		}
		const bool replay = DataShare->PlayingDemo != 0;
		if (ta != g_session || ta->BeginUnitsArray_p != g_pool ||
			ta->GameTime < g_tick || g_replay != replay)
		{
			g_session = ta;
			g_pool = ta->BeginUnitsArray_p;
			g_replay = replay;
			g_send.clear();
			g_receive.clear();
			g_pendingReleases.clear();
			g_recentDetaches.clear();
			g_lastServed = 0;
			g_view.header.BodyImage = nullptr;
			g_view.header.ShadowImage = nullptr;
			g_viewSource = nullptr;
		}
		g_tick = ta->GameTime;
		return ta;
	}

	UnitStruct* UnitAt(TAdynmemStruct* ta, uint16_t slot)
	{
		const auto begin = reinterpret_cast<uintptr_t>(ta->BeginUnitsArray_p);
		const auto end = reinterpret_cast<uintptr_t>(ta->EndOfUnitsArray_p);
		const auto offset = slot * sizeof(UnitStruct);
		if (!slot || !begin || end <= begin || offset > end - begin)
			return nullptr;
		auto* unit = ta->BeginUnitsArray_p + slot;
		if (static_cast<uint16_t>(unit->UnitInGameIndex) != slot || !unit->UnitID ||
			(unit->UnitSelected & (kAlive | kDying)) != kAlive || unit->cOwnerID >= 10)
			return nullptr;
		return unit;
	}

	bool ValidModel(const Object3doStruct* model)
	{
		return model && model->NumParts > 0 && static_cast<unsigned>(model->NumParts) <= kMaxPieces && model->BaseObject;
	}

	PrimitiveStruct* Pieces(Object3doStruct* model)
	{
		return reinterpret_cast<PrimitiveStruct*>(model + 1);
	}

	bool IsAuthority(const PlayerStruct& player)
	{
		return player.PlayerActive &&
			(player.My_PlayerType == Player_LocalHuman || player.My_PlayerType == Player_LocalAI);
	}

	bool Matches(const Transport& transport, const UnitStruct* unit)
	{
		return unit && unit->cOwnerID == transport.owner &&
			unit->UnitID == transport.type && unit->Object3do == transport.model;
	}

	void Bind(Transport& transport, const UnitStruct* unit)
	{
		transport = Transport();
		transport.owner = unit->cOwnerID;
		transport.type = unit->UnitID;
		transport.model = unit->Object3do;
		transport.pieces.resize(transport.model->NumParts);
		transport.baseline.resize(transport.model->NumParts);
	}

	Pose ReadPose(const PrimitiveStruct& piece)
	{
		return { { piece.XPos, piece.ZPos, piece.YPos },
			{ piece.XTurn, piece.ZTurn, piece.YTurn }, piece.Visible.Visible };
	}

	uint8_t Changed(const Pose& a, const Pose& b)
	{
		uint8_t mask = a.visible != b.visible ? 0x40 : 0;
		for (unsigned axis = 0; axis < 3; ++axis)
		{
			if (a.move[axis] != b.move[axis]) mask |= 1u << axis;
			if (a.turn[axis] != b.turn[axis]) mask |= 8u << axis;
		}
		return mask;
	}

	void ApplyPose(PrimitiveStruct& piece, const Pose& pose, uint8_t mask)
	{
		if (mask & 1) piece.XPos = pose.move[0];
		if (mask & 2) piece.ZPos = pose.move[1];
		if (mask & 4) piece.YPos = pose.move[2];
		if (mask & 8) piece.XTurn = pose.turn[0];
		if (mask & 16) piece.ZTurn = pose.turn[1];
		if (mask & 32) piece.YTurn = pose.turn[2];
		if (mask & 64) piece.Visible.Visible = pose.visible != 0;
	}

	Pose DisplayedPose(const Transport& transport, unsigned piece, int tick)
	{
		Pose pose = transport.pieces[piece].pose;
		const int elapsed = tick - transport.blendStart;
		if (transport.blendFrom.empty() || transport.blendTicks <= 0 || elapsed >= transport.blendTicks ||
			!transport.model->ThisUnit ||
			transport.model->ThisUnit->FirstTransportedUnit_p != transport.cargoAtBlendStart)
			return pose;

		const Pose& from = transport.blendFrom[piece];
		const int progress = (std::max)(0, elapsed);
		for (unsigned axis = 0; axis < 3; ++axis)
		{
			pose.move[axis] = static_cast<int32_t>(from.move[axis] +
				(static_cast<int64_t>(pose.move[axis]) - from.move[axis]) * progress / transport.blendTicks);
			const int turn = static_cast<int16_t>(pose.turn[axis] - from.turn[axis]);
			pose.turn[axis] = static_cast<uint16_t>(from.turn[axis] + turn * progress / transport.blendTicks);
		}
		return pose;
	}

	// After a settled pose finishes blending and stays quiet, drop any channel
	// that already matches stock or that stock has started animating on its own.
	// Channels where stock stays stuck out of sync (e.g. air-transport arms after
	// non-forwarded EndTransport, or a loaded carrier holding a non-stock pose)
	// stay overridden; once all channels clear, the entry retires to stock drawing.
	bool PruneSettledReceive(Transport& transport, int tick)
	{
		if (!transport.hasPose || transport.blendStart < 0) return false;
		const int settledAfter = transport.blendStart + (std::max)(0, transport.blendTicks) + kReceiveRetireTicks;
		if (tick < settledAfter) return true;

		const auto* stock = Pieces(transport.model);
		const unsigned count = static_cast<unsigned>(transport.pieces.size());
		bool anyOverride = false;
		for (unsigned i = 0; i < count; ++i)
		{
			auto& state = transport.pieces[i];
			if (!state.mask) continue;
			const Pose currentStock = ReadPose(stock[i]);
			const uint8_t differsFromStock = Changed(currentStock, state.pose);
			const uint8_t stockMoved = i < transport.stockAtCommit.size()
				? Changed(currentStock, transport.stockAtCommit[i]) : 0;
			state.mask &= static_cast<uint8_t>(differsFromStock & ~stockMoved);
			if (state.mask) anyOverride = true;
		}
		return anyOverride;
	}

	void ActivateTracking(TAdynmemStruct* ta, uint16_t slot, UnitStruct* unit)
	{
		auto& transport = g_send[slot];
		if (!Matches(transport, unit))
		{
			Bind(transport, unit);
			auto* pieces = Pieces(transport.model);
			for (unsigned i = 0; i < transport.pieces.size(); ++i)
			{
				const Pose pose = ReadPose(pieces[i]);
				transport.pieces[i].pose = pose;
				transport.baseline[i] = pose;
			}
		}
		else if (!transport.tracking)
		{
			// Refresh unmasked pieces so unrelated motion while dormant
			// (e.g. turret aim) is not reported as a transport animation.
			auto* pieces = Pieces(transport.model);
			for (unsigned i = 0; i < transport.pieces.size(); ++i)
			{
				if (!transport.pieces[i].mask)
				{
					const Pose pose = ReadPose(pieces[i]);
					transport.pieces[i].pose = pose;
					transport.baseline[i] = pose;
				}
			}
		}
		transport.tracking = true;
		transport.trackUntil = ta->GameTime + kMaxTrackTicks;
		transport.settledAt = -1;
	}

	// Pre-call hooks on transport COB callbacks (TransportPickup, TransportDrop,
	// BeginTransport, and all five EndTransport sites).
	template<DWORD InlineX86StackBuffer::*Carrier>
	int __stdcall WatchTransport(PInlineX86StackBuffer stack)
	{
		auto* ta = Session();
		if (!ta || g_replay || !(ta->WorkStatusMask & 1)) return 0;
		const uintptr_t address = stack->*Carrier;
		const uintptr_t begin = reinterpret_cast<uintptr_t>(ta->BeginUnitsArray_p);
		const uintptr_t offset = address - begin;
		if (!begin || address < begin || offset % sizeof(UnitStruct) != 0 ||
			offset / sizeof(UnitStruct) > UINT16_MAX) return 0;
		const auto slot = static_cast<uint16_t>(offset / sizeof(UnitStruct));
		auto* unit = UnitAt(ta, slot);
		if (!unit || unit->UnkPTR2 != reinterpret_cast<void*>(stack->Ecx) ||
			!IsAuthority(ta->Players[unit->cOwnerID]) || !ValidModel(unit->Object3do)) return 0;

		const auto* args = reinterpret_cast<const DWORD*>(stack->Esp);
		const auto* scriptName = reinterpret_cast<const char*>(args[0]);
		if (!scriptName || FindScript(reinterpret_cast<void*>(stack->Ecx), scriptName) < 0)
			return 0;

		ActivateTracking(ta, slot, unit);
		return 0;
	}

	struct WatchSite
	{
		DWORD address;
		BYTE bytes[5];
		InlineX86HookRouter function;
		std::unique_ptr<InlineSingleHook> hook;
	};

	WatchSite g_watch[] = {
		{ 0x00406834, { 0xE8, 0x37, 0xA2, 0x0A, 0x00 }, WatchTransport<&InlineX86StackBuffer::Edi> },
		{ 0x004069BF, { 0xE8, 0xAC, 0xA0, 0x0A, 0x00 }, WatchTransport<&InlineX86StackBuffer::Edi> },
		{ 0x0040F433, { 0xE8, 0x08, 0x15, 0x0A, 0x00 }, WatchTransport<&InlineX86StackBuffer::Ebp> },
		{ 0x004113EF, { 0xE8, 0x7C, 0xF6, 0x09, 0x00 }, WatchTransport<&InlineX86StackBuffer::Esi> },
		{ 0x0041148D, { 0xE8, 0xAE, 0xF4, 0x09, 0x00 }, WatchTransport<&InlineX86StackBuffer::Esi> },
		{ 0x00411794, { 0xE8, 0xA7, 0xF1, 0x09, 0x00 }, WatchTransport<&InlineX86StackBuffer::Ebx> },
		{ 0x00411DA1, { 0xE8, 0x9A, 0xEB, 0x09, 0x00 }, WatchTransport<&InlineX86StackBuffer::Ebx> },
		{ 0x00411E2B, { 0xE8, 0x10, 0xEB, 0x09, 0x00 }, WatchTransport<&InlineX86StackBuffer::Ebp> },
	};

	bool AtBaseline(const Transport& transport)
	{
		for (unsigned i = 0; i < transport.pieces.size(); ++i)
		{
			if (transport.pieces[i].mask &&
				(Changed(transport.pieces[i].pose, transport.baseline[i]) & transport.pieces[i].mask))
				return false;
		}
		return true;
	}

	void Capture(Transport& transport)
	{
		const auto* pieces = Pieces(transport.model);
		for (unsigned i = 0; i < transport.pieces.size(); ++i)
		{
			auto& state = transport.pieces[i];
			const Pose now = ReadPose(pieces[i]);
			if (const uint8_t mask = Changed(now, state.pose))
			{
				state.pose = now;
				state.mask |= mask;
				transport.changed = true;
				transport.settledAt = -1;
			}
		}
	}

	template<typename T>
	void WriteValue(uint8_t*& out, const T& value)
	{
		std::memcpy(out, &value, sizeof(value));
		out += sizeof(value);
	}

	unsigned EncodePiece(uint8_t* out, uint16_t index, const PieceState& state)
	{
		const auto start = out;
		const uint16_t selector = index | (static_cast<uint16_t>(state.mask) << 9);
		WriteValue(out, selector);
		for (unsigned axis = 0; axis < 3; ++axis)
			if (state.mask & (1u << axis)) WriteValue(out, state.pose.move[axis]);
		for (unsigned axis = 0; axis < 3; ++axis)
			if (state.mask & (8u << axis)) WriteValue(out, state.pose.turn[axis]);
		if (state.mask & 64) WriteValue(out, state.pose.visible);
		return static_cast<unsigned>(out - start);
	}

	bool QueueFrame(uint16_t slot, Transport& transport, int tick)
	{
		if (tick < transport.nextSample ||
			(!transport.changed && (!transport.refreshes || tick < transport.refreshAt))) return false;

		// Each frame carries every channel observed changing since the baseline
		// so a dropped fragment cannot leave any piece permanently stale.
		PoseFramePacket header = {};
		header.chat = 5;
		header.id = ChatHijackId::TransportPose;
		header.slot = slot;
		header.type = transport.type;
		header.tick = tick;
		header.size = offsetof(PoseFramePacket, records);

		auto& frames = transport.outgoing;
		frames.push_back(header);
		for (unsigned i = 0; i < transport.pieces.size(); ++i)
		{
			const auto& state = transport.pieces[i];
			if (!state.mask) continue;
			uint8_t record[2 + sizeof(Pose)];
			const unsigned length = EncodePiece(record, static_cast<uint16_t>(i), state);
			if (frames.back().size + length > offsetof(PoseFramePacket, trailingZero))
				frames.push_back(header);
			auto& packet = frames.back();
			std::memcpy(packet.records + (packet.size - header.size), record, length);
			packet.size += static_cast<uint8_t>(length);
		}
		if (frames.back().size == header.size)
		{
			frames.clear();
			transport.changed = false;
			transport.refreshes = 0;
			return false;
		}
		for (unsigned i = 0; i < frames.size(); ++i)
		{
			frames[i].fragment = static_cast<uint16_t>(i);
			frames[i].fragments = static_cast<uint16_t>(frames.size());
		}

		// Repeat a settled endpoint across separate network frames.
		if (transport.changed)
		{
			transport.refreshes = 2;
			transport.refreshAt = tick + kFirstRefresh;
		}
		else
		{
			--transport.refreshes;
			transport.refreshAt = tick + kSecondRefresh;
		}
		transport.changed = false;
		transport.nextSample = tick + kSampleInterval;
		return true;
	}

	bool SendSample(TAdynmemStruct* ta, uint16_t slot, Transport& transport)
	{
		if (transport.outgoing.empty() && !QueueFrame(slot, transport, ta->GameTime)) return false;
		const auto& packet = transport.outgoing[transport.nextFragment];
		if (!HAPI_BroadcastMessage(ta->Players[transport.owner].DirectPlayID,
			reinterpret_cast<const char*>(&packet), sizeof(packet))) return false;
		if (++transport.nextFragment == transport.outgoing.size())
		{
			transport.nextFragment = 0;
			transport.outgoing.clear();
		}
		return true;
	}

	int __stdcall CaptureAfterUnitUpdate(PInlineX86StackBuffer)
	{
		auto* ta = Session();
		if (!ta) return 0;
		for (auto it = g_receive.begin(); it != g_receive.end();)
		{
			const auto* unit = UnitAt(ta, it->first);
			if (!Matches(it->second, unit) ||
				(!g_replay && IsAuthority(ta->Players[unit->cOwnerID])) ||
				(it->second.hasPose && !PruneSettledReceive(it->second, ta->GameTime)))
			{
				it = g_receive.erase(it);
				continue;
			}
			++it;
		}
		if (g_replay || !(ta->WorkStatusMask & 1)) return 0;
		for (auto it = g_send.begin(); it != g_send.end();)
		{
			auto* unit = UnitAt(ta, it->first);
			auto& transport = it->second;
			if (!Matches(transport, unit) || !IsAuthority(ta->Players[transport.owner]))
			{
				it = g_send.erase(it);
				continue;
			}
			if (transport.tracking)
			{
				if (ta->GameTime < transport.trackUntil)
					Capture(transport);
				else
					transport.tracking = false;
			}
			const bool idle = transport.outgoing.empty() && !transport.changed && !transport.refreshes;
			if (idle)
			{
				if (transport.tracking)
				{
					if (transport.settledAt < 0)
						transport.settledAt = ta->GameTime;
					else if (ta->GameTime - transport.settledAt >= kIdleRetireTicks)
						transport.tracking = false;
				}
				if (!transport.tracking && !unit->FirstTransportedUnit_p && AtBaseline(transport))
				{
					it = g_send.erase(it);
					continue;
				}
			}
			++it;
		}

		unsigned sent = 0;
		auto it = g_send.upper_bound(g_lastServed);
		auto idle = g_send.size();
		while (sent < kPacketsPerTick && idle)
		{
			if (it == g_send.end()) it = g_send.begin();
			if (SendSample(ta, it->first, it->second))
			{
				++sent;
				g_lastServed = it->first;
				idle = g_send.size();
			}
			else --idle;
			++it;
		}
		return 0;
	}

	bool AcceptPose(const PieceSample& sample, unsigned pieceCount)
	{
		if (sample.piece >= pieceCount || !sample.mask ||
			(sample.mask & ~kPoseMask) || sample.pose.visible > 1) return false;
		constexpr int32_t maxOffset = 1024 * 65536;
		for (unsigned axis = 0; axis < 3; ++axis)
			if ((sample.mask & (1u << axis)) &&
				(sample.pose.move[axis] < -maxOffset || sample.pose.move[axis] > maxOffset))
				return false;
		return true;
	}

	UnitStruct* ReceiveUnit(TAdynmemStruct* ta, unsigned fromDpid, uint16_t slot, uint16_t type)
	{
		auto* unit = UnitAt(ta, slot);
		if (!unit || unit->UnitID != type || !ValidModel(unit->Object3do)) return nullptr;
		// TA assigns player slot indices locally per client; authorize via DirectPlayID.
		const PlayerStruct& owner = ta->Players[unit->cOwnerID];
		if (!owner.PlayerActive || (!g_replay && IsAuthority(owner))) return nullptr;
		if (static_cast<unsigned>(owner.DirectPlayID) != fromDpid)
		{
			if (!g_replay) return nullptr;
			const PlayerStruct* sender = FindPlayerByDPID(fromDpid);
			if (!sender || !TenPlayerReplay_IsFunnelPlayer(sender)) return nullptr;
		}
		return unit;
	}

	bool ValidReleaseMode(uint8_t mode)
	{
		return mode == 1 || mode == 2;
	}

	bool PositionOnMap(const TAdynmemStruct& ta, const CargoReleasePacket& position)
	{
		return position.x >= 0 && position.x < ta.SortGridMapW_fx &&
			position.z >= 0 && position.z < ta.SortGridMapH_fx &&
			position.height >= kMinReleaseHeight && position.height <= kMaxReleaseHeight;
	}

	// Runs on every local piece-0xFF detach through AttachUnitToUnitByPieceIdx
	// (transport unloads, COB drop-unit, air-pad releases, and factory completions).
	int __stdcall SendCargoRelease(int sender, const char* data, int size)
	{
		auto* ta = Session();
		if (ta && !g_replay && size == static_cast<int>(sizeof(CargoLinkPacket)))
		{
			const auto& link = *reinterpret_cast<const CargoLinkPacket*>(data);
			if (link.type == 0x0a && !link.carrier && link.piece == 0xff && ValidReleaseMode(link.mode))
			{
				const auto* cargo = UnitAt(ta, link.cargo);
				const auto* carrier = cargo ? cargo->TransporterUnit_p : nullptr;
				// Broadcast 0x42 only when carrier and cargo share the same local owner,
				// using that owner's DirectPlayID so both local human and locally hosted
				// AI carriers pass strict observer DPID checks without overriding another
				// player's authoritative unit position.
				if (carrier && UnitAt(ta, carrier->UnitInGameIndex) == carrier &&
					cargo->cOwnerID == carrier->cOwnerID)
				{
					const PlayerStruct& carrierOwner = ta->Players[carrier->cOwnerID];
					if (IsAuthority(carrierOwner) && carrierOwner.DirectPlayID)
					{
						CargoReleasePacket position = {};
						position.chat = 5;
						position.id = ChatHijackId::TransportCargoRelease;
						position.size = offsetof(CargoReleasePacket, padding);
						position.cargo = link.cargo;
						position.cargoType = cargo->UnitID;
						position.carrier = carrier->UnitInGameIndex;
						position.carrierType = carrier->UnitID;
						position.mode = link.mode;
						std::memcpy(&position.x, &cargo->XPos__, sizeof(int32_t));
						std::memcpy(&position.height, &cargo->ZPos__, sizeof(int32_t));
						std::memcpy(&position.z, &cargo->YPos__, sizeof(int32_t));
						if (PositionOnMap(*ta, position))
							HAPI_BroadcastMessage(carrierOwner.DirectPlayID,
								reinterpret_cast<const char*>(&position), sizeof(position));
					}
				}
			}
		}
		return HAPI_BroadcastMessage(sender, data, size);
	}

	bool IsRemoteAi(const PlayerStruct& player)
	{
		return player.My_PlayerType == Player_RemoteAI ||
			(player.PlayerInfo && player.PlayerInfo->PlayerType == Player_LocalAI);
	}

	void PrunePendingReleases(int now)
	{
		for (auto it = g_pendingReleases.begin(); it != g_pendingReleases.end();)
		{
			if (now < it->second.receivedAt || now - it->second.receivedAt > kReleaseMaxAge)
				it = g_pendingReleases.erase(it);
			else
				++it;
		}
		for (auto it = g_recentDetaches.begin(); it != g_recentDetaches.end();)
		{
			if (now < it->second.detachedAt || now - it->second.detachedAt > kReleaseMaxAge)
				it = g_recentDetaches.erase(it);
			else
				++it;
		}
	}

	void ReceiveCargoRelease(unsigned sender, const void* buffer)
	{
		auto* ta = Session();
		if (!ta || !g_receiveRelease.hook) return;
		const auto& packet = *static_cast<const CargoReleasePacket*>(buffer);
		if (packet.size != offsetof(CargoReleasePacket, padding) || !ValidReleaseMode(packet.mode) ||
			!PositionOnMap(*ta, packet)) return;

		const auto* carrier = ReceiveUnit(ta, sender, packet.carrier, packet.carrierType);
		auto* cargo = UnitAt(ta, packet.cargo);
		if (!carrier || !cargo || cargo->UnitID != packet.cargoType ||
			cargo->cOwnerID != carrier->cOwnerID ||
			(!g_replay && IsAuthority(ta->Players[cargo->cOwnerID]))) return;

		PrunePendingReleases(ta->GameTime);
		if (cargo->TransporterUnit_p == carrier)
		{
			if (g_pendingReleases.size() >= kMaxPendingReleases &&
				g_pendingReleases.find(packet.cargo) == g_pendingReleases.end())
				g_pendingReleases.erase(g_pendingReleases.begin());
			g_pendingReleases[packet.cargo] = { packet, sender, ta->GameTime };
			return;
		}

		// For locally hosted AI carriers, 0x0A travels on the host's stream while
		// 0x42 travels on the AI's stream, so 0x0A can arrive slightly ahead of 0x42.
		if (!cargo->TransporterUnit_p)
		{
			const auto it = g_recentDetaches.find(packet.cargo);
			if (it != g_recentDetaches.end())
			{
				const RecentDetach detach = it->second;
				g_recentDetaches.erase(it);
				if (detach.cargoType == packet.cargoType &&
					detach.carrier == packet.carrier &&
					detach.carrierType == packet.carrierType &&
					detach.mode == packet.mode &&
					ta->GameTime >= detach.detachedAt &&
					ta->GameTime - detach.detachedAt <= kReleaseMaxAge)
				{
					ApplyPosition(cargo, packet.x, packet.height, packet.z, packet.mode);
				}
			}
		}
	}

	void __stdcall ApplyConfirmedCargoRelease(const CargoLinkPacket* link)
	{
		auto* ta = Session();
		if (!ta || !link)
		{
			ApplyCargoLink(link);
			return;
		}
		const auto it = g_pendingReleases.find(link->cargo);
		if (it == g_pendingReleases.end())
		{
			auto* cargo = (!link->carrier && link->piece == 0xff && ValidReleaseMode(link->mode))
				? UnitAt(ta, link->cargo) : nullptr;
			const auto* carrier = cargo ? cargo->TransporterUnit_p : nullptr;
			const bool record = cargo && carrier &&
				UnitAt(ta, carrier->UnitInGameIndex) == carrier &&
				cargo->cOwnerID == carrier->cOwnerID &&
				(g_replay || (!IsAuthority(ta->Players[carrier->cOwnerID]) &&
					!IsAuthority(ta->Players[cargo->cOwnerID])));
			const RecentDetach detach = record
				? RecentDetach{ static_cast<uint16_t>(cargo->UnitID),
					static_cast<uint16_t>(carrier->UnitInGameIndex),
					static_cast<uint16_t>(carrier->UnitID), link->mode, ta->GameTime }
				: RecentDetach{};
			ApplyCargoLink(link);
			if (record && !cargo->TransporterUnit_p)
			{
				PrunePendingReleases(ta->GameTime);
				if (g_recentDetaches.size() >= kMaxPendingReleases &&
					g_recentDetaches.find(link->cargo) == g_recentDetaches.end())
					g_recentDetaches.erase(g_recentDetaches.begin());
				g_recentDetaches[link->cargo] = detach;
			}
			return;
		}
		const PendingRelease pending = it->second;
		g_pendingReleases.erase(it);
		const auto& position = pending.packet;
		auto* cargo = UnitAt(ta, link->cargo);
		const auto* carrier = UnitAt(ta, position.carrier);
		// 0x42 is already strictly authorized against carrier owner's DPID.
		// GetLocalPlayerDPID() on the sending host returns the lowest local slot
		// (human or AI), so 0x0A can legitimately arrive from either the carrier
		// owner, a host human for a remote AI carrier, a lower-slot AI on the
		// carrier's host, or the replay funnel.
		const PlayerStruct* linkSender = FindPlayerByDPID(static_cast<unsigned>(ta->hapinet.fromDpid));
		const bool senderMatch = carrier &&
			(static_cast<unsigned>(ta->hapinet.fromDpid) == pending.sender ||
				IsRemoteAi(ta->Players[carrier->cOwnerID]) ||
				(linkSender && IsRemoteAi(*linkSender)) ||
				(g_replay && linkSender && TenPlayerReplay_IsFunnelPlayer(linkSender)));
		const bool confirmed = !link->carrier && link->piece == 0xff && link->mode == position.mode &&
			senderMatch &&
			ta->GameTime >= pending.receivedAt && ta->GameTime - pending.receivedAt <= kReleaseMaxAge &&
			cargo && carrier &&
			cargo->cOwnerID == carrier->cOwnerID &&
			(!g_replay ? !IsAuthority(ta->Players[cargo->cOwnerID]) : true) &&
			cargo->UnitID == position.cargoType && carrier->UnitID == position.carrierType &&
			cargo->TransporterUnit_p == carrier;
		ApplyCargoLink(link);
		if (confirmed && !cargo->TransporterUnit_p)
			ApplyPosition(cargo, position.x, position.height, position.z, position.mode);
	}

	template<typename T>
	bool ReadValue(const uint8_t*& in, const uint8_t* end, T& value)
	{
		if (static_cast<size_t>(end - in) < sizeof(value)) return false;
		std::memcpy(&value, in, sizeof(value));
		in += sizeof(value);
		return true;
	}

	bool DecodePiece(const uint8_t*& in, const uint8_t* end, PieceSample& sample)
	{
		uint16_t selector;
		if (!ReadValue(in, end, selector)) return false;
		sample.piece = selector & 0x1ff;
		sample.mask = static_cast<uint8_t>(selector >> 9);
		for (unsigned axis = 0; axis < 3; ++axis)
			if ((sample.mask & (1u << axis)) && !ReadValue(in, end, sample.pose.move[axis])) return false;
		for (unsigned axis = 0; axis < 3; ++axis)
			if ((sample.mask & (8u << axis)) && !ReadValue(in, end, sample.pose.turn[axis])) return false;
		return !(sample.mask & 64) || ReadValue(in, end, sample.pose.visible);
	}

	void CommitFrame(Transport& transport, int tick)
	{
		const auto* stock = Pieces(transport.model);
		const unsigned count = static_cast<unsigned>(transport.pieces.size());
		std::vector<Pose> startPoses(count);
		transport.stockAtCommit.resize(count);
		for (unsigned i = 0; i < count; ++i)
		{
			transport.stockAtCommit[i] = ReadPose(stock[i]);
			auto part = stock[i];
			ApplyPose(part, DisplayedPose(transport, i, tick), transport.pieces[i].mask);
			startPoses[i] = ReadPose(part);
		}
		transport.blendFrom.swap(startPoses);
		auto& frame = transport.incoming;
		transport.pieces.swap(frame.pieces);
		transport.lastComplete = frame.tick;
		transport.hasPose = true;
		const int gap = transport.blendStart >= 0 ? tick - transport.blendStart : kSampleInterval;
		// Multiple source ticks often arrive in the same local tick; keep the
		// blend duration measured at the start of the burst.
		if (gap > 0)
			transport.blendTicks = (std::min)(kMaxBlendTicks, (std::max)(kSampleInterval, gap));
		transport.blendStart = tick;
		transport.cargoAtBlendStart = transport.model->ThisUnit ? transport.model->ThisUnit->FirstTransportedUnit_p : nullptr;
	}

	void ReceivePoseFrame(unsigned fromDpid, const void* buffer)
	{
		auto* ta = Session();
		if (!ta || !g_draw.hook) return;
		const auto& packet = *static_cast<const PoseFramePacket*>(buffer);
		constexpr unsigned headerSize = offsetof(PoseFramePacket, records);
		if (packet.size <= headerSize || packet.size > offsetof(PoseFramePacket, trailingZero) ||
			packet.tick < 0 || !packet.fragments || packet.fragment >= packet.fragments) return;
		auto* unit = ReceiveUnit(ta, fromDpid, packet.slot, packet.type);
		if (!unit || packet.fragments > static_cast<unsigned>(unit->Object3do->NumParts)) return;

		std::array<PieceSample, sizeof(packet.records) / 3> samples = {};
		unsigned size = 0;
		const uint8_t* cursor = packet.records;
		const uint8_t* end = cursor + (packet.size - headerSize);
		while (cursor < end)
		{
			if (size == samples.size() || !DecodePiece(cursor, end, samples[size]) ||
				!AcceptPose(samples[size], unit->Object3do->NumParts)) return;
			++size;
		}

		auto& transport = g_receive[packet.slot];
		if (!Matches(transport, unit)) Bind(transport, unit);
		auto& frame = transport.incoming;
		if (packet.tick <= transport.lastComplete || packet.tick < frame.tick) return;
		if (packet.tick > frame.tick)
		{
			frame.tick = packet.tick;
			frame.received = 0;
			frame.fragments.assign(packet.fragments, 0);
			frame.pieces.assign(transport.pieces.size(), PieceState());
		}
		if (packet.fragments != frame.fragments.size() || frame.fragments[packet.fragment]) return;
		for (unsigned i = 0; i < size; ++i)
		{
			const auto& sample = samples[i];
			auto& state = frame.pieces[sample.piece];
			state.pose = sample.pose;
			state.mask = sample.mask;
		}
		frame.fragments[packet.fragment] = 1;
		if (++frame.received == frame.fragments.size()) CommitFrame(transport, ta->GameTime);
	}

	bool MapViewPiece(PrimitiveStruct* origin, unsigned count, PrimitiveStruct* piece, PrimitiveStruct*& out)
	{
		if (!piece)
		{
			out = nullptr;
			return true;
		}
		const ptrdiff_t idx = piece - origin;
		if (idx < 0 || static_cast<unsigned>(idx) >= count) return false;
		out = &g_view.pieces[idx];
		return true;
	}

	struct DrawBounds
	{
		int width, height, hotX, hotY;
	};

	bool FitsScratch(int width, int height, uintptr_t capacity)
	{
		return width > 0 && height > 0 && width <= INT16_MAX && height <= INT16_MAX &&
			static_cast<uint64_t>(width) * height <= capacity;
	}

	int32_t FixedDelta(uint16_t whole, uint16_t fraction, uint16_t baseWhole, uint16_t baseFraction)
	{
		const uint32_t point = (static_cast<uint32_t>(whole) << 16) | fraction;
		const uint32_t base = (static_cast<uint32_t>(baseWhole) << 16) | baseFraction;
		return static_cast<int32_t>(point - base);
	}

	bool FitsCompositor(Object3doStruct* model, const ModelDrawContext* context)
	{
		// FUN_004B8E00 allocates the CompositeBuffer as two equal contiguous planes.
		if (!context || !context->scratch) return false;
		const auto color = reinterpret_cast<uintptr_t>(context->scratch->color);
		const auto depth = reinterpret_cast<uintptr_t>(context->scratch->depth);
		if (!color || depth <= color) return false;
		const auto capacity = depth - color;

		DrawBounds body = {};
		Bounds(&body.width, &body.height, &body.hotX, &body.hotY, model, nullptr);
		// Native antialiasing can double both dimensions in the same buffer.
		if (!FitsScratch(2 * body.width, 2 * body.height, capacity)) return false;

		DrawBounds shadow = {};
		BoundsForShadow(&shadow.width, &shadow.height, &shadow.hotX, &shadow.hotY, model);
		if (!FitsScratch(shadow.width, shadow.height, capacity)) return false;

		int left = -body.hotX, right = body.width - body.hotX;
		int top = -body.hotY, bottom = body.height - body.hotY;
		const auto* carrier = model->ThisUnit;
		unsigned seen = 0;
		for (auto* cargo = carrier->FirstTransportedUnit_p; cargo; cargo = cargo->pNextUnitInSortBucket)
		{
			if (++seen > kMaxCarriedDraw) return false;
			if (cargo->UnitSelected & 0x20000u) continue;
			if (!cargo->Object3do) return false;
			const int x = FixedDelta(cargo->XPos, cargo->XPos__, carrier->XPos, carrier->XPos__) >> 16;
			const int altitude = FixedDelta(cargo->ZPos, cargo->ZPos__, carrier->ZPos, carrier->ZPos__) >> 17;
			const int z = FixedDelta(cargo->YPos, cargo->YPos__, carrier->YPos, carrier->YPos__) >> 16;
			const int y = z - altitude;
			DrawBounds carried = {};
			Bounds(&carried.width, &carried.height, &carried.hotX, &carried.hotY, cargo->Object3do, nullptr);
			left = (std::min)(left, x - carried.hotX);
			right = (std::max)(right, x - carried.hotX + carried.width);
			top = (std::min)(top, y - carried.hotY - 1);
			bottom = (std::max)(bottom, y - carried.hotY + carried.height + 1);
		}
		return FitsScratch(right - left, bottom - top, capacity);
	}

	// Draw-only carrier and cargo copies so the compositor reads cargo positions
	// from the displayed arm pose without touching simulation unit structs.
	UnitStruct g_drawCarrier = {};
	std::vector<UnitStruct> g_drawCargo;

	bool PoseCarriedUnits(Object3doStruct& view)
	{
		const UnitStruct* carrier = view.ThisUnit;
		if (!carrier->FirstTransportedUnit_p) return true;

		size_t count = 0;
		for (auto* cargo = carrier->FirstTransportedUnit_p; cargo; cargo = cargo->pNextUnitInSortBucket)
		{
			if (++count > kMaxCarriedDraw) return false;
		}

		g_drawCarrier = *carrier;
		g_drawCarrier.Object3do = &view;
		g_drawCargo.resize(count);
		g_drawCarrier.FirstTransportedUnit_p = g_drawCargo.data();
		size_t i = 0;
		for (auto* cargo = carrier->FirstTransportedUnit_p; cargo; cargo = cargo->pNextUnitInSortBucket)
		{
			auto& copy = g_drawCargo[i++];
			copy = *cargo;
			copy.pNextUnitInSortBucket = i < count ? &g_drawCargo[i] : nullptr;
			const int piece = cargo->CarrierPiece;
			if ((cargo->UnitSelected & 0x20000u) || cargo->TransporterUnit_p != carrier ||
				piece < 0 || piece >= view.NumParts) continue;
			int32_t position[3];
			GetAttachmentPoint(position, &g_drawCarrier, piece);
			if (cargo->UnitType && (cargo->UnitType->UnitTypeMask_0 & (1u << 19)))
			{
				const int waterHeight = (static_cast<int>(g_session->SeaLevel) - cargo->UnitType->waterline) * 65536;
				position[1] = (std::max)(waterHeight, position[1]);
			}
			std::memcpy(&copy.XPos__, position, sizeof(position));
			copy.TransporterUnit_p = &g_drawCarrier;
		}
		view.ThisUnit = &g_drawCarrier;
		return true;
	}

	Object3doStruct* MakeDrawModel(const Transport& transport, const ModelDrawContext* context)
	{
		g_viewSource = nullptr;
		auto* model = transport.model;
		auto* source = Pieces(model);
		const unsigned count = model->NumParts;
		unsigned vertices = 0;
		for (unsigned i = 0; i < count; ++i)
		{
			const auto* info = source[i].PrimitiveInfo;
			if (!info) return model;
			const int n = info->VertexCount;
			if (n < 0 || n > 2000 || vertices + n > 32000 || (n > 0 && !info->pVertexArray)) return model;
			vertices += n;
		}

		PrimitiveStruct* baseObject = nullptr;
		if (!MapViewPiece(source, count, model->BaseObject, baseObject) || !baseObject)
			return model;

		g_vertices.resize(vertices * 3);
		auto* vertex = g_vertices.data();
		g_view.header.NumParts = model->NumParts;
		g_view.header.ThisUnit = model->ThisUnit;
		g_view.header.ModelTurn = model->ModelTurn;
		g_view.header.BaseObject = baseObject;
		g_view.header.TimeVisible = 0;
		for (unsigned i = 0; i < count; ++i)
		{
			auto& dst = g_view.pieces[i];
			dst = source[i];
			if (!MapViewPiece(source, count, dst.SiblingObject, dst.SiblingObject) ||
				!MapViewPiece(source, count, dst.ChildObject, dst.ChildObject) ||
				!MapViewPiece(source, count, dst.ParrentObject, dst.ParrentObject))
				return model;
			dst.DrawVertices = vertex;
			dst.DrawCenter[0] = dst.DrawCenter[1] = dst.DrawCenter[2] = 0;
			dst.DrawState = 0;
			const size_t words = dst.PrimitiveInfo->VertexCount * 3u;
			if (words)
			{
				std::memcpy(vertex, dst.PrimitiveInfo->pVertexArray, words * sizeof(*vertex));
				vertex += words;
			}
			ApplyPose(dst, DisplayedPose(transport, i, g_tick), transport.pieces[i].mask);
		}
		PosePieces(&g_view.header, g_view.header.BaseObject, 0);
		if (!PoseCarriedUnits(g_view.header)) return model;

		if (!FitsCompositor(&g_view.header, context)) return model;
		g_viewSource = model;
		return &g_view.header;
	}

	Object3doStruct* __stdcall SelectDrawModel(void* context, Object3doStruct* model)
	{
		g_viewSource = nullptr;
		auto* ta = Session();
		if (ta && model && model->ThisUnit && !g_receive.empty())
		{
			const uint16_t slot = model->ThisUnit->UnitInGameIndex;
			const auto it = g_receive.find(slot);
			if (it != g_receive.end() && model == it->second.model)
			{
				const auto* unit = UnitAt(ta, slot);
				if (Matches(it->second, unit) && it->second.hasPose &&
					(g_replay || !IsAuthority(ta->Players[unit->cOwnerID])))
				{
					if (PruneSettledReceive(it->second, g_tick))
						return MakeDrawModel(it->second, static_cast<ModelDrawContext*>(context));
					g_receive.erase(it);
				}
			}
		}
		return model;
	}

	// Tail-jump directly to 0x00458810 so its return address stays 0x0045AE78
	// and TABugFix's render-crash stack inspection remains intact.
	__declspec(naked) void DrawTransportStub()
	{
		__asm
		{
			push ecx
			push dword ptr [esp + 8]
			push ecx
			call SelectDrawModel
			pop ecx
			mov [esp + 4], eax
			jmp dword ptr [g_drawTarget]
		}
	}

	void __stdcall ForgetModel(Object3doStruct* model)
	{
		if (model && model == g_viewSource) g_viewSource = nullptr;
		if (model && model->ThisUnit)
		{
			const uint16_t slot = model->ThisUnit->UnitInGameIndex;
			const auto send = g_send.find(slot);
			if (send != g_send.end() && send->second.model == model) g_send.erase(send);
			const auto receive = g_receive.find(slot);
			if (receive != g_receive.end() && receive->second.model == model) g_receive.erase(receive);
		}
		Free(model);
	}

	bool CheckBytes(DWORD address, const BYTE* bytes, size_t count)
	{
		if (std::memcmp(reinterpret_cast<const void*>(address), bytes, count) == 0) return true;
		IDDrawSurface::OutptFmtTxt("[TransportAnimations] Disabled: unexpected code at %08X", address);
		return false;
	}

	void PatchCall(CallSite& site, DWORD target)
	{
		const DWORD relative = target - (site.address + 5);
		site.replacement[0] = 0xE8;
		std::memcpy(site.replacement + 1, &relative, sizeof(relative));
		site.hook.reset(new SingleHook(site.address, 5, INLINE_UNPROTECTEVINMENT, site.replacement));
	}
}

namespace TransportAnimations
{
	void Install()
	{
		if (g_draw.hook) return;
		for (const auto& watch : g_watch)
			if (!CheckBytes(watch.address, watch.bytes, sizeof(watch.bytes))) return;
		if (!CheckBytes(kTickAddress, kTickBytes, sizeof(kTickBytes))) return;
		for (const auto* site : { &g_draw, &g_free, &g_sendRelease, &g_receiveRelease })
			if (!CheckBytes(site->address, site->stock, sizeof(site->stock))) return;
		if (!CheckBytes(kApplyPositionAddress, kApplyPositionBytes, sizeof(kApplyPositionBytes)) ||
			!CheckBytes(kFindScriptAddress, kFindScriptBytes, sizeof(kFindScriptBytes)) ||
			!CheckBytes(kPosePiecesAddress, kPosePiecesBytes, sizeof(kPosePiecesBytes)) ||
			!CheckBytes(kBoundsAddress, kBoundsBytes, sizeof(kBoundsBytes)) ||
			!CheckBytes(kBoundsForShadowAddress, kBoundsForShadowBytes, sizeof(kBoundsForShadowBytes)) ||
			!CheckBytes(kAttachmentPointAddress, kAttachmentPointBytes, sizeof(kAttachmentPointBytes)) ||
			!CheckBytes(kCacheUnregisterAddress, kCacheUnregisterBytes, sizeof(kCacheUnregisterBytes)))
			return;

		PatchCall(g_draw, reinterpret_cast<DWORD>(&DrawTransportStub));
		// Leave TABugFix's GhostComFix hook on the preceding call (0x004954ED) intact.
		g_update.reset(new InlineSingleHook(kTickAddress, sizeof(kTickBytes),
			INLINE_5BYTESLAGGERJMP, CaptureAfterUnitUpdate));
		PatchCall(g_free, reinterpret_cast<DWORD>(&ForgetModel));
		for (auto& watch : g_watch)
			watch.hook.reset(new InlineSingleHook(watch.address, 5, INLINE_5BYTESLAGGERJMP, watch.function));

		PatchCall(g_sendRelease, reinterpret_cast<DWORD>(&SendCargoRelease));
		PatchCall(g_receiveRelease, reinterpret_cast<DWORD>(&ApplyConfirmedCargoRelease));

		PacketChatRouter::GetInstance()->RegisterHandler(
			ChatHijackId::TransportPose, ReceivePoseFrame, /*fireInDemo=*/true, /*fireForWatchers=*/true);
		PacketChatRouter::GetInstance()->RegisterHandler(
			ChatHijackId::TransportCargoRelease, ReceiveCargoRelease, /*fireInDemo=*/true, /*fireForWatchers=*/true);
	}

	void Shutdown()
	{
		const bool installed = g_draw.hook != nullptr;
		for (auto& watch : g_watch) watch.hook.reset();
		g_update.reset();
		g_receiveRelease.hook.reset();
		g_sendRelease.hook.reset();
		g_pendingReleases.clear();
		g_recentDetaches.clear();
		g_draw.hook.reset();
		g_drawTarget = 0x00458810;
		g_free.hook.reset();
		if (installed && DataShare && DataShare->TAProgress == TAInGame &&
			TAmainStruct_PtrPtr && *TAmainStruct_PtrPtr && (*TAmainStruct_PtrPtr)->ModelMapBuffer)
		{
			void* cache = (*TAmainStruct_PtrPtr)->ModelMapBuffer;
			CacheUnregister(cache, &g_view.header.BodyImage);
			CacheUnregister(cache, &g_view.header.ShadowImage);
		}
		g_view.header.BodyImage = nullptr;
		g_view.header.ShadowImage = nullptr;
		g_viewSource = nullptr;
		g_send.clear();
		g_receive.clear();
		g_drawCargo.clear();
		g_vertices.clear();
		g_session = nullptr;
		g_pool = nullptr;
		g_tick = -1;
		g_lastServed = 0;
	}

	void NotifyTransportScript(const UnitStruct* carrier)
	{
		if (!g_update || !carrier) return;
		auto* ta = Session();
		if (!ta || g_replay || !(ta->WorkStatusMask & 1)) return;
		auto* unit = UnitAt(ta, carrier->UnitInGameIndex);
		if (unit != carrier || !IsAuthority(ta->Players[unit->cOwnerID]) || !ValidModel(unit->Object3do)) return;
		ActivateTracking(ta, unit->UnitInGameIndex, unit);
	}
#if HARDWARE_RENDERER_ENABLE
	const SingleHook* DrawCallHook()
	{
		return g_draw.hook.get();
	}

	void SetDrawTarget(unsigned long target)
	{
		g_drawTarget = target ? static_cast<DWORD>(target) : 0x00458810u;
	}

	const void* CanonicalObject(const void* object)
	{
		return (object && object == &g_view.header && g_viewSource) ? g_viewSource : object;
	}
#endif
}

#endif // TRANSPORT_ANIMATIONS_ENABLE
