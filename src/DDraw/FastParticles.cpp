#include "config.h"
#include "FastParticles.h"

#if HARDWARE_RENDERER_ENABLE && FAST_SIMULATION_ENABLE

#include "FunctionPatch.h"
#include "HardwareFrameBridge.h"
#include "hook/hook.h"
#include "IncreaseSfxLimit.h"
#include "LimitCrack.h"
#include "ModelRenderer.h"
#include "NativeStockDraws.h"
#include "ParticleWalk.h"
#include "TAConfig.h"
#include "TeamColorNanolathe.h"
#include "iddrawsurface.h"
#include "tamem.h"
#include "tafunctions.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>

namespace
{
	struct Pos3 { int32_t x, alt, z; };
	struct Box6 { int32_t minX, minAlt, minZ, maxX, maxAlt, maxZ; };

	constexpr unsigned kLayers = 10u;
	constexpr unsigned kWindHistory = 4096u;
	constexpr unsigned kWindMask = kWindHistory - 1u;
	constexpr size_t kMaxNanoBurstsCeiling = 16384u;
	constexpr size_t kMaxDotsCeiling = 32768u;
	constexpr size_t kMaxSpritesCeiling = 32768u;
	constexpr size_t kMaxPeriodicCeiling = 4096u;
	constexpr size_t kMaxInfiniteSmokeCeiling = 4096u;
	constexpr size_t kMaxOnscreenSpritesCeiling = 4096u;

	// Per-layer storage caps configured from SfxLimit in Install() (clamped to
	// the ceilings above so lowered SfxLimit values thin out particles as stock
	// LimitCrack does, while extreme values stay bounded).
	size_t g_maxNanoBurstsPerLayer = 16000u;
	size_t g_maxDotsPerLayer = 32000u;
	size_t g_maxSpritesPerLayer = 16000u;
	size_t g_maxPeriodicPerLayer = kMaxPeriodicCeiling;
	size_t g_maxInfiniteSmokePerLayer = kMaxInfiniteSmokeCeiling;
	size_t g_maxOnscreenSpritesPerLayer = kMaxOnscreenSpritesCeiling;

	constexpr uint8_t kFlagMovedOnSpawnTick = 1u;

	constexpr BYTE kSeqSmokeGray = 0;
	constexpr BYTE kSeqSmokeDark = 1;
	constexpr BYTE kSeqFireFlare = 2;

	constexpr BYTE kSpriteSmoke2 = 0;
	constexpr BYTE kSpriteFire = 1;
	constexpr BYTE kSpriteFlare = 2;

	constexpr BYTE kPeriodicSmoke2 = 0;
	constexpr BYTE kPeriodicFire = 1;
	constexpr BYTE kPeriodicWake = 2;
	constexpr BYTE kPeriodicFlare = 3;

	struct NanoBurst
	{
		int32_t srcLoX, srcLoAlt, srcLoZ;
		int32_t srcSpanX, srcSpanAlt, srcSpanZ;
		int32_t dstLoX, dstLoAlt, dstLoZ;
		int32_t dstSpanX, dstSpanAlt, dstSpanZ;
		int16_t minX, maxX, minY, maxY;
		uint32_t spawnTick;
		uint32_t maxEndTick;
		uint32_t seed;
		uint16_t streamCursor;
		uint8_t playerColor; // 0..9 when TeamColorNanolathe active, else 0xFF
		uint8_t pad;
	};

	struct WakeDot
	{
		int32_t x0, alt0, z0;
		int32_t vx, valt, vz;
		uint32_t spawnTick;
		uint32_t endTick;
		uint16_t period;
		uint8_t dirPos; // 1 = 0x61..0x67, 0 = 0x67..0x61
		uint8_t flags;  // kFlagMovedOnSpawnTick
	};

	struct SpriteParticle
	{
		int32_t x0, alt0, z0;
		int32_t vx, valt, vz;   // unused for Smoke2 (uses wind prefix sum)
		uint32_t spawnTick;
		uint32_t endTick;
		uint16_t paramA;        // Smoke2: reset; Fire: frameDelay; Flare: startFrame
		uint16_t paramB;        // Smoke2: periodQ4; Fire/Flare: maxFrame
		uint8_t kind;           // kSpriteSmoke2 / kSpriteFire / kSpriteFlare
		uint8_t seqKind;        // kSeqSmokeGray / kSeqSmokeDark / kSeqFireFlare
		uint8_t nframes;        // Smoke2: frame count limit
		uint8_t flags;          // kFlagMovedOnSpawnTick
	};

	struct PeriodicEmitter
	{
		Pos3 from;
		Pos3 step;              // velocity for Fire/Wake/Flare
		uint32_t nextSpawnTick;
		uint32_t endTick;
		uint16_t period;
		uint16_t paramA;        // Smoke2: reset; Fire: frameDelay; Flare: durationTicks; Wake: period
		uint8_t kind;           // kPeriodic*
		uint8_t seqKind;        // Smoke2: gray/dark
		uint8_t maxFrames;      // Smoke2: maxFrames cap
		uint8_t dirPos;         // Wake: dirPos
	};

	struct InfiniteSmokeEmitter
	{
		Pos3 pos;
		uint32_t startTick;
		uint32_t seed;
		uint8_t maxFrames;
		uint8_t pad[3];
	};

	struct WindSample
	{
		int64_t cumX;
		int64_t cumZ;
		int64_t cumRise2;
		int64_t cumRise4;
	};

	struct LayerStore
	{
		std::vector<NanoBurst> nanoBursts;
		std::vector<WakeDot> wakeDots;
		std::vector<SpriteParticle> sprites;
		std::vector<PeriodicEmitter> periodic;
		std::vector<InfiniteSmokeEmitter> infiniteSmoke;
		uint32_t lastPruneTick = 0;
	};

	struct ParticleFog
	{
		const BYTE* cells = nullptr;
		unsigned width = 0, height = 0, player = 0;
		bool byteGrid = false;
	};

	LayerStore g_layers[kLayers];
	WindSample g_wind[kWindHistory];
	uint32_t g_windHeadTick = 0;
	bool g_windInitialized = false;
	uint32_t g_rngState = 0x6D2B79F5u;
	uint32_t g_infiniteSeed = 0x13579BDFu;
	uint32_t g_debrisLastTick = 0xFFFFFFFFu;
	bool g_inDrawExplosions = false;
	bool g_debrisEmitAllowed = false;
	bool g_installed = false;

	// Scratch buffers reused across draws to avoid per-frame allocations.
	std::vector<HardwareFrameBridge::ParticleDot> g_dotScratch;
	std::vector<HardwareFrameBridge::BattleDraw> g_spriteScratch;

	struct CpuSpriteDraw { const BYTE* sequence; int frame; SHORT sx; SHORT sy; };
	std::vector<CpuSpriteDraw> g_cpuSpriteScratch;

	typedef int(__stdcall* GetGroundHeightFn)(const Pos3* pos);
	typedef const void*(__stdcall* GafGetFrameFn)(const BYTE* seq, int frame);
	typedef void(__stdcall* AlphaCompsteFn)(const void* target, const void* frameHeader, int x, int y);
	typedef int(__stdcall* GafNumFramesFn)(const BYTE* seq);
	typedef void(__cdecl* TeardownFn)();
	typedef void(__stdcall* DrawExplosionsFn)(void* targetPtr);

	__forceinline uint32_t NextRng(uint32_t& state)
	{
		uint32_t x = state;
		x ^= x << 13;
		x ^= x >> 17;
		x ^= x << 5;
		state = x ? x : 0x9E3779B9u;
		return state;
	}

	__forceinline uint32_t Rng15(uint32_t& state)
	{
		return NextRng(state) & 0x7FFFu;
	}

	__forceinline uint32_t HashU32(uint32_t x)
	{
		x ^= x >> 16;
		x *= 0x7FEB352Du;
		x ^= x >> 15;
		x *= 0x846CA68Bu;
		x ^= x >> 16;
		return x;
	}

	__forceinline const TAdynmemStruct* GetTADynmem()
	{
		return *TAmainStruct_PtrPtr;
	}

	__forceinline const BYTE* GetRoot()
	{
		return reinterpret_cast<const BYTE*>(GetTADynmem());
	}

	__forceinline uint32_t GetGameTime(const BYTE* root)
	{
		return static_cast<uint32_t>(reinterpret_cast<const TAdynmemStruct*>(root)->GameTime);
	}

	__forceinline bool ParticlesDisabled()
	{
		return *reinterpret_cast<const BYTE*>(0x0051E608u) != 0;
	}

	__forceinline int WholePixel(int32_t fixed)
	{
		return static_cast<int>(static_cast<SHORT>(static_cast<uint32_t>(fixed) >> 16));
	}

	const BYTE* GetSequence(const BYTE* root, BYTE seqKind)
	{
		const auto* ta = reinterpret_cast<const TAdynmemStruct*>(root);
		const _GAFSequence* seq = (seqKind == kSeqSmokeGray) ? ta->SmokeGrayGaf
			: (seqKind == kSeqSmokeDark) ? ta->SmokeDarkGaf : ta->FlareFireGaf;
		return reinterpret_cast<const BYTE*>(seq);
	}

