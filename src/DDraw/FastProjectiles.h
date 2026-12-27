#pragma once
#include <Windows.h>
#include <cmath>
#include <cstdint>
#include <memory>
#include <unordered_map>
#include <vector>
#include "VisualMotion.h"

namespace FastProjectiles
{
	struct ProjectileKey
	{
		uintptr_t weapon = 0;
		int32_t spawnTick = 0;
		int32_t deathTick = 0;
		uintptr_t attacker = 0;

		bool operator==(const ProjectileKey& o) const
		{
			return weapon == o.weapon && spawnTick == o.spawnTick &&
				deathTick == o.deathTick && attacker == o.attacker;
		}
	};

	struct ProjectileKeyHash
	{
		size_t operator()(const ProjectileKey& k) const
		{
			uint64_t h = static_cast<uint64_t>(k.weapon) * 0x9E3779B97F4A7C15ull;
			h ^= static_cast<uint64_t>(static_cast<uint32_t>(k.spawnTick)) * 0xBF58476D1CE4E5B9ull;
			h ^= static_cast<uint64_t>(static_cast<uint32_t>(k.deathTick)) * 0x94D049BB133111EBull;
			h ^= static_cast<uint64_t>(k.attacker) * 0x517CC1B727220A95ull;
			h ^= h >> 33;
			return static_cast<size_t>(h);
		}
	};

	struct ProjectileSample
	{
		int32_t headX = 0, headAlt = 0, headZ = 0;
		int32_t tailX = 0, tailAlt = 0, tailZ = 0;
		uint16_t groundH = 0;
	};

	struct ProjectileTracks
	{
		std::shared_ptr<const VisualMotion::Track> head;
		std::shared_ptr<const VisualMotion::Track> tail;
	};

	// Owned presentation-only history for smooth projectile interpolation.
	// Matches projectiles by immutable identity (weapon, spawnTick, deathTick, attacker)
	// with nearest-neighbor disambiguation for same-tick multi-barrel salvos, so TA's
	// slot compaction (0x49AE20) never breaks interpolation and slot reuse never streaks.
	class ProjectileMotionHistory
	{
		static constexpr int64_t kMaxDeltaFp = 512ll * 65536ll; // 512 px max per update (+10 Bertha/laser safe)

		struct Entry
		{
			ProjectileKey key;
			ProjectileSample sample;
			ProjectileTracks tracks;
			bool matched = false;
		};

		bool hasFrame = false;
		bool sameTick = false;
		bool cameraStable = false;
		int32_t lastTick = 0;
		int16_t lastCamX = 0;
		int16_t lastCamZ = 0;
		int64_t lastClock = 0;
		int64_t span = 0;

		std::vector<Entry> prevEntries;
		std::vector<Entry> currEntries;
		std::unordered_multimap<ProjectileKey, size_t, ProjectileKeyHash> prevBuckets;
		std::unordered_multimap<ProjectileKey, size_t, ProjectileKeyHash> currBuckets;

		static bool DeltaBounded(int32_t a, int32_t b)
		{
			const int64_t d = static_cast<int64_t>(a) - static_cast<int64_t>(b);
			return d >= -kMaxDeltaFp && d <= kMaxDeltaFp;
		}

		static int64_t AbsDiff(int32_t a, int32_t b)
		{
			const int64_t d = static_cast<int64_t>(a) - static_cast<int64_t>(b);
			return d < 0 ? -d : d;
		}

	public:
		void Clear()
		{
			hasFrame = false;
			sameTick = false;
			cameraStable = false;
			lastTick = 0;
			lastCamX = 0;
			lastCamZ = 0;
			lastClock = 0;
			span = 0;
			prevEntries.clear();
			currEntries.clear();
			prevBuckets.clear();
			currBuckets.clear();
		}

