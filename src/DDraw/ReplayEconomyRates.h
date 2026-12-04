#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

#pragma pack(push, 1)
// Wire layout of the 0x28 economy broadcast received by Receive_PacketPlayerRes (@0x457540).
struct ResourcePacket28
{
	std::uint8_t opcode;                // +0x00: 0x28
	std::uint8_t flag;                  // +0x01: 0 = periodic broadcast, non-zero = resource-share / final-stats handshake
	std::uint8_t headerTail[0x20];      // +0x02..+0x21: kills, losses, current/max resources
	float        fTotalEnergyProduced;  // +0x22 -> PlayerStruct+0xAC
	float        fTotalEnergyConsumed;  // +0x26 -> PlayerStruct+0xBC
	float        fEnergyWasted;         // +0x2A -> PlayerStruct+0xCC
	float        fTotalMetalProduced;   // +0x2E -> PlayerStruct+0xB4
	float        fTotalMetalConsumed;   // +0x32 -> PlayerStruct+0xC4
	float        fMetalWasted;          // +0x36 -> PlayerStruct+0xD4
};
#pragma pack(pop)

static_assert(sizeof(ResourcePacket28) == 0x3A, "ResourcePacket28 size");
static_assert(offsetof(ResourcePacket28, flag) == 0x01, "ResourcePacket28.flag");
static_assert(offsetof(ResourcePacket28, fTotalEnergyProduced) == 0x22, "ResourcePacket28.fTotalEnergyProduced");
static_assert(offsetof(ResourcePacket28, fTotalEnergyConsumed) == 0x26, "ResourcePacket28.fTotalEnergyConsumed");
static_assert(offsetof(ResourcePacket28, fTotalMetalProduced) == 0x2E, "ResourcePacket28.fTotalMetalProduced");
static_assert(offsetof(ResourcePacket28, fTotalMetalConsumed) == 0x32, "ResourcePacket28.fTotalMetalConsumed");

struct ReplayEconomyRates
{
	float metalProduction = 0.f;
	float energyProduction = 0.f;
	float metalExpense = 0.f;
	float energyExpense = 0.f;
};

struct ReplayEconomySlot
{
	bool   haveSample = false;
	bool   haveRates = false;
	bool   prevRemoteClock = false;
	bool   isFunnel = false;
	int    dpid = 0;
	char   name[30] = {};
	double prevMetalProduced = 0.0;
	double prevEnergyProduced = 0.0;
	double prevMetalConsumed = 0.0;
	double prevEnergyConsumed = 0.0;
	int    prevSampleTick = 0;
	int    prevLocalGameTime = 0;
	int    seenInterval = 30;
	ReplayEconomyRates rates;
};

// Per-slot replay economy rate tracker derived from incoming 0x28 cumulative
// counters (Receive_PacketPlayerRes @0x457540) and the sender's 0x2C simulation
// tick (LastUnitStateTick). Strictly replay-only; callers gate on PlayingDemo.
class ReplayEconomyTracker
{
public:
	static constexpr int    kSlotCount = 10;
	static constexpr int    kMinSampleDeltaTicks = 30;
	static constexpr int    kSinglePeriodSnapMin = 90;
	static constexpr int    kSinglePeriodSnapMax = 180;
	static constexpr int    kBroadcastIntervalTicks = 120;
	static constexpr int    kMinStaleTicks = 300;
	static constexpr double kTicksPerResourceUpdate = 30.0;
	static constexpr float  kMaxReasonableRate = 1.0e7f;

	struct PacketResult
	{
		bool updatedRates = false;
		bool firstRatesForSlot = false;
		int  rawDt = 0;
		ReplayEconomyRates rates;
	};

	void Reset()
	{
		if (!m_active)
			return;
		m_slots = {};
		m_lastLocalGameTime = -1;
		m_active = false;
	}

	bool ResetIfTimeRolledBack(int localGameTime)
	{
		if (m_lastLocalGameTime >= 0 && localGameTime < m_lastLocalGameTime)
		{
			Reset();
			return true;
		}
		return false;
	}