	int GetSequenceFrameCount(const BYTE* root, BYTE seqKind)
	{
		const BYTE* seq = GetSequence(root, seqKind);
		if (!seq) return 0;
		return static_cast<int>(*reinterpret_cast<const WORD*>(seq));
	}

	void ResetAllState()
	{
		for (unsigned i = 0; i < kLayers; ++i)
		{
			g_layers[i].nanoBursts.clear();
			g_layers[i].wakeDots.clear();
			g_layers[i].sprites.clear();
			g_layers[i].periodic.clear();
			g_layers[i].infiniteSmoke.clear();
			g_layers[i].lastPruneTick = 0;
		}
		g_windInitialized = false;
		g_windHeadTick = 0;
		g_debrisLastTick = 0xFFFFFFFFu;
		g_debrisEmitAllowed = false;
	}

	void SyncWindToTick(const BYTE* root, uint32_t now)
	{
		if (!g_windInitialized)
		{
			g_wind[now & kWindMask] = { 0, 0, 0, 0 };
			g_windHeadTick = now;
			g_windInitialized = true;
			return;
		}
		if (now == g_windHeadTick) return;
		if (now < g_windHeadTick || (now - g_windHeadTick) > 1024u)
		{
			// New game, map reload, or large time jump.
			ResetAllState();
			g_wind[now & kWindMask] = { 0, 0, 0, 0 };
			g_windHeadTick = now;
			g_windInitialized = true;
			return;
		}

		const auto* ta = reinterpret_cast<const TAdynmemStruct*>(root);
		const int64_t dx = static_cast<int64_t>(static_cast<int32_t>(ta->field_37ECC)) << 3;
		const int64_t dz = static_cast<int64_t>(static_cast<int32_t>(ta->field_37ED4)) << 3;
		const int32_t rise = static_cast<int32_t>(ta->Gravity);
		const int64_t dr2 = static_cast<int64_t>(rise) << 2;
		const int64_t dr4 = static_cast<int64_t>(rise) << 4;

		WindSample cur = g_wind[g_windHeadTick & kWindMask];
		while (g_windHeadTick < now)
		{
			++g_windHeadTick;
			cur.cumX += dx;
			cur.cumZ += dz;
			cur.cumRise2 += dr2;
			cur.cumRise4 += dr4;
			g_wind[g_windHeadTick & kWindMask] = cur;
		}
	}

	void GetWindDelta(uint32_t spawnTick, uint32_t now, bool fastRise, int32_t& outDx, int32_t& outDAlt, int32_t& outDz)
	{
		if (now <= spawnTick || !g_windInitialized || (now - spawnTick) >= kWindHistory)
		{
			outDx = 0;
			outDAlt = 0;
			outDz = 0;
			return;
		}
		const WindSample& a = g_wind[spawnTick & kWindMask];
		const WindSample& b = g_wind[now & kWindMask];
		outDx = static_cast<int32_t>(b.cumX - a.cumX);
		outDz = static_cast<int32_t>(b.cumZ - a.cumZ);
		outDAlt = static_cast<int32_t>(fastRise ? (b.cumRise4 - a.cumRise4) : (b.cumRise2 - a.cumRise2));
	}

	template <typename T, typename AlivePred>
	void CompactVector(std::vector<T>& vec, AlivePred isAlive)
	{
		size_t write = 0;
		const size_t n = vec.size();
		for (size_t read = 0; read < n; ++read)
		{
			if (isAlive(vec[read]))
			{
				if (write != read) vec[write] = vec[read];
				++write;
			}
		}
		vec.resize(write);
	}

	template <typename T, typename AlivePred>
	void EnforceCap(std::vector<T>& vec, size_t maxCount, AlivePred isAlive)
	{
		if (vec.size() < maxCount) return;
		CompactVector(vec, isAlive);
		if (vec.size() >= maxCount)
		{
			const size_t drop = (std::max<size_t>)(1u, maxCount / 32u);
			if (drop < vec.size())
			{
				memmove(vec.data(), vec.data() + drop, (vec.size() - drop) * sizeof(T));
				vec.resize(vec.size() - drop);
			}
			else
			{
				vec.clear();
			}
		}
	}

	void PushSmoke2Puff(LayerStore& store, const Pos3& pos, uint32_t spawnTick,
		int reset, int maxFrames, BYTE seqKind)
	{
		if (g_maxSpritesPerLayer == 0u) return;
		if (reset <= 0) reset = 7;
		if (maxFrames < 1) return;
		int nframes = maxFrames;
		if (maxFrames > 2)
		{
			nframes = 2 + static_cast<int>((static_cast<int64_t>(Rng15(g_rngState)) * (maxFrames - 2)) >> 15);
		}
		if (nframes < 1) nframes = 1;

		// Match TA's per-frame countdown: first frame lasts `reset` ticks, each subsequent frame
		// lasts `(reset / 2) + rand() * (reset / 2) / 32768` ticks (mean = reset * 0.75).
		const int half = (std::max)(1, reset / 2);
		const int periodQ4 = (half << 4) + static_cast<int>((static_cast<int64_t>(Rng15(g_rngState)) * (half << 4)) >> 15);
		const int safePeriodQ4 = (std::max)(16, periodQ4);
		const uint32_t totalTicks = static_cast<uint32_t>(reset)
			+ (nframes > 1 ? static_cast<uint32_t>((((nframes - 1) * safePeriodQ4) + 15) >> 4) : 0u);
		const uint32_t endTick = spawnTick + (totalTicks > 0 ? totalTicks - 1u : 0u);

		EnforceCap(store.sprites, g_maxSpritesPerLayer, [spawnTick](const SpriteParticle& p) { return spawnTick <= p.endTick; });
		SpriteParticle p = {};
		p.x0 = pos.x;
		p.alt0 = pos.alt;
		p.z0 = pos.z;
		p.spawnTick = spawnTick;
		p.endTick = endTick;
		p.paramA = static_cast<uint16_t>((std::min)(65535, reset));
		p.paramB = static_cast<uint16_t>((std::min)(65535, safePeriodQ4));
		p.kind = kSpriteSmoke2;
		p.seqKind = seqKind;
		p.nframes = static_cast<uint8_t>((std::min)(255, nframes));
		store.sprites.push_back(p);
	}

	void PushFireParticle(LayerStore& store, const Pos3& pos, const Pos3& step,
		uint32_t spawnTick, uint32_t endTick, int frameDelay, int maxFrame, bool movedOnSpawnTick)
	{
		if (g_maxSpritesPerLayer == 0u || maxFrame < 1) return;
		if (frameDelay < 1) frameDelay = 1;
		EnforceCap(store.sprites, g_maxSpritesPerLayer, [spawnTick](const SpriteParticle& p) { return spawnTick <= p.endTick; });
		SpriteParticle p = {};
		p.x0 = pos.x;
		p.alt0 = pos.alt;
		p.z0 = pos.z;
		p.vx = step.x;
		p.valt = step.alt;
		p.vz = step.z;
		p.spawnTick = spawnTick;
		p.endTick = endTick;
		p.paramA = static_cast<uint16_t>((std::min)(65535, frameDelay));
		p.paramB = static_cast<uint16_t>((std::min)(65535, maxFrame));
		p.kind = kSpriteFire;
		p.seqKind = kSeqFireFlare;
		p.flags = movedOnSpawnTick ? kFlagMovedOnSpawnTick : 0u;
		store.sprites.push_back(p);
	}

	void PushFlareParticle(LayerStore& store, const Pos3& pos, const Pos3& step,
		uint32_t spawnTick, uint32_t durationTicks, int maxFrame, bool movedOnSpawnTick)
	{
		if (g_maxSpritesPerLayer == 0u || maxFrame < 1) return;
		const int startFrame = static_cast<int>((static_cast<int64_t>(Rng15(g_rngState)) * maxFrame) >> 15);
		EnforceCap(store.sprites, g_maxSpritesPerLayer, [spawnTick](const SpriteParticle& p) { return spawnTick <= p.endTick; });
		SpriteParticle p = {};
		p.x0 = pos.x;
		p.alt0 = pos.alt;
		p.z0 = pos.z;
		p.vx = step.x;
		p.valt = step.alt;
		p.vz = step.z;
		p.spawnTick = spawnTick;
		p.endTick = spawnTick + durationTicks;
		p.paramA = static_cast<uint16_t>((std::min)(65535, startFrame));
		p.paramB = static_cast<uint16_t>((std::min)(65535, maxFrame));
		p.kind = kSpriteFlare;
		p.seqKind = kSeqFireFlare;
		p.flags = movedOnSpawnTick ? kFlagMovedOnSpawnTick : 0u;
		store.sprites.push_back(p);
	}