		void BeginFrame(int32_t gameTime, int16_t cameraX, int16_t cameraZ, int64_t nowQpc, int64_t freqQpc)
		{
			if (!hasFrame)
			{
				hasFrame = true;
				sameTick = false;
				cameraStable = false;
				lastTick = gameTime;
				lastCamX = cameraX;
				lastCamZ = cameraZ;
				lastClock = nowQpc;
				span = 0;
				prevEntries.clear();
				currEntries.clear();
				prevBuckets.clear();
				currBuckets.clear();
				return;
			}

			if (gameTime == lastTick)
			{
				sameTick = true;
				if (cameraX != lastCamX || cameraZ != lastCamZ)
				{
					cameraStable = false;
					lastCamX = cameraX;
					lastCamZ = cameraZ;
				}
				return;
			}

			sameTick = false;
			const int64_t newSpan = nowQpc - lastClock;
			const double ms = (freqQpc > 0) ? (static_cast<double>(newSpan) * 1000.0 / static_cast<double>(freqQpc)) : 0.0;
			const bool spanValid = (newSpan > 0 && ms > 0.5 && ms < 500.0);
			const int32_t tickDelta = gameTime - lastTick;
			const bool tickContinuous = (tickDelta > 0 && tickDelta <= 16);
			cameraStable = spanValid && tickContinuous && (cameraX == lastCamX && cameraZ == lastCamZ);
			span = cameraStable ? newSpan : 0;
			lastTick = gameTime;
			lastClock = nowQpc;
			lastCamX = cameraX;
			lastCamZ = cameraZ;

			prevEntries.swap(currEntries);
			prevBuckets.swap(currBuckets);
			currEntries.clear();
			currBuckets.clear();
			for (auto& e : prevEntries) e.matched = false;
		}

		ProjectileTracks Resolve(const ProjectileKey& key, const ProjectileSample& sample, bool needTail)
		{
			if (sameTick)
			{
				if (!cameraStable) return {};
				auto range = currBuckets.equal_range(key);
				size_t bestIdx = SIZE_MAX;
				int64_t bestDist = INT64_MAX;
				for (auto it = range.first; it != range.second; ++it)
				{
					const auto& e = currEntries[it->second];
					const int64_t dist = AbsDiff(sample.headX, e.sample.headX) +
						AbsDiff(sample.headZ, e.sample.headZ) +
						AbsDiff(sample.headAlt, e.sample.headAlt);
					if (dist < bestDist)
					{
						bestDist = dist;
						bestIdx = it->second;
						if (dist == 0) break;
					}
				}
				if (bestIdx != SIZE_MAX) return currEntries[bestIdx].tracks;
				return {};
			}

			ProjectileTracks result;
			if (cameraStable && span > 0)
			{
				auto range = prevBuckets.equal_range(key);
				size_t bestIdx = SIZE_MAX;
				int64_t bestDist = INT64_MAX;
				for (auto it = range.first; it != range.second; ++it)
				{
					const auto& pe = prevEntries[it->second];
					if (pe.matched) continue;
					if (!DeltaBounded(sample.headX, pe.sample.headX) ||
						!DeltaBounded(sample.headAlt, pe.sample.headAlt) ||
						!DeltaBounded(sample.headZ, pe.sample.headZ))
					{
						continue;
					}
					const int64_t dist = AbsDiff(sample.headX, pe.sample.headX) +
						AbsDiff(sample.headZ, pe.sample.headZ) +
						AbsDiff(sample.headAlt, pe.sample.headAlt);
					if (dist < bestDist)
					{
						bestDist = dist;
						bestIdx = it->second;
					}
				}
				if (bestIdx != SIZE_MAX)
				{
					auto& pe = prevEntries[bestIdx];
					pe.matched = true;
					const double dHeadX = static_cast<double>(static_cast<int64_t>(sample.headX) - pe.sample.headX);
					const double dHeadAlt = static_cast<double>(static_cast<int64_t>(sample.headAlt) - pe.sample.headAlt);
					const double dHeadZ = static_cast<double>(static_cast<int64_t>(sample.headZ) - pe.sample.headZ);
					const float dx = static_cast<float>(dHeadX / 65536.0);
					const float dy = static_cast<float>((dHeadZ - 0.5 * dHeadAlt) / 65536.0);
					const int groundDelta = static_cast<int>(sample.groundH) - static_cast<int>(pe.sample.groundH);
					const float shadowDy = static_cast<float>(dHeadZ / 65536.0 - 0.5 * static_cast<double>(groundDelta));
					const bool headMoved = (fabsf(dx) > 0.01f || fabsf(dy) > 0.01f);
					const bool shadowMoved = (groundDelta >= -256 && groundDelta <= 256) &&
						(fabsf(dx) > 0.01f || fabsf(shadowDy) > 0.01f);
					if (headMoved || shadowMoved)
					{
						auto t = std::make_shared<VisualMotion::Track>();
						t->start = lastClock;
						t->span = span;
						t->dx = dx;
						t->dy = dy;
						t->shadowDy = shadowDy;
						t->interpolate = headMoved;
						t->shadowInterpolate = shadowMoved;
						t->displayGrid = false;
						result.head = std::move(t);
					}
					if (needTail &&
						DeltaBounded(sample.tailX, pe.sample.tailX) &&
						DeltaBounded(sample.tailAlt, pe.sample.tailAlt) &&
						DeltaBounded(sample.tailZ, pe.sample.tailZ))
					{
						const double dTailX = static_cast<double>(static_cast<int64_t>(sample.tailX) - pe.sample.tailX);
						const double dTailAlt = static_cast<double>(static_cast<int64_t>(sample.tailAlt) - pe.sample.tailAlt);
						const double dTailZ = static_cast<double>(static_cast<int64_t>(sample.tailZ) - pe.sample.tailZ);
						const float tdx = static_cast<float>(dTailX / 65536.0);
						const float tdy = static_cast<float>((dTailZ - 0.5 * dTailAlt) / 65536.0);
						if (fabsf(tdx) > 0.01f || fabsf(tdy) > 0.01f)
						{
							auto tt = std::make_shared<VisualMotion::Track>();
							tt->start = lastClock;
							tt->span = span;
							tt->dx = tdx;
							tt->dy = tdy;
							tt->interpolate = true;
							tt->displayGrid = false;
							result.tail = std::move(tt);
						}
					}
				}
			}

			if (currEntries.size() < 4096)
			{
				const size_t idx = currEntries.size();
				currEntries.push_back({ key, sample, result, false });
				currBuckets.emplace(key, idx);
			}
			return result;
		}
	};