	// Process one incoming 0x28 economy packet for `slot`.
	// Returns PacketResult::updatedRates == true whenever fresh per-second rates
	// were computed and should be written to PlayerStruct::PlayerRes.
	PacketResult RecordPacket(
		int slot,
		int dpid,
		const char* playerName,
		int localGameTime,
		int lastUnitStateTick,
		double rawMetalProduced,
		double rawEnergyProduced,
		double rawMetalConsumed,
		double rawEnergyConsumed,
		unsigned char flag,
		bool isFunnel)
	{
		PacketResult out;
		if (slot < 0 || slot >= kSlotCount || !playerName || !playerName[0])
			return out;
		if (!std::isfinite(rawMetalProduced) || !std::isfinite(rawEnergyProduced) ||
			!std::isfinite(rawMetalConsumed) || !std::isfinite(rawEnergyConsumed))
			return out;

		ResetIfTimeRolledBack(localGameTime);
		m_lastLocalGameTime = localGameTime;
		m_active = true;

		const double mProd = rawMetalProduced > 0.0 ? rawMetalProduced : 0.0;
		const double eProd = rawEnergyProduced > 0.0 ? rawEnergyProduced : 0.0;
		const double mCons = rawMetalConsumed > 0.0 ? rawMetalConsumed : 0.0;
		const double eCons = rawEnergyConsumed > 0.0 ? rawEnergyConsumed : 0.0;

		const bool remoteClock = lastUnitStateTick > 0;
		const int sampleTick = remoteClock ? lastUnitStateTick : localGameTime;

		ReplayEconomySlot& s = m_slots[slot];
		const bool reset = !s.haveSample ||
			s.dpid != dpid ||
			std::strncmp(s.name, playerName, sizeof(s.name) - 1) != 0 ||
			s.isFunnel != isFunnel ||
			localGameTime < s.prevLocalGameTime ||
			s.prevRemoteClock != remoteClock ||
			sampleTick < s.prevSampleTick ||
			mProd < s.prevMetalProduced ||
			eProd < s.prevEnergyProduced ||
			mCons < s.prevMetalConsumed ||
			eCons < s.prevEnergyConsumed;

		if (reset)
		{
			s = ReplayEconomySlot();
			if (flag == 0)
			{
				s.haveSample = true;
				s.prevRemoteClock = remoteClock;
				s.isFunnel = isFunnel;
				s.dpid = dpid;
				CopyName(s.name, playerName);
				s.prevMetalProduced = mProd;
				s.prevEnergyProduced = eProd;
				s.prevMetalConsumed = mCons;
				s.prevEnergyConsumed = eCons;
				s.prevSampleTick = sampleTick;
				s.prevLocalGameTime = localGameTime;
			}
			return out;
		}

		// Periodic economy broadcasts always have flag == 0; ignore flag != 0 handshake
		// packets (resource-share / final-stats handshakes) so they cannot distort intervals.
		if (flag != 0)
			return out;

		// UpdatePlayerEconomy steps once per 30 sender ticks; ignore duplicates or
		// sub-second packets without advancing the baseline. Regular periodic 0x28
		// broadcasts span 120 sender ticks (4 economy steps); snap single-period
		// jitter [90, 180) to 120 so replay speedup cannot inflate rates against viewer
		// GameTime, while keeping exact dt for off-cadence flag-0 broadcasts (e.g. the
		// victory-screen 0x28 at 0x42051f) and multi-period gaps.
		const int dt = sampleTick - s.prevSampleTick;
		if (dt < kMinSampleDeltaTicks)
			return out;
		const int effectiveDt = (dt >= kSinglePeriodSnapMin && dt < kSinglePeriodSnapMax)
			? kBroadcastIntervalTicks : dt;

		const double dmp = mProd - s.prevMetalProduced;
		const double dep = eProd - s.prevEnergyProduced;
		const double dmc = mCons - s.prevMetalConsumed;
		const double dec = eCons - s.prevEnergyConsumed;

		const float mp = static_cast<float>(dmp * kTicksPerResourceUpdate / effectiveDt);
		const float ep = static_cast<float>(dep * kTicksPerResourceUpdate / effectiveDt);
		const float me = static_cast<float>(dmc * kTicksPerResourceUpdate / effectiveDt);
		const float ee = static_cast<float>(dec * kTicksPerResourceUpdate / effectiveDt);

		if (mp >= 0.f && ep >= 0.f && me >= 0.f && ee >= 0.f &&
			mp < kMaxReasonableRate && ep < kMaxReasonableRate &&
			me < kMaxReasonableRate && ee < kMaxReasonableRate)
		{
			out.firstRatesForSlot = !s.haveRates;
			s.rates.metalProduction = mp;
			s.rates.energyProduction = ep;
			s.rates.metalExpense = me;
			s.rates.energyExpense = ee;
			s.haveRates = true;
			out.updatedRates = true;
			out.rawDt = dt;
			out.rates = s.rates;
		}

		s.seenInterval = (std::max)(1, localGameTime - s.prevLocalGameTime);
		s.prevMetalProduced = mProd;
		s.prevEnergyProduced = eProd;
		s.prevMetalConsumed = mCons;
		s.prevEnergyConsumed = eCons;
		s.prevSampleTick = sampleTick;
		s.prevLocalGameTime = localGameTime;
		return out;
	}