	void PushWakeDot(LayerStore& store, const Pos3& basePos, const Pos3& step,
		uint32_t spawnTick, int period, uint8_t dirPos, bool movedOnSpawnTick)
	{
		if (g_maxDotsPerLayer == 0u) return;
		const int safePeriod = (period > 0) ? period : 1;
		// Exact jitter from 0x4749D9: high word += (rand() * 7 / 32768) - 3.
		const int jx = static_cast<int>((static_cast<int64_t>(Rng15(g_rngState)) * 7) >> 15) - 3;
		const int ja = static_cast<int>((static_cast<int64_t>(Rng15(g_rngState)) * 7) >> 15) - 3;
		const int jz = static_cast<int>((static_cast<int64_t>(Rng15(g_rngState)) * 7) >> 15) - 3;

		EnforceCap(store.wakeDots, g_maxDotsPerLayer, [spawnTick](const WakeDot& d) { return spawnTick <= d.endTick; });
		WakeDot d = {};
		d.x0 = basePos.x + (jx << 16);
		d.alt0 = basePos.alt + (ja << 16);
		d.z0 = basePos.z + (jz << 16);
		d.vx = step.x;
		d.valt = step.alt;
		d.vz = step.z;
		d.spawnTick = spawnTick;
		d.endTick = spawnTick + 6u * static_cast<uint32_t>(safePeriod);
		d.period = static_cast<uint16_t>((std::min)(65535, safePeriod));
		d.dirPos = dirPos;
		d.flags = movedOnSpawnTick ? kFlagMovedOnSpawnTick : 0u;
		store.wakeDots.push_back(d);
	}

	void ShrinkNanoAxis(int32_t lo, int32_t hi, int32_t& outLo, int32_t& outSpan)
	{
		const int32_t diff = hi - lo;
		const int32_t a = lo + static_cast<int32_t>((static_cast<int64_t>(diff) * 4) / 11);
		const int32_t b = lo + static_cast<int32_t>((static_cast<int64_t>(diff) * 7) / 11);
		outLo = a;
		outSpan = b - a;
	}

	int PushNanoBurstInternal(const Box6& srcBox, const Box6& dstBox, const Pos3* colorSourcePos, int layerArg)
	{
		if (ParticlesDisabled()) return 0;
		const int layer = static_cast<SHORT>(layerArg);
		if (layer < 0 || layer >= static_cast<int>(kLayers)) return 0;
		const BYTE* root = GetRoot();
		if (!root) return 0;
		const uint32_t now = GetGameTime(root);
		SyncWindToTick(root, now);

		NanoBurst b = {};
		ShrinkNanoAxis(srcBox.minX, srcBox.maxX, b.srcLoX, b.srcSpanX);
		ShrinkNanoAxis(srcBox.minAlt, srcBox.maxAlt, b.srcLoAlt, b.srcSpanAlt);
		ShrinkNanoAxis(srcBox.minZ, srcBox.maxZ, b.srcLoZ, b.srcSpanZ);
		ShrinkNanoAxis(dstBox.minX, dstBox.maxX, b.dstLoX, b.dstSpanX);
		ShrinkNanoAxis(dstBox.minAlt, dstBox.maxAlt, b.dstLoAlt, b.dstSpanAlt);
		ShrinkNanoAxis(dstBox.minZ, dstBox.maxZ, b.dstLoZ, b.dstSpanZ);

		const int sMinX = WholePixel(b.srcLoX), sMaxX = WholePixel(b.srcLoX + b.srcSpanX);
		const int dMinX = WholePixel(b.dstLoX), dMaxX = WholePixel(b.dstLoX + b.dstSpanX);
		const int sMinA = WholePixel(b.srcLoAlt), sMaxA = WholePixel(b.srcLoAlt + b.srcSpanAlt);
		const int dMinA = WholePixel(b.dstLoAlt), dMaxA = WholePixel(b.dstLoAlt + b.dstSpanAlt);
		const int sMinZ = WholePixel(b.srcLoZ), sMaxZ = WholePixel(b.srcLoZ + b.srcSpanZ);
		const int dMinZ = WholePixel(b.dstLoZ), dMaxZ = WholePixel(b.dstLoZ + b.dstSpanZ);

		const int loX = (std::min)((std::min)(sMinX, sMaxX), (std::min)(dMinX, dMaxX));
		const int hiX = (std::max)((std::max)(sMinX, sMaxX), (std::max)(dMinX, dMaxX));
		const int loA = (std::min)((std::min)(sMinA, sMaxA), (std::min)(dMinA, dMaxA));
		const int hiA = (std::max)((std::max)(sMinA, sMaxA), (std::max)(dMinA, dMaxA));
		const int loZ = (std::min)((std::min)(sMinZ, sMaxZ), (std::min)(dMinZ, dMaxZ));
		const int hiZ = (std::max)((std::max)(sMinZ, sMaxZ), (std::max)(dMinZ, dMaxZ));

		const int minY = loZ - (hiA >> 1) - 6;
		const int maxY = hiZ - (loA >> 1) + 6;

		const int maxDx = hiX - loX;
		const int maxDa = hiA - loA;
		const int maxDz = hiZ - loZ;
		const int upperDistPx = maxDx + maxDa + maxDz;
		const uint32_t maxDur = static_cast<uint32_t>((upperDistPx >> 2) + 3);

		b.minX = static_cast<int16_t>((std::max)(-32768, (std::min)(32767, loX - 6)));
		b.maxX = static_cast<int16_t>((std::max)(-32768, (std::min)(32767, hiX + 6)));
		b.minY = static_cast<int16_t>((std::max)(-32768, (std::min)(32767, minY)));
		b.maxY = static_cast<int16_t>((std::max)(-32768, (std::min)(32767, maxY)));
		b.spawnTick = now;
		b.maxEndTick = now + 1u + maxDur;
		b.seed = NextRng(g_rngState);

		b.playerColor = 0xFF;
		b.streamCursor = 0;
		if (TeamColorNanolathe::IsEnabled() && colorSourcePos)
		{
			Position_Dword pos = {};
			static_assert(sizeof(Position_Dword) >= 12, "Position_Dword layout");
			memcpy(&pos, colorSourcePos, 12);
			const BYTE pc = TeamColorNanolathe::ResolveNanolathePlayerColor(&pos);
			if (pc < 10)
			{
				b.playerColor = pc;
				b.streamCursor = static_cast<uint16_t>(TeamColorNanolathe::ReserveStreamCursor(pc, 10u) & 0xFFFFu);
			}
		}

		if (g_maxNanoBurstsPerLayer == 0u) return 0;
		LayerStore& store = g_layers[layer];
		EnforceCap(store.nanoBursts, g_maxNanoBurstsPerLayer, [now](const NanoBurst& item) { return now <= item.maxEndTick; });
		store.nanoBursts.push_back(b);
		return 1;
	}

	// =========================================================================
	// All 13 TA Particle Emitter Replacements (stdcall, exact stack cleanup)
	// Return 1 when emitted and 0 when particles are disabled or inputs fail,
	// keeping eax deterministic for callers such as the recorder's EMIT_SFX
	// COB extension (COB_extensions.pas).
	// =========================================================================

	int __stdcall EmitFlare(const Pos3* from, const Pos3* to, int life, int layerArg)
	{
		if (ParticlesDisabled() || !from || !to) return 0;
		const int layer = static_cast<SHORT>(layerArg);
		if (layer < 0 || layer >= static_cast<int>(kLayers)) return 0;
		const BYTE* root = GetRoot();
		if (!root) return 0;
		const uint32_t now = GetGameTime(root);
		SyncWindToTick(root, now);

		const int32_t dx = to->x - from->x;
		const int32_t da = to->alt - from->alt;
		const int32_t dz = to->z - from->z;
		const double dist = sqrt(static_cast<double>(dx) * dx + static_cast<double>(da) * da + static_cast<double>(dz) * dz);
		const int dur = static_cast<int>(static_cast<int16_t>((static_cast<int64_t>(dist) << 16) / 0x50000 >> 16));
		if (dur <= 0) return 0;

		const Pos3 step = { dx / dur, da / dur, dz / dur };
		const int maxFrame = GetSequenceFrameCount(root, kSeqFireFlare) - 1;
		if (maxFrame < 1) return 0;

		LayerStore& store = g_layers[layer];
		PushFlareParticle(store, *from, step, now, static_cast<uint32_t>(dur), maxFrame, !g_inDrawExplosions);
		if (life >= 10 && g_maxPeriodicPerLayer > 0u)
		{
			EnforceCap(store.periodic, g_maxPeriodicPerLayer, [now](const PeriodicEmitter& e) { return e.nextSpawnTick <= e.endTick; });
			PeriodicEmitter e = {};
			e.from = *from;
			e.step = step;
			e.nextSpawnTick = now + 10u;
			e.endTick = now + static_cast<uint32_t>(life);
			e.period = 10u;
			e.paramA = static_cast<uint16_t>((std::min)(65535, dur));
			e.kind = kPeriodicFlare;
			store.periodic.push_back(e);
		}
		return 1;
	}

	int __stdcall EmitNano(const Pos3* fromPos, const Box6* toBox, int layerArg)
	{
		if (!fromPos || !toBox) return 0;
		const Box6 srcBox = { fromPos->x, fromPos->alt, fromPos->z, fromPos->x, fromPos->alt, fromPos->z };
		return PushNanoBurstInternal(srcBox, *toBox, fromPos, layerArg);
	}

	int __stdcall EmitNanoReverse(const Box6* fromBox, const Pos3* toPos, int layerArg)
	{
		if (!fromBox || !toPos) return 0;
		const Box6 dstBox = { toPos->x, toPos->alt, toPos->z, toPos->x, toPos->alt, toPos->z };
		return PushNanoBurstInternal(*fromBox, dstBox, toPos, layerArg);
	}