	struct DebrisMotion
	{
		std::shared_ptr<const VisualMotion::Track> motion;
		std::shared_ptr<const UnitPose::Sample> previousPose;
		uint32_t currentTick = 0;
		int64_t currentTickStart = 0;
		uint64_t poseIdentity = 0;
	};

	// Owned presentation-only history for flying 3D death debris (0x4211D0 chunks
	// and 0x420B46 blast 3DO models). Safe for both per-piece hook invocations and
	// per-frame batch loops: interpolates both screen translation and 3D tumble rotation.
	class DebrisMotionHistory
	{
		static constexpr int64_t kMaxDeltaFp = 512ll * 65536ll;

		struct Key
		{
			uint64_t id = 0;
			uintptr_t node = 0;
			bool operator==(const Key& o) const { return id == o.id && node == o.node; }
		};
		struct KeyHash
		{
			size_t operator()(const Key& k) const
			{
				uint64_t h = k.id * 0x9E3779B97F4A7C15ull ^ (static_cast<uint64_t>(k.node) * 0xBF58476D1CE4E5B9ull);
				return static_cast<size_t>(h ^ (h >> 33));
			}
		};
		struct Entry
		{
			int32_t wx = 0, walt = 0, wz = 0;
			std::array<uint16_t, 3> body = {};
			DebrisMotion cached;
		};

		bool hasFrame = false;
		bool cameraStable = false;
		int32_t lastTick = 0;
		int16_t lastCamX = 0;
		int16_t lastCamZ = 0;
		int64_t prevClock = 0;
		int64_t lastClock = 0;
		int64_t span = 0;
		std::unordered_map<Key, Entry, KeyHash> prevMap;
		std::unordered_map<Key, Entry, KeyHash> currMap;

		static bool DeltaBounded(int32_t a, int32_t b)
		{
			const int64_t d = static_cast<int64_t>(a) - static_cast<int64_t>(b);
			return d >= -kMaxDeltaFp && d <= kMaxDeltaFp;
		}

	public:
		void Clear()
		{
			hasFrame = false;
			cameraStable = false;
			lastTick = 0;
			lastCamX = 0;
			lastCamZ = 0;
			prevClock = 0;
			lastClock = 0;
			span = 0;
			prevMap.clear();
			currMap.clear();
		}