	// Evaluate whether a remote/funnel slot's PlayerRes rate fields should be zeroed
	// for HUD display (defeated, 0 units remaining after spawning, stale packet stream,
	// slot identity change, or GameTime rollback).
	// Preserves `haveSample` and `isFunnel` on defeat/stale so defeated funnel players
	// stay recognized in replay totals.
	bool ShouldZeroRatesForHud(
		int slot,
		int dpid,
		const char* playerName,
		int localGameTime,
		bool playerActive,
		int wholeUnitsCreated,
		int currentUnits)
	{
		if (slot < 0 || slot >= kSlotCount)
			return false;

		if (ResetIfTimeRolledBack(localGameTime))
			return true;

		ReplayEconomySlot& s = m_slots[slot];
		const bool defeated = !playerActive || (wholeUnitsCreated > 0 && currentUnits <= 0);
		if (!s.haveSample)
			return defeated;

		const bool identityChanged =
			s.dpid != dpid ||
			!playerName || !playerName[0] ||
			std::strncmp(s.name, playerName, sizeof(s.name) - 1) != 0;
		if (identityChanged)
		{
			s = ReplayEconomySlot();
			return true;
		}

		const int staleLimit = (std::max)(kMinStaleTicks, s.seenInterval * 4);
		const bool stale = s.haveRates && (localGameTime - s.prevLocalGameTime) > staleLimit;
		if (defeated || stale)
		{
			s.haveRates = false;
			s.rates = ReplayEconomyRates();
			return true;
		}

		return false;
	}

	bool HasFunnelSample(int slot, int dpid, int localGameTime)
	{
		if (slot < 0 || slot >= kSlotCount)
			return false;
		ResetIfTimeRolledBack(localGameTime);
		const ReplayEconomySlot& s = m_slots[slot];
		return s.isFunnel && s.haveSample && s.dpid == dpid;
	}

	bool TryGetFunnelRates(int slot, int dpid, int localGameTime, ReplayEconomyRates& out)
	{
		if (slot < 0 || slot >= kSlotCount)
			return false;
		ResetIfTimeRolledBack(localGameTime);
		const ReplayEconomySlot& s = m_slots[slot];
		if (!s.isFunnel || !s.haveRates || s.dpid != dpid)
			return false;
		out = s.rates;
		return true;
	}

	bool IsActive() const { return m_active; }
	const ReplayEconomySlot& Slot(int slot) const { return m_slots[slot]; }

private:
	static void CopyName(char (&dst)[30], const char* src)
	{
		std::memset(dst, 0, sizeof(dst));
		if (!src) return;
		for (std::size_t i = 0; i + 1 < sizeof(dst) && src[i] != '\0'; ++i)
			dst[i] = src[i];
	}

	std::array<ReplayEconomySlot, kSlotCount> m_slots{};
	int  m_lastLocalGameTime = -1;
	bool m_active = false;
};