	// Retail 0x472330(from, to, period, life, layer) -> Fire::Init 0x4742C0(from, to, period, life).
	int __stdcall EmitFire(const Pos3* from, const Pos3* to, int frameDelay, int life, int layerArg)
	{
		if (ParticlesDisabled() || !from || !to || life <= 0) return 0;
		const int layer = static_cast<SHORT>(layerArg);
		if (layer < 0 || layer >= static_cast<int>(kLayers)) return 0;
		const BYTE* root = GetRoot();
		if (!root) return 0;
		const uint32_t now = GetGameTime(root);
		SyncWindToTick(root, now);

		const int maxFrame = GetSequenceFrameCount(root, kSeqFireFlare) - 1;
		if (maxFrame < 1) return 0;
		const int safeDelay = (frameDelay > 0) ? frameDelay : 1;

		// Exact step from 0x47432C..0x47438B: (d * floor(2^32 / (life << 16))) >> 16.
		const int64_t inv = (1LL << 32) / (static_cast<int64_t>(life) << 16);
		const Pos3 step = {
			static_cast<int32_t>((static_cast<int64_t>(to->x - from->x) * inv) >> 16),
			static_cast<int32_t>((static_cast<int64_t>(to->alt - from->alt) * inv) >> 16),
			static_cast<int32_t>((static_cast<int64_t>(to->z - from->z) * inv) >> 16)
		};
		const uint32_t endTick = now + static_cast<uint32_t>(life);
		LayerStore& store = g_layers[layer];
		PushFireParticle(store, *from, step, now, endTick, safeDelay, maxFrame, !g_inDrawExplosions);
		if (life == 1)
		{
			PushFireParticle(store, *from, step, now + 1u, endTick, safeDelay, maxFrame, false);
		}
		else if (g_maxPeriodicPerLayer > 0u)
		{
			EnforceCap(store.periodic, g_maxPeriodicPerLayer, [now](const PeriodicEmitter& e) { return e.nextSpawnTick <= e.endTick; });
			PeriodicEmitter e = {};
			e.from = *from;
			e.step = step;
			e.nextSpawnTick = now + 1u;
			e.endTick = endTick;
			e.period = 1u;
			e.paramA = static_cast<uint16_t>((std::min)(65535, safeDelay));
			e.kind = kPeriodicFire;
			store.periodic.push_back(e);
		}
		return 1;
	}

	// Retail 0x472430 / 0x472530(from, to, period, layer) -> Wake::Init 0x474760(from, to, period, life=1, dir).
	int EmitWakeCommon(const Pos3* from, const Pos3* to, int period, int layerArg, uint8_t dirPos)
	{
		if (ParticlesDisabled() || !from || !to) return 0;
		const int layer = static_cast<SHORT>(layerArg);
		if (layer < 0 || layer >= static_cast<int>(kLayers)) return 0;
		const BYTE* root = GetRoot();
		if (!root) return 0;
		const uint32_t now = GetGameTime(root);
		SyncWindToTick(root, now);

		const int safePeriod = (period > 0) ? period : 1;
		const int32_t dx = to->x - from->x;
		const int32_t da = to->alt - from->alt;
		const int32_t dz = to->z - from->z;
		const double dist = sqrt(static_cast<double>(dx) * dx + static_cast<double>(da) * da + static_cast<double>(dz) * dz);
		const int64_t speedScale = (static_cast<int64_t>(dist) * 0x20000LL) >> 16;
		Pos3 step = { 0, 0, 0 };
		if (speedScale > 0)
		{
			const int64_t inv = (1LL << 32) / speedScale;
			step.x = static_cast<int32_t>((static_cast<int64_t>(dx) * inv) >> 16);
			step.alt = static_cast<int32_t>((static_cast<int64_t>(da) * inv) >> 16);
			step.z = static_cast<int32_t>((static_cast<int64_t>(dz) * inv) >> 16);
		}

		// Stock wake emitter life is always 1: spawns 2 dots (now and now+1), each living 6*period ticks.
		LayerStore& store = g_layers[layer];
		PushWakeDot(store, *from, step, now, safePeriod, dirPos, !g_inDrawExplosions);
		PushWakeDot(store, *from, step, now + 1u, safePeriod, dirPos, false);
		return 1;
	}

	int __stdcall EmitWake(const Pos3* from, const Pos3* to, int period, int layerArg)
	{
		return EmitWakeCommon(from, to, period, layerArg, 1);
	}

	int __stdcall EmitBubbles(const Pos3* from, const Pos3* to, int period, int layerArg)
	{
		return EmitWakeCommon(from, to, period, layerArg, 0);
	}

	int EmitSmoke2Common(const Pos3* pos, int maxFramesArg, int spawnPeriod, int reset, int life, BYTE seqKind, int layerArg)
	{
		if (ParticlesDisabled() || !pos) return 0;
		const int layer = static_cast<SHORT>(layerArg);
		if (layer < 0 || layer >= static_cast<int>(kLayers)) return 0;
		const BYTE* root = GetRoot();
		if (!root) return 0;
		const uint32_t now = GetGameTime(root);
		SyncWindToTick(root, now);

		const int seqMax = GetSequenceFrameCount(root, seqKind) - 1;
		if (seqMax < 1) return 0;
		int maxFrames = seqMax;
		if (maxFramesArg > 0 && maxFramesArg < maxFrames) maxFrames = maxFramesArg;
		const int safeReset = (reset > 0) ? reset : 7;
		const int safePeriod = (spawnPeriod > 0) ? spawnPeriod : 1;

		LayerStore& store = g_layers[layer];
		PushSmoke2Puff(store, *pos, now, safeReset, maxFrames, seqKind);
		if (life > 0 && static_cast<uint32_t>(safePeriod) <= static_cast<uint32_t>(life) && g_maxPeriodicPerLayer > 0u)
		{
			EnforceCap(store.periodic, g_maxPeriodicPerLayer, [now](const PeriodicEmitter& e) { return e.nextSpawnTick <= e.endTick; });
			PeriodicEmitter e = {};
			e.from = *pos;
			e.nextSpawnTick = now + static_cast<uint32_t>(safePeriod);
			e.endTick = now + static_cast<uint32_t>(life);
			e.period = static_cast<uint16_t>((std::min)(65535, safePeriod));
			e.paramA = static_cast<uint16_t>((std::min)(65535, safeReset));
			e.kind = kPeriodicSmoke2;
			e.seqKind = seqKind;
			e.maxFrames = static_cast<uint8_t>((std::min)(255, maxFrames));
			store.periodic.push_back(e);
		}
		return 1;
	}

	int __stdcall EmitSmokeGrayEx(const Pos3* pos, int spawnPeriod, int life, int layerArg)
	{
		return EmitSmoke2Common(pos, 0, spawnPeriod, 0, life, kSeqSmokeGray, layerArg);
	}

	int __stdcall EmitSmokeDarkEx(const Pos3* pos, int spawnPeriod, int life, int layerArg)
	{
		return EmitSmoke2Common(pos, 0, spawnPeriod, 0, life, kSeqSmokeDark, layerArg);
	}

	int __stdcall EmitSmokeGray(const Pos3* pos, int layerArg)
	{
		// Flying pieces (0x421550 inside DrawExplosions 0x420B00) emit smoke on every render frame
		// while only moving once per GameTime tick; throttle to once per tick and never while paused.
		if (g_inDrawExplosions && !g_debrisEmitAllowed) return 1;
		return EmitSmoke2Common(pos, 0, 1, 0, 0, kSeqSmokeGray, layerArg);
	}

	int __stdcall EmitSmokeDark(const Pos3* pos, int layerArg)
	{
		return EmitSmoke2Common(pos, 0, 1, 0, 0, kSeqSmokeDark, layerArg);
	}

	int __stdcall EmitSmokeTrail(const Pos3* pos, int layerArg)
	{
		return EmitSmoke2Common(pos, 3, 1, 30, 0, kSeqSmokeGray, layerArg);
	}

	int __stdcall EmitFirePoint(const Pos3* pos, int layerArg)
	{
		if (g_inDrawExplosions && !g_debrisEmitAllowed) return 1;
		if (ParticlesDisabled() || !pos) return 0;
		Pos3 jittered = *pos;
		const int jx = static_cast<int>((static_cast<int64_t>(Rng15(g_rngState)) * 3) >> 15) - 1;
		const int ja = static_cast<int>((static_cast<int64_t>(Rng15(g_rngState)) * 3) >> 15) - 1;
		const int jz = static_cast<int>((static_cast<int64_t>(Rng15(g_rngState)) * 3) >> 15) - 1;
		jittered.x += (jx << 16);
		jittered.alt += (ja << 16);
		jittered.z += (jz << 16);
		const int life = static_cast<int>((static_cast<int64_t>(Rng15(g_rngState)) * 3) >> 15) + 1;
		return EmitFire(&jittered, &jittered, 1, life, layerArg);
	}