		void BeginTick(int32_t gameTime, int16_t cameraX, int16_t cameraZ, int64_t nowQpc, int64_t freqQpc)
		{
			if (!hasFrame)
			{
				hasFrame = true;
				cameraStable = false;
				lastTick = gameTime;
				lastCamX = cameraX;
				lastCamZ = cameraZ;
				prevClock = 0;
				lastClock = nowQpc;
				span = 0;
				prevMap.clear();
				currMap.clear();
				return;
			}
			if (gameTime == lastTick)
			{
				if (cameraX != lastCamX || cameraZ != lastCamZ)
				{
					cameraStable = false;
					lastCamX = cameraX;
					lastCamZ = cameraZ;
				}
				return;
			}
			const int64_t newSpan = nowQpc - lastClock;
			const double ms = (freqQpc > 0) ? (static_cast<double>(newSpan) * 1000.0 / static_cast<double>(freqQpc)) : 0.0;
			const bool spanValid = (newSpan > 0 && ms > 0.5 && ms < 500.0);
			const int32_t tickDelta = gameTime - lastTick;
			const bool tickContinuous = (tickDelta > 0 && tickDelta <= 16);
			cameraStable = spanValid && tickContinuous && (cameraX == lastCamX && cameraZ == lastCamZ);
			prevClock = lastClock;
			lastClock = nowQpc;
			span = cameraStable ? newSpan : 0;
			lastTick = gameTime;
			lastCamX = cameraX;
			lastCamZ = cameraZ;
			prevMap.swap(currMap);
			currMap.clear();
		}

		DebrisMotion Resolve(uint64_t id, uintptr_t node, int32_t wx, int32_t walt, int32_t wz,
			const std::array<uint16_t, 3>& bodyAngles)
		{
			const Key key = { id, node };
			auto existing = currMap.find(key);
			if (existing != currMap.end())
			{
				DebrisMotion out = existing->second.cached;
				if (!cameraStable) out.motion.reset();
				return out;
			}

			DebrisMotion out;
			if (cameraStable && span > 0 && prevClock > 0 && lastClock > prevClock)
			{
				auto prevIt = prevMap.find(key);
				if (prevIt != prevMap.end())
				{
					const auto& pe = prevIt->second;
					if (DeltaBounded(wx, pe.wx) && DeltaBounded(walt, pe.walt) && DeltaBounded(wz, pe.wz))
					{
						const double dX = static_cast<double>(static_cast<int64_t>(wx) - pe.wx);
						const double dAlt = static_cast<double>(static_cast<int64_t>(walt) - pe.walt);
						const double dZ = static_cast<double>(static_cast<int64_t>(wz) - pe.wz);
						const float dx = static_cast<float>(dX / 65536.0);
						const float dy = static_cast<float>((dZ - 0.5 * dAlt) / 65536.0);
						if (fabsf(dx) > 0.01f || fabsf(dy) > 0.01f)
						{
							auto t = std::make_shared<VisualMotion::Track>();
							t->start = lastClock;
							t->span = span;
							t->dx = dx;
							t->dy = dy;
							t->interpolate = true;
							t->displayGrid = false;
							out.motion = std::move(t);
						}
						if (pe.body != bodyAngles)
						{
							auto prevPose = std::make_shared<UnitPose::Sample>();
							prevPose->identity = id;
							prevPose->model = node;
							prevPose->epoch = 1;
							prevPose->tick = 1;
							prevPose->tickStart = prevClock;
							prevPose->body = pe.body;
							prevPose->pieces.resize(1);
							out.previousPose = std::move(prevPose);
							out.currentTick = 2;
							out.currentTickStart = lastClock;
							out.poseIdentity = id;
						}
					}
				}
			}

			if (currMap.size() < 2048)
			{
				currMap.emplace(key, Entry{ wx, walt, wz, bodyAngles, out });
			}
			return out;
		}
	};

	bool Install();
	void Shutdown();
	void ClearAll();
	bool IsInstalled();
	void ResolveBlastDebris(uint64_t identity, const void* node,
		int32_t wx, int32_t walt, int32_t wz,
		const std::array<WORD, 3>& rawAngles,
		int32_t gameTime, int16_t camX, int16_t camZ,
		DebrisMotion& out);
}