	int __stdcall EmitSmokeInfinite(const Pos3* pos, int layerArg)
	{
		if (ParticlesDisabled() || !pos) return 0;
		const int layer = static_cast<SHORT>(layerArg);
		if (layer < 0 || layer >= static_cast<int>(kLayers)) return 0;
		const BYTE* root = GetRoot();
		if (!root) return 0;
		const uint32_t now = GetGameTime(root);
		SyncWindToTick(root, now);

		const int maxFrames = GetSequenceFrameCount(root, kSeqSmokeGray) - 1;
		if (maxFrames < 1) return 0;

		if (g_maxInfiniteSmokePerLayer == 0u) return 0;
		LayerStore& store = g_layers[layer];
		if (store.infiniteSmoke.size() >= g_maxInfiniteSmokePerLayer)
		{
			memmove(store.infiniteSmoke.data(), store.infiniteSmoke.data() + 1,
				(store.infiniteSmoke.size() - 1) * sizeof(InfiniteSmokeEmitter));
			store.infiniteSmoke.pop_back();
		}
		InfiniteSmokeEmitter e = {};
		e.pos = *pos;
		e.startTick = now;
		e.seed = NextRng(g_infiniteSeed);
		e.maxFrames = static_cast<uint8_t>((std::min)(255, maxFrames));
		store.infiniteSmoke.push_back(e);
		return 1;
	}

	// =========================================================================
	// Fog & GAF Helpers (matching ModelRenderer / TA 0x473A00..0x4755A0)
	// =========================================================================

	bool ReadParticleFog(const BYTE* root, ParticleFog& fog)
	{
		const auto* ta = reinterpret_cast<const TAdynmemStruct*>(root);
		const BYTE player = static_cast<BYTE>(ta->LOS_Sight_PlayerID);
		if (player >= 10) return false;
		fog.player = player;
		fog.byteGrid = (ta->LosType & 2u) != 0;
		const PlayerStruct& ps = ta->Players[player];
		fog.width = static_cast<unsigned>(ps.LOS_Tilewidth);
		fog.height = static_cast<unsigned>(ps.LOS_Tileheight);
		if (fog.width == 0 || fog.height == 0 || fog.width > 16384u || fog.height > 16384u) return false;
		fog.cells = fog.byteGrid
			? ps.LOS_MEMORY_p
			: reinterpret_cast<const BYTE*>(ta->MAPPED_MEMORY_p);
		return fog.cells != nullptr;
	}

	__forceinline bool ParticleVisible(const ParticleFog& fog, int x, int y)
	{
		const unsigned col = static_cast<unsigned>(x >> 5);
		const unsigned row = static_cast<unsigned>(y >> 5);
		if (col >= fog.width || row >= fog.height) return false;
		const size_t cell = static_cast<size_t>(row) * fog.width + col;
		if (fog.byteGrid) return fog.cells[cell] != 0;
		const WORD bits = reinterpret_cast<const WORD*>(fog.cells)[cell];
		return (bits & (1u << fog.player)) != 0;
	}

	// Returns 1 if appended, 0 if empty/invisible frame (skip both GPU & CPU), -1 if GPU-ineligible (compound).
	int AppendGafSprite(std::vector<HardwareFrameBridge::BattleDraw>& out,
		const BYTE* seq, int frame, SHORT sx, SHORT sy)
	{
		if (!seq || frame < 0) return 0;
		const WORD frames = *reinterpret_cast<const WORD*>(seq);
		if (frame >= static_cast<int>(frames)) return 0;
		const void* header = *reinterpret_cast<const void* const*>(seq + offsetof(FXGafStruct, FramePointers) + static_cast<size_t>(frame) * 8u);
		if (!header) return 0;
		const auto& image = *reinterpret_cast<const NativeStockDraws::Gaf*>(header);
		if ((image.subimages & 0xFF) != 0) return -1;
		if (!image.width || !image.height) return 0;
		HardwareFrameBridge::BattleDraw cmd = {};
		cmd.x = static_cast<int>(sx) - image.hotX;
		cmd.y = static_cast<int>(sy) - image.hotY;
		cmd.width = image.width;
		cmd.height = image.height;
		cmd.data = image.color;
		cmd.key = image.key;
		cmd.compressed = image.compressed != 0;
		cmd.mode = HardwareFrameBridge::BattleSpriteMode::Blended;
		out.push_back(cmd);
		return 1;
	}

	void DrawSpritesCpu(const void* targetPtr, size_t startIndex = 0)
	{
		const auto getFrame = reinterpret_cast<GafGetFrameFn>(0x004B7F30u);
		const auto alphaBlit = reinterpret_cast<AlphaCompsteFn>(0x004B8500u);
		for (size_t i = startIndex; i < g_cpuSpriteScratch.size(); ++i)
		{
			const auto& s = g_cpuSpriteScratch[i];
			if (!s.sequence || s.frame < 0) continue;
			const WORD frames = *reinterpret_cast<const WORD*>(s.sequence);
			if (s.frame >= static_cast<int>(frames)) continue;
			const void* hdr = getFrame(s.sequence, s.frame);
			if (hdr) alphaBlit(targetPtr, hdr, static_cast<int>(s.sx), static_cast<int>(s.sy));
		}
	}

	// =========================================================================
	// Byte Fingerprints (Verified Against Retail TotalA.exe / full.asm)
	// =========================================================================

	const BYTE kBytesTeardown[]       = { 0x83, 0xEC, 0x0C, 0xA1, 0xE8, 0x1D, 0x51, 0x00, 0x53, 0x55 };
	const BYTE kBytesDrawExplosions[] = { 0x83, 0xEC, 0x14, 0x53, 0x55, 0x56, 0x57 };
	const BYTE kBytesDrawLayer[]      = { 0xA1, 0xE8, 0x1D, 0x51, 0x00, 0x56, 0x57, 0x0F, 0xBF, 0x7C, 0x24, 0x10 };
	const BYTE kBytesStdA[]       = { 0xA1, 0xE8, 0x1D, 0x51, 0x00, 0x53, 0x55, 0x33, 0xDB, 0x8B, 0xA8, 0x77, 0x8D, 0x03, 0x00, 0xA0 };
	const BYTE kBytesStdB[]       = { 0xA1, 0xE8, 0x1D, 0x51, 0x00, 0x53, 0x56, 0x57, 0x8B, 0x98, 0x77, 0x8D, 0x03, 0x00, 0xA0 };
	const BYTE kBytesNano[]       = { 0x83, 0xEC, 0x18, 0x8B, 0x44, 0x24, 0x1C, 0x53, 0x8B, 0xC8, 0x55, 0x33, 0xDB, 0x56, 0x8B, 0x11 };
	const BYTE kBytesNanoRev[]    = { 0x83, 0xEC, 0x18, 0x8B, 0x44, 0x24, 0x20, 0x53, 0x8B, 0xC8, 0x55, 0x33, 0xDB, 0x56, 0x8B, 0x11 };
	const BYTE kBytesFirePoint[]  = { 0x83, 0xEC, 0x0C, 0x8B, 0x44, 0x24, 0x10, 0x53, 0x55, 0x56, 0x8B, 0x08, 0x57, 0x89, 0x4C, 0x24 };

	struct PatchSpec
	{
		const char* name;
		DWORD address;
		const BYTE* bytes;
		DWORD length;
		const void* target;
		DWORD prologue;
	};

	std::unique_ptr<FunctionPatch> g_teardownPatch;
	std::unique_ptr<FunctionPatch> g_drawExplosionsPatch;
	std::unique_ptr<FunctionPatch> g_drawLayerFallbackPatch;
	std::vector<std::unique_ptr<FunctionPatch>> g_emitterPatches;

	void __cdecl TeardownParticles()
	{
		ResetAllState();
		if (g_teardownPatch && g_teardownPatch->Engine())
		{
			reinterpret_cast<TeardownFn>(g_teardownPatch->Engine())();
		}
	}

	void __stdcall DrawExplosionsGate(void* targetPtr)
	{
		const bool prevIn = g_inDrawExplosions;
		const bool prevAllow = g_debrisEmitAllowed;
		g_inDrawExplosions = true;
		const BYTE* root = GetRoot();
		if (root)
		{
			const uint32_t now = GetGameTime(root);
			g_debrisEmitAllowed = (now != g_debrisLastTick);
			g_debrisLastTick = now;
		}
		else
		{
			g_debrisEmitAllowed = false;
		}
		if (g_drawExplosionsPatch && g_drawExplosionsPatch->Engine())
		{
			reinterpret_cast<DrawExplosionsFn>(g_drawExplosionsPatch->Engine())(targetPtr);
		}
		g_inDrawExplosions = prevIn;
		g_debrisEmitAllowed = prevAllow;
	}

	void __stdcall DrawLayerFallback(void* targetPtr, int layerArg)
	{
		DWORD fakeArgs[3] = { 0u, reinterpret_cast<DWORD>(targetPtr), static_cast<DWORD>(layerArg) };
		FastParticles::DrawLayer(fakeArgs);
	}

	bool MemoryMatches(DWORD addr, const BYTE* expected, DWORD len)
	{
		return memcmp(reinterpret_cast<const void*>(addr), expected, len) == 0;
	}
}

namespace FastParticles
{
	bool IsInstalled()
	{
		return g_installed;
	}

	void ClearAll()
	{
		ResetAllState();
	}

	void Install()
	{
		if (g_installed) return;

		if (!ParticleWalk::IsInstalled())
		{
			IDDrawSurface::OutptTxt("[FastParticles] refused: ParticleWalk is not installed; stock particles preserved");
			return;
		}

		const PatchSpec specs[] = {
			{ "EmitFlare",         0x00471FD0u, kBytesStdA,      sizeof(kBytesStdA),      reinterpret_cast<const void*>(&EmitFlare),         0 },
			{ "EmitNano",          0x004720D0u, kBytesNano,      sizeof(kBytesNano),      reinterpret_cast<const void*>(&EmitNano),          0 },
			{ "EmitNanoReverse",   0x00472200u, kBytesNanoRev,   sizeof(kBytesNanoRev),   reinterpret_cast<const void*>(&EmitNanoReverse),   0 },
			{ "EmitFire",          0x00472330u, kBytesStdA,      sizeof(kBytesStdA),      reinterpret_cast<const void*>(&EmitFire),          0 },
			{ "EmitWake",          0x00472430u, kBytesStdA,      sizeof(kBytesStdA),      reinterpret_cast<const void*>(&EmitWake),          0 },
			{ "EmitBubbles",       0x00472530u, kBytesStdA,      sizeof(kBytesStdA),      reinterpret_cast<const void*>(&EmitBubbles),       0 },
			{ "EmitSmokeGrayEx",   0x00472630u, kBytesStdB,      sizeof(kBytesStdB),      reinterpret_cast<const void*>(&EmitSmokeGrayEx),   0 },
			{ "EmitSmokeDarkEx",   0x00472720u, kBytesStdB,      sizeof(kBytesStdB),      reinterpret_cast<const void*>(&EmitSmokeDarkEx),   0 },
			{ "EmitSmokeGray",     0x00472810u, kBytesStdB,      sizeof(kBytesStdB),      reinterpret_cast<const void*>(&EmitSmokeGray),     0 },
			{ "EmitSmokeDark",     0x004728F0u, kBytesStdB,      sizeof(kBytesStdB),      reinterpret_cast<const void*>(&EmitSmokeDark),     0 },
			{ "EmitSmokeTrail",    0x004729D0u, kBytesStdB,      sizeof(kBytesStdB),      reinterpret_cast<const void*>(&EmitSmokeTrail),    0 },
			{ "EmitFirePoint",     0x00472AB0u, kBytesFirePoint, sizeof(kBytesFirePoint), reinterpret_cast<const void*>(&EmitFirePoint),     0 },
			{ "EmitSmokeInfinite", 0x00472C50u, kBytesStdB,      sizeof(kBytesStdB),      reinterpret_cast<const void*>(&EmitSmokeInfinite), 0 },
		};

		const bool needDrawFallback = !ModelRenderer::HasParticlesHook();

		// Pre-verify every byte atomically before modifying any code (fail-closed).
		if (!MemoryMatches(0x00471DE0u, kBytesTeardown, sizeof(kBytesTeardown)))
		{
			IDDrawSurface::OutptTxt("[FastParticles] refused: teardown prologue mismatch at 0x471DE0; stock particles preserved");
			return;
		}
		if (needDrawFallback && !MemoryMatches(0x00471F90u, kBytesDrawLayer, sizeof(kBytesDrawLayer)))
		{
			IDDrawSurface::OutptTxt("[FastParticles] refused: draw prologue mismatch at 0x471F90; stock particles preserved");
			return;
		}
		for (const auto& s : specs)
		{
			if (!MemoryMatches(s.address, s.bytes, s.length))
			{
				IDDrawSurface::OutptFmtTxt("[FastParticles] refused: %s prologue mismatch at 0x%08lX; stock particles preserved", s.name, s.address);
				return;
			}
		}

		// Install teardown + debris tick gate + optional draw fallback + all 13 emitters.
		g_teardownPatch.reset(new FunctionPatch("[FastParticles]", 0x00471DE0u, kBytesTeardown, sizeof(kBytesTeardown)));
		if (!g_teardownPatch->Install(reinterpret_cast<const void*>(&TeardownParticles), "installed teardown hook at 0x471DE0", 8u))
		{
			Shutdown();
			return;
		}
		if (MemoryMatches(0x00420B00u, kBytesDrawExplosions, sizeof(kBytesDrawExplosions)))
		{
			g_drawExplosionsPatch.reset(new FunctionPatch("[FastParticles]", 0x00420B00u, kBytesDrawExplosions, sizeof(kBytesDrawExplosions)));
			if (!g_drawExplosionsPatch->Install(reinterpret_cast<const void*>(&DrawExplosionsGate), "installed debris-tick gate at 0x420B00", 5u))
			{
				g_drawExplosionsPatch.reset();
			}
		}
		if (needDrawFallback)
		{
			g_drawLayerFallbackPatch.reset(new FunctionPatch("[FastParticles]", 0x00471F90u, kBytesDrawLayer, sizeof(kBytesDrawLayer)));
			if (!g_drawLayerFallbackPatch->Install(reinterpret_cast<const void*>(&DrawLayerFallback), "installed fallback draw hook at 0x471F90"))
			{
				Shutdown();
				return;
			}
		}

		g_emitterPatches.reserve(sizeof(specs) / sizeof(specs[0]));
		for (const auto& s : specs)
		{
			std::unique_ptr<FunctionPatch> patch(new FunctionPatch("[FastParticles]", s.address, s.bytes, s.length));
			if (!patch->Install(s.target, s.name, s.prologue))
			{
				Shutdown();
				return;
			}
			g_emitterPatches.push_back(std::move(patch));
		}

		size_t sfxLimit = 16000u;
		if (NowCrackLimit && NowCrackLimit->NowIncreaseSfxLimit)
		{
			sfxLimit = static_cast<size_t>(NowCrackLimit->NowIncreaseSfxLimit->CurtSfxVectorNum);
		}
		else if (MyConfig)
		{
			const int iniLimit = MyConfig->GetIniInt("SfxLimit", 16000);
			sfxLimit = (iniLimit > 0) ? static_cast<size_t>(iniLimit) : 0u;
		}
		g_maxSpritesPerLayer = (std::min<size_t>)(sfxLimit, kMaxSpritesCeiling);
		// EmitWakeCommon stores 2 WakeDots per stock wake object; double the dot budget to match SfxLimit.
		g_maxDotsPerLayer = (sfxLimit > kMaxDotsCeiling / 2u) ? kMaxDotsCeiling : (sfxLimit * 2u);
		// Stock 0x4720D0/0x472200 allocate one burst object (10 dots) per call against SfxLimit.
		g_maxNanoBurstsPerLayer = (std::min<size_t>)(sfxLimit, kMaxNanoBurstsCeiling);
		g_maxPeriodicPerLayer = (std::min<size_t>)(sfxLimit, kMaxPeriodicCeiling);
		g_maxInfiniteSmokePerLayer = (std::min<size_t>)(sfxLimit, kMaxInfiniteSmokeCeiling);
		g_maxOnscreenSpritesPerLayer = (std::min<size_t>)(g_maxSpritesPerLayer, kMaxOnscreenSpritesCeiling);

		ResetAllState();
		g_installed = true;
		IDDrawSurface::OutptFmtTxt("[FastParticles] installed: 13 emitters + teardown offloaded (drawVia=%s, sfxLimit=%u)",
			needDrawFallback ? "direct-0x471F90" : "ModelRenderer", static_cast<unsigned>(g_maxSpritesPerLayer));
	}

	void Shutdown()
	{
		g_installed = false;
		for (auto it = g_emitterPatches.rbegin(); it != g_emitterPatches.rend(); ++it)
		{
			if (*it) (*it)->Remove();
		}
		g_emitterPatches.clear();
		if (g_drawLayerFallbackPatch)
		{
			g_drawLayerFallbackPatch->Remove();
			g_drawLayerFallbackPatch.reset();
		}
		if (g_drawExplosionsPatch)
		{
			g_drawExplosionsPatch->Remove();
			g_drawExplosionsPatch.reset();
		}
		if (g_teardownPatch)
		{
			g_teardownPatch->Remove();
			g_teardownPatch.reset();
		}
		ResetAllState();
		g_dotScratch.clear();
		g_spriteScratch.clear();
		g_cpuSpriteScratch.clear();
	}

	void Tick()
	{
		if (!g_installed) return;
		const BYTE* root = GetRoot();
		if (!root) return;
		const uint32_t now = GetGameTime(root);
		SyncWindToTick(root, now);

		const int fireFlareMax = GetSequenceFrameCount(root, kSeqFireFlare) - 1;

		for (unsigned layer = 0; layer < kLayers; ++layer)
		{
			LayerStore& store = g_layers[layer];

			// Advance sustained multi-tick spawners (rare: only life > 0 Fire/Flare/Wake/Smoke2).
			if (!store.periodic.empty())
			{
				size_t write = 0;
				const size_t n = store.periodic.size();
				for (size_t i = 0; i < n; ++i)
				{
					PeriodicEmitter e = store.periodic[i];
					while (now >= e.nextSpawnTick && e.nextSpawnTick <= e.endTick)
					{
						const uint32_t st = e.nextSpawnTick;
						if (e.kind == kPeriodicSmoke2)
						{
							PushSmoke2Puff(store, e.from, st, e.paramA, e.maxFrames, e.seqKind);
						}
						else if (e.kind == kPeriodicFire)
						{
							PushFireParticle(store, e.from, e.step, st, e.endTick, e.paramA, fireFlareMax, false);
						}
						else if (e.kind == kPeriodicWake)
						{
							PushWakeDot(store, e.from, e.step, st, e.paramA, e.dirPos, false);
						}
						else if (e.kind == kPeriodicFlare)
						{
							PushFlareParticle(store, e.from, e.step, st, e.paramA, fireFlareMax, false);
						}
						e.nextSpawnTick += e.period;
					}
					if (e.nextSpawnTick <= e.endTick)
					{
						store.periodic[write++] = e;
					}
				}
				store.periodic.resize(write);
			}

			// Amortized expiry compaction: every 4 ticks or when pool gets large.
			const bool due = (now - store.lastPruneTick) >= 4u;
			if (due || store.nanoBursts.size() > 4096u)
			{
				CompactVector(store.nanoBursts, [now](const NanoBurst& b) { return now <= b.maxEndTick; });
			}
			if (due || store.wakeDots.size() > 1024u)
			{
				CompactVector(store.wakeDots, [now](const WakeDot& d) { return now <= d.endTick; });
			}
			if (due || store.sprites.size() > 4096u)
			{
				CompactVector(store.sprites, [now](const SpriteParticle& p) { return now <= p.endTick; });
			}
			if (due) store.lastPruneTick = now;
		}
	}

	bool DrawLayer(const DWORD* args)
	{
		if (!g_installed || !args) return false;
		const int layer = static_cast<SHORT>(args[2]);
		if (layer < 0 || layer >= static_cast<int>(kLayers)) return true;
		const void* targetPtr = reinterpret_cast<const void*>(args[1]);
		if (!targetPtr) return true;
		const auto& target = *reinterpret_cast<const NativeStockDraws::Target*>(targetPtr);
		if (!target.pixels || target.pitch <= 0) return true;

		// On retained GPU frames the previous complete frame already holds this layer.
		if (HardwareFrameBridge::OmitRetainedWorldSprite(target.pixels, target.pitch)) return true;

		LayerStore& store = g_layers[layer];
		if (store.nanoBursts.empty() && store.wakeDots.empty() &&
			store.sprites.empty() && store.infiniteSmoke.empty())
		{
			return true;
		}

		const BYTE* root = GetRoot();
		if (!root) return true;
		const uint32_t now = GetGameTime(root);
		SyncWindToTick(root, now);

		const auto* ta = reinterpret_cast<const TAdynmemStruct*>(root);
		const int cameraX = static_cast<int>(static_cast<SHORT>(ta->EyeBallMapXPos));
		const int cameraZ = static_cast<int>(static_cast<SHORT>(ta->EyeBallMapYPos));
		const int biasX = 128 - cameraX;
		const int biasY = 32 - cameraZ;
		const RECT clip = target.clip;

		// World-space viewport bounds for fast bounding-box culling before per-particle math.
		const int viewMinX = clip.left - biasX - 4;
		const int viewMaxX = clip.right - biasX + 4;
		const int viewMinY = clip.top - biasY - 4;
		const int viewMaxY = clip.bottom - biasY + 4;

		ParticleFog fog = {};
		const bool hasFog = ReadParticleFog(root, fog);

		// =====================================================================
		// 1. 2x2 Dots: NanoSpray bursts + Wake/Bubbles
		// =====================================================================
		g_dotScratch.clear();

		if (hasFog && !store.nanoBursts.empty())
		{
			const bool tcnEnabled = TeamColorNanolathe::IsEnabled();
			// Honour custom nanolathe particle colours patched by the recorder's Colors plugin.
			const unsigned nanoBase = (*reinterpret_cast<const WORD*>(0x00473F3Bu) == 0xC281u)
				? *reinterpret_cast<const BYTE*>(0x00473F3Du) : 161u;
			const unsigned rawNanoCount = (*reinterpret_cast<const WORD*>(0x004739D4u) == 0x3D66u)
				? *reinterpret_cast<const BYTE*>(0x004739D6u) : 7u;
			const unsigned nanoCount = rawNanoCount ? rawNanoCount : 7u;
			const size_t burstCount = store.nanoBursts.size();
			for (size_t bi = 0; bi < burstCount; ++bi)
			{
				const NanoBurst& b = store.nanoBursts[bi];
				if (now > b.maxEndTick || now < b.spawnTick) continue;
				if (b.maxX < viewMinX || b.minX > viewMaxX || b.maxY < viewMinY || b.minY > viewMaxY) continue;

				uint32_t rng = b.seed;
				const bool useTeamColor = tcnEnabled && b.playerColor < 10;
				const bool srcIsPoint = (b.srcSpanX | b.srcSpanAlt | b.srcSpanZ) == 0;
				const bool dstIsPoint = (b.dstSpanX | b.dstSpanAlt | b.dstSpanZ) == 0;

				// 2 ticks (offset 0 and 1), 5 dots per tick = 10 dots total.
				// Burst 0 is moved once by ParticleWalk on spawnTick (u = age + 1);
				// burst 1 spawns on spawnTick + 1 after moves (u = age).
				for (uint32_t tickOff = 0; tickOff < 2u; ++tickOff)
				{
					const uint32_t dotSpawn = b.spawnTick + tickOff;
					const bool spawnedYet = (now >= dotSpawn);
					const uint32_t age = spawnedYet ? (now - dotSpawn) : 0u;
					const uint32_t u = (tickOff == 0u) ? (age + 1u) : age;

					for (unsigned di = 0; di < 5u; ++di)
					{
						// Always advance RNG deterministically so tick 1 dots keep stable trajectories.
						const int32_t p0x = srcIsPoint ? b.srcLoX : (b.srcLoX + static_cast<int32_t>((static_cast<int64_t>(Rng15(rng)) * b.srcSpanX) >> 15));
						const int32_t p0a = srcIsPoint ? b.srcLoAlt : (b.srcLoAlt + static_cast<int32_t>((static_cast<int64_t>(Rng15(rng)) * b.srcSpanAlt) >> 15));
						const int32_t p0z = srcIsPoint ? b.srcLoZ : (b.srcLoZ + static_cast<int32_t>((static_cast<int64_t>(Rng15(rng)) * b.srcSpanZ) >> 15));
						const int32_t p1x = dstIsPoint ? b.dstLoX : (b.dstLoX + static_cast<int32_t>((static_cast<int64_t>(Rng15(rng)) * b.dstSpanX) >> 15));
						const int32_t p1a = dstIsPoint ? b.dstLoAlt : (b.dstLoAlt + static_cast<int32_t>((static_cast<int64_t>(Rng15(rng)) * b.dstSpanAlt) >> 15));
						const int32_t p1z = dstIsPoint ? b.dstLoZ : (b.dstLoZ + static_cast<int32_t>((static_cast<int64_t>(Rng15(rng)) * b.dstSpanZ) >> 15));

						if (!spawnedYet) continue;

						const int32_t dx = p1x - p0x;
						const int32_t da = p1a - p0a;
						const int32_t dz = p1z - p0z;
						const float fdx = static_cast<float>(dx);
						const float fda = static_cast<float>(da);
						const float fdz = static_cast<float>(dz);
						const float dist = sqrtf(fdx * fdx + fda * fda + fdz * fdz);
						const int dur = static_cast<int>(static_cast<int16_t>(static_cast<int32_t>(dist) >> 18));
						if (dur <= 0 || age > static_cast<uint32_t>(dur)) continue;

						const int32_t px = p0x + (dx / dur) * static_cast<int32_t>(u);
						const int32_t pa = p0a + (da / dur) * static_cast<int32_t>(u);
						const int32_t pz = p0z + (dz / dur) * static_cast<int32_t>(u);

						const int x = WholePixel(px);
						const int y = WholePixel(pz) - (WholePixel(pa) >> 1);
						const int sx = x + biasX;
						const int sy = y + biasY;
						if (sx + 1 < clip.left || sx > clip.right || sy + 1 < clip.top || sy > clip.bottom) continue;
						if (!ParticleVisible(fog, x, y)) continue;

						BYTE color;
						if (useTeamColor)
						{
							color = TeamColorNanolathe::StreamColorAt(b.playerColor, b.streamCursor + tickOff * 5u + di);
						}
						else
						{
							color = static_cast<BYTE>((nanoBase + ((di + u) % nanoCount)) & 0xFFu);
						}

						g_dotScratch.push_back({ static_cast<SHORT>(sx), static_cast<SHORT>(sy), color, 0 });
					}
				}
			}
		}

		if (hasFog && !store.wakeDots.empty())
		{
			const int seaLevel = static_cast<int>(ta->SeaLevel);
			const auto getGroundHeight = reinterpret_cast<GetGroundHeightFn>(0x00485070u);
			for (const auto& d : store.wakeDots)
			{
				if (now < d.spawnTick || now > d.endTick) continue;
				const uint32_t u = (now - d.spawnTick) + ((d.flags & kFlagMovedOnSpawnTick) ? 1u : 0u);
				const Pos3 pos = {
					d.x0 + d.vx * static_cast<int32_t>(u),
					d.alt0 + d.valt * static_cast<int32_t>(u),
					d.z0 + d.vz * static_cast<int32_t>(u)
				};
				const int x = WholePixel(pos.x);
				const int y = WholePixel(pos.z) - (WholePixel(pos.alt) >> 1);
				const int sx = x + biasX;
				const int sy = y + biasY;
				if (sx + 1 < clip.left || sx > clip.right || sy + 1 < clip.top || sy > clip.bottom) continue;
				if (!ParticleVisible(fog, x, y)) continue;
				if (getGroundHeight(&pos) >= seaLevel) continue;

				const uint32_t stepIdx = (u / (d.period ? d.period : 1u)) % 7u;
				const BYTE color = d.dirPos
					? static_cast<BYTE>(0x61u + stepIdx)
					: static_cast<BYTE>(0x67u - stepIdx);
				g_dotScratch.push_back({ static_cast<SHORT>(sx), static_cast<SHORT>(sy), color, 0 });
			}
		}

		if (!g_dotScratch.empty())
		{
			HardwareFrameBridge::DrawParticleDots(target.pixels, target.pitch, clip,
				g_dotScratch.data(), g_dotScratch.size());
		}

		// =====================================================================
		// 2. Blended GAF Sprites: Smoke2, Fire, Flare, Smoke1 (Infinite Smoke)
		// =====================================================================
		if (store.sprites.empty() && store.infiniteSmoke.empty()) return true;

		const TAProgramStruct* program = *TAProgramStruct_PtrPtr;
		if (!program) return true;
		const BYTE displayFlags = static_cast<BYTE>(program->IsFullScreen_mask);
		if (!(displayFlags & 0x20u)) return true;

		const BYTE* seqGray = GetSequence(root, kSeqSmokeGray);
		const BYTE* seqDark = GetSequence(root, kSeqSmokeDark);
		const BYTE* seqFire = GetSequence(root, kSeqFireFlare);

		const bool tryGpu = HardwareFrameBridge::HasCandidate() && HardwareFrameBridge::CanReplaceCPU() &&
			HardwareFrameBridge::TracksPixels(target.pixels, target.pitch);

		const int spriteMinX = clip.left - 256;
		const int spriteMaxX = clip.right + 256;
		const int spriteMinY = clip.top - 256;
		const int spriteMaxY = clip.bottom + 256;

		g_spriteScratch.clear();
		g_cpuSpriteScratch.clear();
		bool gpuEligible = tryGpu;

		auto emitSprite = [&](const BYTE* seq, int frame, int sx, int sy)
		{
			if (!seq) return;
			if (gpuEligible)
			{
				const int r = AppendGafSprite(g_spriteScratch, seq, frame, static_cast<SHORT>(sx), static_cast<SHORT>(sy));
				if (r == 0) return; // Empty/invisible frame: omit from both paths.
				if (r < 0) gpuEligible = false;
			}
			g_cpuSpriteScratch.push_back({ seq, frame, static_cast<SHORT>(sx), static_cast<SHORT>(sy) });
		};

		if (hasFog && !store.sprites.empty())
		{
			// Collect newest-first up to g_maxOnscreenSpritesPerLayer so massive simultaneous
			// nukes always keep the freshest effects, then reverse to preserve oldest-to-newest
			// painter order.
			const size_t spriteCount = store.sprites.size();
			for (size_t si = spriteCount; si-- > 0; )
			{
				const auto& p = store.sprites[si];
				if (now < p.spawnTick || now > p.endTick) continue;
				const uint32_t dt = now - p.spawnTick;
				const uint32_t u = dt + ((p.flags & kFlagMovedOnSpawnTick) ? 1u : 0u);

				int32_t px, pa, pz;
				if (p.kind == kSpriteSmoke2)
				{
					int32_t wdx, wda, wdz;
					GetWindDelta(p.spawnTick, now, false, wdx, wda, wdz);
					px = p.x0 + wdx;
					pa = p.alt0 + wda;
					pz = p.z0 + wdz;
				}
				else
				{
					px = p.x0 + p.vx * static_cast<int32_t>(u);
					pa = p.alt0 + p.valt * static_cast<int32_t>(u);
					pz = p.z0 + p.vz * static_cast<int32_t>(u);
				}

				const int x = WholePixel(px);
				const int y = WholePixel(pz) - (WholePixel(pa) >> 1);
				const int sx = x + biasX;
				const int sy = y + biasY;
				if (sx < spriteMinX || sx > spriteMaxX || sy < spriteMinY || sy > spriteMaxY) continue;
				if (!ParticleVisible(fog, x, y)) continue;

				int frame = 0;
				const BYTE* seq = nullptr;
				if (p.kind == kSpriteSmoke2)
				{
					frame = (dt < p.paramA) ? 0 : (1 + static_cast<int>(((dt - p.paramA) << 4) / p.paramB));
					if (frame >= static_cast<int>(p.nframes)) continue;
					seq = (p.seqKind == kSeqSmokeDark) ? seqDark : seqGray;
				}
				else if (p.kind == kSpriteFire)
				{
					frame = static_cast<int>((u / p.paramA) % p.paramB);
					seq = seqFire;
				}
				else // kSpriteFlare
				{
					frame = static_cast<int>((p.paramA + u) % p.paramB);
					seq = seqFire;
				}
				emitSprite(seq, frame, sx, sy);
				if (g_cpuSpriteScratch.size() >= g_maxOnscreenSpritesPerLayer) break;
			}
			std::reverse(g_cpuSpriteScratch.begin(), g_cpuSpriteScratch.end());
			if (gpuEligible) std::reverse(g_spriteScratch.begin(), g_spriteScratch.end());
		}

		// Smoke1: infinite map-feature smoke (NO LOS gate, rises 4x faster than Smoke2).
		if (seqGray && !store.infiniteSmoke.empty())
		{
			const int coarseMinX = clip.left - 1536;
			const int coarseMaxX = clip.right + 1536;
			const int coarseMinY = clip.top - 1536;
			const int coarseMaxY = clip.bottom + 1536;
			for (const auto& e : store.infiniteSmoke)
			{
				if (now < e.startTick || e.maxFrames < 1) continue;
				const int baseSx = WholePixel(e.pos.x) + biasX;
				const int baseSy = WholePixel(e.pos.z) - (WholePixel(e.pos.alt) >> 1) + biasY;
				if (baseSx < coarseMinX || baseSx > coarseMaxX || baseSy < coarseMinY || baseSy > coarseMaxY) continue;
				const uint32_t elapsed = now - e.startTick;
				const uint32_t latestIdx = elapsed / 5u;
				// Max puff lifetime for reset=7, maxFrames<=32 is ~165 ticks (~33 puffs at period 5).
				const uint32_t maxSpan = 36u;
				const uint32_t firstIdx = (latestIdx > maxSpan) ? (latestIdx - maxSpan) : 0u;

				for (uint32_t idx = firstIdx; idx <= latestIdx; ++idx)
				{
					const uint32_t spawnTick = e.startTick + idx * 5u;
					if (now < spawnTick) continue;
					const uint32_t dt = now - spawnTick;
					if (dt >= 200u) continue;

					uint32_t h = HashU32(e.seed ^ (idx * 0x9E3779B1u));
					int nframes = e.maxFrames;
					if (e.maxFrames > 2)
					{
						nframes = 2 + static_cast<int>((static_cast<int64_t>(h & 0x7FFFu) * (e.maxFrames - 2)) >> 15);
					}
					const int periodQ4 = 48 + static_cast<int>(((h >> 15) & 0x1Fu)); // 3.0..4.94 ticks/frame (mean ~4.0)
					const int frame = (dt < 7u) ? 0 : (1 + static_cast<int>(((dt - 7u) << 4) / periodQ4));
					if (frame >= nframes) continue;

					int32_t wdx, wda, wdz;
					GetWindDelta(spawnTick, now, true, wdx, wda, wdz);
					const int x = WholePixel(e.pos.x + wdx);
					const int y = WholePixel(e.pos.z + wdz) - (WholePixel(e.pos.alt + wda) >> 1);
					const int sx = x + biasX;
					const int sy = y + biasY;
					if (sx < spriteMinX || sx > spriteMaxX || sy < spriteMinY || sy > spriteMaxY) continue;
					emitSprite(seqGray, frame, sx, sy);
				}
			}
		}

		if (g_cpuSpriteScratch.empty()) return true;

		size_t cpuFallbackFrom = 0;
		if (gpuEligible && !g_spriteScratch.empty() && g_spriteScratch.size() == g_cpuSpriteScratch.size())
		{
			const size_t total = g_spriteScratch.size();
			if (total <= 6000u)
			{
				if (HardwareFrameBridge::CaptureBattlePass(target.pixels, target.pitch, clip,
					g_spriteScratch, HardwareFrameBridge::BattlePass::Particles))
				{
					return true;
				}
			}
			else
			{
				static std::vector<HardwareFrameBridge::BattleDraw> chunk;
				bool allOk = true;
				for (size_t off = 0; off < total; off += 6000u)
				{
					const size_t take = (std::min<size_t>)(6000u, total - off);
					chunk.assign(g_spriteScratch.begin() + off, g_spriteScratch.begin() + off + take);
					if (!HardwareFrameBridge::CaptureBattlePass(target.pixels, target.pitch, clip,
						chunk, HardwareFrameBridge::BattlePass::Particles))
					{
						cpuFallbackFrom = off;
						allOk = false;
						break;
					}
				}
				if (allOk) return true;
			}
		}

		// CPU fallback (software mode, empty GPU layers, or layer budget exceeded).
		DrawSpritesCpu(targetPtr, cpuFallbackFrom);
		return true;
	}
}

#else

namespace FastParticles
{
	void Install() {}
	void Shutdown() {}
	bool IsInstalled() { return false; }
	void Tick() {}
	void ClearAll() {}
	bool DrawLayer(const DWORD*) { return false; }
}

#endif // HARDWARE_RENDERER_ENABLE && FAST_SIMULATION_ENABLE
