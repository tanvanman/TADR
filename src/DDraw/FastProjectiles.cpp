#include "config.h"
#if HARDWARE_RENDERER_ENABLE
#include "FastProjectiles.h"
#include "iddrawsurface.h"
#include "FunctionPatch.h"
#include "HardwareFrameBridge.h"
#include "ModelCapture.h"
#include "ModelOptions.h"
#include "NativeStockDraws.h"
#include "tamem.h"
#include "tafunctions.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <memory>
#include <vector>

namespace
{
	using DrawWeaponsFn = void(__stdcall*)(void* targetPtr);
	using DrawDebrisPieceFn = void(__stdcall*)(void* targetPtr, void* debrisPtr, void* pieceState);
	using DrawGafFn = void(__stdcall*)(void* targetPtr, const void* gaf, int x, int y);
	using Draw3DOFn = void(__stdcall*)(void* targetPtr, const int32_t* pos3, const void* node, const WORD* rot3);
	using DrawLensFn = void(__stdcall*)(void* targetPtr, const void* lens, int x, int y);

	// Retail 0x49BE60 entry bytes:
	//   49be60: 83 ec 68           sub esp, 0x68
	//   49be63: a1 e8 1d 51 00     mov eax, [0x511de8]
	const BYTE kBytesDrawWeapons[] = { 0x83, 0xEC, 0x68, 0xA1, 0xE8, 0x1D, 0x51, 0x00 };
	constexpr DWORD kAddrDrawWeapons = 0x0049BE60u;

	// Retail 0x4211D0 entry bytes (DrawDebrisPiece, ret 0x0C):
	//   4211d0: b8 58 3f 00 00     mov eax, 0x3f58
	//   4211d5: e8 46 39 0c 00     call __chkstk
	const BYTE kBytesDrawDebrisPiece[] = { 0xB8, 0x58, 0x3F, 0x00, 0x00, 0xE8, 0x46, 0x39, 0x0C, 0x00 };
	constexpr DWORD kAddrDrawDebrisPiece = 0x004211D0u;

	constexpr int kMaxProjectiles = 4096;
	constexpr size_t kMaxCommands = 32768;

	enum class StockItemKind { None, Lens, GafKeyed, GafBlended, Model3DO };
	struct PendingStockItem
	{
		StockItemKind kind = StockItemKind::None;
		const void* ptr = nullptr;
		const void* ptr2 = nullptr;
		int x = 0, y = 0;
		int32_t sp[3] = {};
		WORD rot[3] = {};
		WORD rot2[3] = {};
	};

	__forceinline bool NodeHasGeometry(const void* node)
	{
		if (!node) return false;
		const auto* m = static_cast<const Model3DONode*>(node);
		return m->VertexCount > 0 && m->FaceCount > 0;
	}

	std::unique_ptr<FunctionPatch> g_drawWeaponsPatch;
	std::unique_ptr<FunctionPatch> g_drawDebrisPatch;
	bool g_installed = false;
	FastProjectiles::ProjectileMotionHistory g_history;
	FastProjectiles::DebrisMotionHistory g_debrisHistory;
	FastProjectiles::DebrisMotionHistory g_blastDebrisHistory;
	std::vector<HardwareFrameBridge::BattleDraw> g_commands;
	uint32_t g_lightningRng = 0x7A31C5E9u;

	__forceinline int WholePixel(int32_t fp)
	{
		return static_cast<int>(static_cast<int16_t>(static_cast<uint32_t>(fp) >> 16));
	}

	__forceinline uint32_t NextRng(uint32_t& state)
	{
		uint32_t x = state;
		x ^= x << 13;
		x ^= x >> 17;
		x ^= x << 5;
		state = x ? x : 0x6D2B79F5u;
		return state;
	}

	__forceinline int Jitter5(uint32_t& rng)
	{
		return static_cast<int>(NextRng(rng) % 11u) - 5;
	}

	struct ProjectileFog
	{
		BYTE player = 0;
		bool byteGrid = false;
		unsigned width = 0;
		unsigned height = 0;
		const BYTE* cells = nullptr;
	};

	bool ReadFog(const TAdynmemStruct* ta, ProjectileFog& fog)
	{
		const BYTE player = static_cast<BYTE>(ta->LOS_Sight_PlayerID);
		if (player >= 10) return false;
		fog.player = player;
		fog.byteGrid = (ta->LosType & 2u) != 0;
		const PlayerStruct& ps = ta->Players[player];
		fog.width = static_cast<unsigned>(ps.LOS_Tilewidth);
		fog.height = static_cast<unsigned>(ps.LOS_Tileheight);
		if (!fog.width || !fog.height || fog.width > 16384u || fog.height > 16384u) return false;
		fog.cells = fog.byteGrid
			? ps.LOS_MEMORY_p
			: reinterpret_cast<const BYTE*>(ta->MAPPED_MEMORY_p);
		return fog.cells != nullptr;
	}

	__forceinline bool FogVisible(const ProjectileFog& fog, int x, int y)
	{
		const unsigned col = static_cast<unsigned>(x >> 5);
		const unsigned row = static_cast<unsigned>(y >> 5);
		if (col >= fog.width || row >= fog.height) return false;
		const size_t cell = static_cast<size_t>(row) * fog.width + col;
		if (fog.byteGrid) return fog.cells[cell] != 0;
		const WORD bits = reinterpret_cast<const WORD*>(fog.cells)[cell];
		return (bits & (1u << fog.player)) != 0;
	}

	// Returns 1 if appended, 0 if empty/invisible frame, -1 if GPU-ineligible (compound).
	int AppendGafFrame(std::vector<HardwareFrameBridge::BattleDraw>& out,
		const void* header, int sx, int sy,
		HardwareFrameBridge::BattleSpriteMode mode,
		const std::shared_ptr<const VisualMotion::Track>& motion,
		bool motionShadow)
	{
		if (!header) return 0;
		const auto& image = *reinterpret_cast<const NativeStockDraws::Gaf*>(header);
		if ((image.subimages & 0xFF) != 0) return -1;
		if (!image.width || !image.height) return 0;
		HardwareFrameBridge::BattleDraw cmd = {};
		cmd.x = sx - image.hotX;
		cmd.y = sy - image.hotY;
		cmd.width = image.width;
		cmd.height = image.height;
		cmd.data = image.color;
		cmd.key = image.key;
		cmd.compressed = image.compressed != 0;
		cmd.mode = mode;
		cmd.motion = motion;
		cmd.motionShadow = motionShadow;
		out.push_back(std::move(cmd));
		return 1;
	}

	int AppendSeqFrame(std::vector<HardwareFrameBridge::BattleDraw>& out,
		const BYTE* seq, int frame, int sx, int sy,
		HardwareFrameBridge::BattleSpriteMode mode,
		const std::shared_ptr<const VisualMotion::Track>& motion,
		bool motionShadow)
	{
		if (!seq || frame < 0) return 0;
		const WORD numFrames = *reinterpret_cast<const WORD*>(seq);
		if (frame >= static_cast<int>(numFrames)) return 0;
		const void* header = *reinterpret_cast<const void* const*>(seq + offsetof(FXGafStruct, FramePointers) + static_cast<size_t>(frame) * 8u);
		return AppendGafFrame(out, header, sx, sy, mode, motion, motionShadow);
	}

	void AppendLine(std::vector<HardwareFrameBridge::BattleDraw>& out,
		int x0, int y0, int x1, int y1, BYTE color,
		const std::shared_ptr<const VisualMotion::Track>& m0,
		const std::shared_ptr<const VisualMotion::Track>& m1)
	{
		HardwareFrameBridge::BattleDraw cmd = {};
		cmd.isLine = true;
		cmd.x = x0;
		cmd.y = y0;
		cmd.x1 = x1;
		cmd.y1 = y1;
		cmd.lineColor = color;
		cmd.motion = m0;
		cmd.tailMotion = m1;
		out.push_back(std::move(cmd));
	}

	void AppendBoltLine(std::vector<HardwareFrameBridge::BattleDraw>& out,
		int x0, int y0, int x1, int y1, BYTE color,
		const std::shared_ptr<const VisualMotion::Track>& headTrack,
		const std::shared_ptr<const VisualMotion::Track>& tailTrack,
		bool boltLerp, float u0, float u1)
	{
		HardwareFrameBridge::BattleDraw cmd = {};
		cmd.isLine = true;
		cmd.x = x0;
		cmd.y = y0;
		cmd.x1 = x1;
		cmd.y1 = y1;
		cmd.lineColor = color;
		cmd.motion = headTrack;
		cmd.tailMotion = tailTrack;
		cmd.lineBoltLerp = boltLerp;
		cmd.lineU0 = u0;
		cmd.lineU1 = u1;
		out.push_back(std::move(cmd));
	}

	// Returns true if the 3DO projectile's interpolated travel stays comfortably
	// inside the viewport clip so it can glide without HUD edge clipping.
	bool ModelMotionInsideClip(int sx, int sy, const RECT& clip,
		const std::shared_ptr<const VisualMotion::Track>& motion, int margin)
	{
		if (!motion || !motion->interpolate) return false;
		const int px = static_cast<int>(floorf(sx - motion->dx));
		const int py = static_cast<int>(floorf(sy - motion->dy));
		return sx - margin >= clip.left && sx + margin <= clip.right &&
			sy - margin >= clip.top && sy + margin <= clip.bottom &&
			px - margin >= clip.left && px + margin <= clip.right &&
			py - margin >= clip.top && py + margin <= clip.bottom;
	}

	// Core pass chunk builder separated for SEH safety (no C++ objects with
	// destructors inside the __try block). Returns:
	//   2 = more projectiles remain (flush g_commands, run pendingStock if set, continue from nextIdx)
	//   1 = final chunk has commands (flush g_commands, run pendingStock if set, done)
	//   0 = nothing to draw in this chunk (run pendingStock if set, done)
	//  -1 = fail-closed fallback to stock 0x49BE60 (only safe when startIdx == 0)
	int BuildProjectileChunk(const NativeStockDraws::Target& target, const BYTE* root,
		int startIdx, int& nextIdx, PendingStockItem& pendingStock)
	{
		pendingStock = {};
		g_commands.clear();
		const auto* ta = reinterpret_cast<const TAdynmemStruct*>(root);
		const int numProjectiles = ta->NumProjectiles;
		if (numProjectiles <= 0)
		{
			if (startIdx == 0)
			{
				LARGE_INTEGER now, freq;
				QueryPerformanceCounter(&now);
				QueryPerformanceFrequency(&freq);
				const int gameTime = ta->GameTime;
				const int16_t camX = static_cast<int16_t>(ta->EyeBallMapXPos);
				const int16_t camZ = static_cast<int16_t>(ta->EyeBallMapYPos);
				g_history.BeginFrame(gameTime, camX, camZ, now.QuadPart, freq.QuadPart);
			}
			nextIdx = 0;
			return 0;
		}
		if (numProjectiles > kMaxProjectiles) return -1;
		if (startIdx >= numProjectiles) { nextIdx = numProjectiles; return 0; }

		const ProjectileStruct* projectileArray = ta->Projectiles;
		if (!projectileArray) return -1;

		// Recorder's WeaponProjectileFlameStreamHook splices 0x49C39E after DllMain
		// to substitute custom flame GAFs when a renderType-5 weapon has Color1 != 0.
		// Check at draw time so late recorder patches are seen, and defer to stock
		// 0x49BE60 whenever a custom-colour flame projectile is active.
		static constexpr DWORD kAddrFlameStreamHook = 0x0049C39Eu;
		static const BYTE kBytesFlameStreamHook[6] = { 0x8B, 0xBF, 0xF3, 0x47, 0x01, 0x00 };
		if (startIdx == 0 &&
			std::memcmp(reinterpret_cast<const void*>(kAddrFlameStreamHook),
				kBytesFlameStreamHook, sizeof(kBytesFlameStreamHook)) != 0)
		{
			for (int i = 0; i < numProjectiles; ++i)
			{
				const ProjectileStruct& p = projectileArray[i];
				if (p.InactiveFlag == 0 && p.Weapon &&
					static_cast<BYTE>(p.Weapon->RenderType) == 5u &&
					p.Weapon->Color1 != 0)
				{
					return -1;
				}
			}
		}

		ProjectileFog fog = {};
		if (!ReadFog(ta, fog)) return -1;

		const int gameTime = ta->GameTime;
		const int16_t camX = static_cast<int16_t>(ta->EyeBallMapXPos);
		const int16_t camZ = static_cast<int16_t>(ta->EyeBallMapYPos);
		const int biasX = 128 - static_cast<int>(camX);
		const int biasY = 32 - static_cast<int>(camZ);

		const BYTE* shadowSeq = reinterpret_cast<const BYTE*>(ta->ProjectileShadowGaf);
		const void* shadowHeader = nullptr;
		if (shadowSeq && *reinterpret_cast<const WORD*>(shadowSeq) > 0)
		{
			shadowHeader = *reinterpret_cast<const void* const*>(shadowSeq + offsetof(FXGafStruct, FramePointers));
			if (shadowHeader)
			{
				const auto& shadowImg = *reinterpret_cast<const NativeStockDraws::Gaf*>(shadowHeader);
				if ((shadowImg.subimages & 0xFF) != 0) return -1;
			}
		}
		const BYTE* laserColorLut = ta->desktopGUI.WeaponColorLut;

		const bool smooth = ModelOptions::Smooth();
		LARGE_INTEGER now, freq;
		QueryPerformanceCounter(&now);
		QueryPerformanceFrequency(&freq);
		if (startIdx == 0)
		{
			if (smooth)
			{
				g_history.BeginFrame(gameTime, camX, camZ, now.QuadPart, freq.QuadPart);
			}
			else
			{
				g_history.Clear();
			}
		}

		const RECT clip = target.clip;
		const int cullMinX = clip.left - 256;
		const int cullMaxX = clip.right + 256;
		const int cullMinY = clip.top - 256;
		const int cullMaxY = clip.bottom + 256;

		g_commands.clear();
		uint32_t rng = g_lightningRng ^ (static_cast<uint32_t>(gameTime) * 2654435761u) ^
			static_cast<uint32_t>(now.LowPart) ^ static_cast<uint32_t>(startIdx * 1664525u);
		g_lightningRng = NextRng(rng);

		for (int i = startIdx; i < numProjectiles; ++i)
		{
			if (g_commands.size() + 64u >= kMaxCommands)
			{
				nextIdx = i;
				return 2;
			}

			const ProjectileStruct& projStruct = projectileArray[i];
			if (projStruct.InactiveFlag != 0) continue;

			const int32_t headXFp = (static_cast<int32_t>(projStruct.XPos) << 16) | static_cast<uint16_t>(projStruct.data0_1);
			const int32_t headAltFp = (static_cast<int32_t>(projStruct.ZPos) << 16) | static_cast<uint16_t>(projStruct.data0_2);
			const int32_t headZFp = (static_cast<int32_t>(projStruct.YPos) << 16) | static_cast<uint16_t>(projStruct.data0_3);
			const int headX = WholePixel(headXFp);
			const int headAlt = WholePixel(headAltFp);
			const int headZ = WholePixel(headZFp);
			const int fogY = headZ - (headAlt >> 1);
			if (!FogVisible(fog, headX, fogY)) continue;

			const WeaponStruct* weaponStruct = projStruct.Weapon;
			if (!weaponStruct) continue;
			const BYTE renderType = static_cast<BYTE>(weaponStruct->RenderType);

			const int hx = headX + biasX;
			const int hy = fogY + biasY;

			// Rare refraction/lens ball (RenderType 2): flush GPU batch, run only this lens ball, resume GPU.
			if (renderType == 2)
			{
				const RECT vis = ta->GameSreen_Rect;
				if (hx >= vis.left && hx <= vis.right && hy >= vis.top && hy <= vis.bottom)
				{
					const void* lens = ta->LensGaf;
					if (lens)
					{
						pendingStock.kind = StockItemKind::Lens;
						pendingStock.ptr = lens;
						pendingStock.x = hx;
						pendingStock.y = hy;
						nextIdx = i + 1;
						return (nextIdx < numProjectiles) ? 2 : (g_commands.empty() ? 0 : 1);
					}
				}
				continue;
			}

			int32_t tailXFp = 0, tailAltFp = 0, tailZFp = 0;
			int tx = hx, ty = hy;
			const bool isBeamOrBolt = (renderType == 0 || renderType == 7);
			if (isBeamOrBolt)
			{
				tailXFp = projStruct.XPosStart;
				tailAltFp = projStruct.ZPosStart;
				tailZFp = projStruct.YPosStart;
				tx = WholePixel(tailXFp) + biasX;
				ty = WholePixel(tailZFp) - (WholePixel(tailAltFp) >> 1) + biasY;
				const int minX = (std::min)(hx, tx);
				const int maxX = (std::max)(hx, tx);
				const int minY = (std::min)(hy, ty);
				const int maxY = (std::max)(hy, ty);
				if (maxX < cullMinX || minX > cullMaxX || maxY < cullMinY || minY > cullMaxY) continue;
			}
			else
			{
				if (hx < cullMinX || hx > cullMaxX || hy < cullMinY || hy > cullMaxY)
				{
					// Also check ground shadow altitude for high-altitude missiles/plasma.
					const uint16_t gh = projStruct.GroundHeight;
					const int syShadowCheck = headZ - static_cast<int>(gh >> 1) + biasY;
					if (hx < cullMinX || hx > cullMaxX || syShadowCheck < cullMinY || syShadowCheck > cullMaxY)
						continue;
				}
			}

			const int32_t spawnTick = projStruct.SpawnTick;
			const int32_t deathTick = projStruct.DeathTick;
			const uintptr_t attacker = reinterpret_cast<uintptr_t>(projStruct.AttackerUnitPtr);
			const uint16_t groundH = projStruct.GroundHeight;

			FastProjectiles::ProjectileTracks tracks;
			if (smooth)
			{
				const FastProjectiles::ProjectileKey key = {
					reinterpret_cast<uintptr_t>(weaponStruct), spawnTick, deathTick, attacker
				};
				const FastProjectiles::ProjectileSample sample = {
					headXFp, headAltFp, headZFp, tailXFp, tailAltFp, tailZFp, groundH
				};
				tracks = g_history.Resolve(key, sample, isBeamOrBolt);
			}

			const int syShadow = headZ - static_cast<int>(groundH >> 1) + biasY;

			if (renderType == 0)
			{
				// Lasers (0x49BF52..0x49C097)
				const BYTE rawC1 = weaponStruct->Color1;
				const BYTE rawC2 = weaponStruct->Color2;
				const BYTE c1 = laserColorLut[rawC1];
				int x0 = hx, y0 = hy, x1 = tx, y1 = ty;
				auto m0 = tracks.head;
				auto m1 = tracks.tail;
				if (rawC2 != 0)
				{
					const BYTE c2 = laserColorLut[rawC2];
					const int adx = std::abs(x0 - x1);
					const int ady = std::abs(y0 - y1);
					if (adx > ady)
					{
						if (x0 > x1)
						{
							std::swap(x0, x1);
							std::swap(y0, y1);
							std::swap(m0, m1);
						}
						AppendLine(g_commands, x0, y0 - 1, x1, y1 - 1, c2, m0, m1);
					}
					else
					{
						if (y0 > y1)
						{
							std::swap(x0, x1);
							std::swap(y0, y1);
							std::swap(m0, m1);
						}
						AppendLine(g_commands, x0 - 1, y0, x1 + 1, y1, c2, m0, m1);
					}
				}
				AppendLine(g_commands, x0, y0, x1, y1, c1, m0, m1);
			}
			else if (renderType == 1 || renderType == 3 || renderType == 6)
			{
				// 3DO projectiles: 1=Rockets/Missiles (+child flame), 3=Unrotated, 6=Raw-rotated
				if (shadowHeader)
				{
					const int r = AppendGafFrame(g_commands, shadowHeader, hx, syShadow,
						HardwareFrameBridge::BattleSpriteMode::Blended, tracks.head, true);
					if (r < 0)
					{
						pendingStock.kind = StockItemKind::GafBlended;
						pendingStock.ptr = shadowHeader;
						pendingStock.x = hx;
						pendingStock.y = syShadow;
						nextIdx = i + 1;
						return (nextIdx < numProjectiles) ? 2 : (g_commands.empty() ? 0 : 1);
					}
				}
				const void* node = reinterpret_cast<const void*>(static_cast<uintptr_t>(weaponStruct->ModelDebris));
				if (!node) continue;

				std::array<WORD, 3> rot = { 0, 0, 0 };
				if (renderType == 1)
				{
					rot[0] = projStruct.PitchTurn;
					rot[1] = static_cast<WORD>(static_cast<WORD>(projStruct.XTurn) + 0x8000u);
					rot[2] = static_cast<WORD>(static_cast<WORD>(projStruct.ZTurn) + 0x8000u);
				}
				else if (renderType == 6)
				{
					rot[0] = projStruct.PitchTurn;
					rot[1] = static_cast<WORD>(projStruct.XTurn);
					rot[2] = static_cast<WORD>(projStruct.ZTurn);
				}

				const auto modelMotion = ModelMotionInsideClip(hx, hy, clip, tracks.head, 48)
					? tracks.head : std::shared_ptr<const VisualMotion::Track>{};

				const void* child = (renderType == 1 && deathTick > gameTime)
					? static_cast<const Model3DONode*>(node)->pChild
					: nullptr;
				std::array<WORD, 3> flameRot = rot;
				if (child)
				{
					const uint32_t typeMask = weaponStruct->WeaponTypeMask;
					if ((typeMask >> 21u) & 1u)
					{
						flameRot[0] = projStruct.FlameTurn;
					}
				}

				bool bodyFailed = false;
				if (NodeHasGeometry(node))
				{
					HardwareFrameBridge::Unit bodyUnit;
					if (ModelCapture::CaptureEffect(node, rot, bodyUnit, modelMotion))
					{
						HardwareFrameBridge::BattleDraw bodyCmd = {};
						bodyCmd.x = hx;
						bodyCmd.y = hy;
						bodyCmd.model = std::make_shared<const HardwareFrameBridge::Unit>(std::move(bodyUnit));
						g_commands.push_back(std::move(bodyCmd));
					}
					else
					{
						bodyFailed = true;
					}
				}

				if (bodyFailed)
				{
					pendingStock.kind = StockItemKind::Model3DO;
					pendingStock.ptr = node;
					pendingStock.sp[0] = headXFp - (static_cast<int32_t>(camX) << 16);
					pendingStock.sp[1] = headAltFp;
					pendingStock.sp[2] = headZFp - (static_cast<int32_t>(camZ) << 16);
					pendingStock.rot[0] = rot[0]; pendingStock.rot[1] = rot[1]; pendingStock.rot[2] = rot[2];
					if (child && NodeHasGeometry(child))
					{
						pendingStock.ptr2 = child;
						pendingStock.rot2[0] = flameRot[0]; pendingStock.rot2[1] = flameRot[1]; pendingStock.rot2[2] = flameRot[2];
					}
					nextIdx = i + 1;
					return (nextIdx < numProjectiles) ? 2 : (g_commands.empty() ? 0 : 1);
				}

				if (child && NodeHasGeometry(child))
				{
					HardwareFrameBridge::Unit flameUnit;
					if (ModelCapture::CaptureEffect(child, flameRot, flameUnit, modelMotion))
					{
						HardwareFrameBridge::BattleDraw flameCmd = {};
						flameCmd.x = hx;
						flameCmd.y = hy;
						flameCmd.model = std::make_shared<const HardwareFrameBridge::Unit>(std::move(flameUnit));
						g_commands.push_back(std::move(flameCmd));
					}
					else
					{
						pendingStock.kind = StockItemKind::Model3DO;
						pendingStock.ptr = child;
						pendingStock.sp[0] = headXFp - (static_cast<int32_t>(camX) << 16);
						pendingStock.sp[1] = headAltFp;
						pendingStock.sp[2] = headZFp - (static_cast<int32_t>(camZ) << 16);
						pendingStock.rot[0] = flameRot[0]; pendingStock.rot[1] = flameRot[1]; pendingStock.rot[2] = flameRot[2];
						nextIdx = i + 1;
						return (nextIdx < numProjectiles) ? 2 : (g_commands.empty() ? 0 : 1);
					}
				}
			}
			else if (renderType == 4)
			{
				// Plasma / EMG / Cannon / Bertha sprites (0x49C268..0x49C37D)
				const BYTE color = weaponStruct->Color1;
				if (color == 0xFFu) continue;
				if (shadowHeader)
				{
					const int r = AppendGafFrame(g_commands, shadowHeader, hx, syShadow,
						HardwareFrameBridge::BattleSpriteMode::Blended, tracks.head, true);
					if (r < 0)
					{
						pendingStock.kind = StockItemKind::GafBlended;
						pendingStock.ptr = shadowHeader;
						pendingStock.x = hx;
						pendingStock.y = syShadow;
						nextIdx = i + 1;
						return (nextIdx < numProjectiles) ? 2 : (g_commands.empty() ? 0 : 1);
					}
				}
				if (color <= 4u)
				{
					const BYTE* seq = reinterpret_cast<const BYTE*>(ta->PlasmaGafSeqs[color]);
					if (seq)
					{
						const WORD numFrames = *reinterpret_cast<const WORD*>(seq);
						if (numFrames > 0)
						{
							const int frame = (gameTime - spawnTick) % static_cast<int>(numFrames);
							if (frame >= 0 && frame < static_cast<int>(numFrames))
							{
								const int r = AppendSeqFrame(g_commands, seq, frame, hx, hy,
									HardwareFrameBridge::BattleSpriteMode::Keyed, tracks.head, false);
								if (r < 0)
								{
									const void* header = *reinterpret_cast<const void* const*>(seq + offsetof(FXGafStruct, FramePointers) + static_cast<size_t>(frame) * 8u);
									pendingStock.kind = StockItemKind::GafKeyed;
									pendingStock.ptr = header;
									pendingStock.x = hx;
									pendingStock.y = hy;
									nextIdx = i + 1;
									return (nextIdx < numProjectiles) ? 2 : (g_commands.empty() ? 0 : 1);
								}
							}
						}
					}
				}
			}
			else if (renderType == 5)
			{
				// Flares (0x49C382..0x49C413)
				const BYTE* seq = reinterpret_cast<const BYTE*>(ta->FlareFireGaf);
				const WORD lifetime = weaponStruct->Lifetime;
				if (seq && lifetime > 0)
				{
					const WORD numFrames = *reinterpret_cast<const WORD*>(seq);
					if (numFrames > 0)
					{
						const int n = static_cast<int>(numFrames);
						const int frame = n - ((deathTick - gameTime) * n) / static_cast<int>(lifetime);
						if (frame >= 0 && frame < n)
						{
							const int r = AppendSeqFrame(g_commands, seq, frame, hx, hy,
								HardwareFrameBridge::BattleSpriteMode::Blended, tracks.head, false);
							if (r < 0)
							{
								const void* header = *reinterpret_cast<const void* const*>(seq + offsetof(FXGafStruct, FramePointers) + static_cast<size_t>(frame) * 8u);
								pendingStock.kind = StockItemKind::GafBlended;
								pendingStock.ptr = header;
								pendingStock.x = hx;
								pendingStock.y = hy;
								nextIdx = i + 1;
								return (nextIdx < numProjectiles) ? 2 : (g_commands.empty() ? 0 : 1);
							}
						}
					}
				}
			}
			else if (renderType == 7)
			{
				// Lightning (0x49C48C..0x49C727)
				const BYTE c1 = laserColorLut[weaponStruct->Color1];
				const double dx = static_cast<double>(static_cast<int64_t>(headXFp) - tailXFp);
				const double dy = static_cast<double>(static_cast<int64_t>(headAltFp) - tailAltFp);
				const double dz = static_cast<double>(static_cast<int64_t>(headZFp) - tailZFp);
				const double lenWorld = std::sqrt(dx * dx + dy * dy + dz * dz) / 65536.0;
				int steps = static_cast<int>(std::floor(lenWorld / 5.0));
				if (steps <= 0) continue;
				if (steps > 256) steps = 256;
				if (!g_commands.empty() && g_commands.size() + static_cast<size_t>(steps) * 2u >= kMaxCommands)
				{
					nextIdx = i;
					return 2;
				}

				const int32_t stepX = static_cast<int32_t>((static_cast<int64_t>(headXFp) - tailXFp) / steps);
				const int32_t stepAlt = static_cast<int32_t>((static_cast<int64_t>(headAltFp) - tailAltFp) / steps);
				const int32_t stepZ = static_cast<int32_t>((static_cast<int64_t>(headZFp) - tailZFp) / steps);
				const bool boltLerp = (tracks.head != nullptr || tracks.tail != nullptr);
				const float invSteps = 1.0f / static_cast<float>(steps);

				for (int pass = 0; pass < 2; ++pass)
				{
					int32_t baseX = tailXFp, baseAlt = tailAltFp, baseZ = tailZFp;
					int prevSx = WholePixel(baseX) + biasX;
					int prevSy = WholePixel(baseZ) - (WholePixel(baseAlt) >> 1) + biasY;
					for (int s = 0; s < steps; ++s)
					{
						baseX += stepX;
						baseAlt += stepAlt;
						baseZ += stepZ;
						const int jx = WholePixel(baseX) + Jitter5(rng);
						const int jalt = WholePixel(baseAlt) + Jitter5(rng);
						const int jz = WholePixel(baseZ) + Jitter5(rng);
						const int curSx = jx + biasX;
						const int curSy = jz - (jalt >> 1) + biasY;
						AppendBoltLine(g_commands, prevSx, prevSy, curSx, curSy, c1,
							tracks.head, tracks.tail, boltLerp,
							static_cast<float>(s) * invSteps,
							static_cast<float>(s + 1) * invSteps);
						prevSx = curSx;
						prevSy = curSy;
					}
				}
			}
		}
		nextIdx = numProjectiles;
		return g_commands.empty() ? 0 : 1;
	}

	void ExecutePendingStockItem(void* targetPtr, const PendingStockItem& item)
	{
		if (item.kind == StockItemKind::None || !item.ptr) return;
		if (item.kind == StockItemKind::Lens)
		{
			reinterpret_cast<DrawLensFn>(0x004B9360u)(targetPtr, item.ptr, item.x, item.y);
		}
		else if (item.kind == StockItemKind::GafKeyed)
		{
			reinterpret_cast<DrawGafFn>(0x004B7F90u)(targetPtr, item.ptr, item.x, item.y);
		}
		else if (item.kind == StockItemKind::GafBlended)
		{
			reinterpret_cast<DrawGafFn>(0x004B8500u)(targetPtr, item.ptr, item.x, item.y);
		}
		else if (item.kind == StockItemKind::Model3DO)
		{
			int32_t sp[3] = { item.sp[0], item.sp[1], item.sp[2] };
			WORD rot[3] = { item.rot[0], item.rot[1], item.rot[2] };
			reinterpret_cast<Draw3DOFn>(0x0046BAE0u)(targetPtr, sp, item.ptr, rot);
			if (item.ptr2)
			{
				WORD rot2[3] = { item.rot2[0], item.rot2[1], item.rot2[2] };
				reinterpret_cast<Draw3DOFn>(0x0046BAE0u)(targetPtr, sp, item.ptr2, rot2);
			}
		}
	}

	bool ReadTargetAndRoot(void* targetPtr, NativeStockDraws::Target& outTarget, const BYTE*& outRoot)
	{
		__try
		{
			if (!targetPtr) return false;
			outTarget = *reinterpret_cast<const NativeStockDraws::Target*>(targetPtr);
			outRoot = reinterpret_cast<const BYTE*>(*TAmainStruct_PtrPtr);
			return outTarget.pixels != nullptr && outTarget.pitch > 0 && outRoot != nullptr;
		}
		__except (EXCEPTION_EXECUTE_HANDLER)
		{
			return false;
		}
	}

	using DrawLineFn = int(__stdcall*)(void*, int, int, int, int, DWORD);

	void DrawRemainingStockProjectiles(void* targetPtr, const BYTE* root, int startIdx)
	{
		const auto* ta = reinterpret_cast<const TAdynmemStruct*>(root);
		const int numProjectiles = ta->NumProjectiles;
		if (startIdx < 0 || startIdx >= numProjectiles || numProjectiles > kMaxProjectiles) return;
		const ProjectileStruct* projectileArray = ta->Projectiles;
		if (!projectileArray) return;
		ProjectileFog fog = {};
		if (!ReadFog(ta, fog)) return;

		const int gameTime = ta->GameTime;
		const int16_t camX = static_cast<int16_t>(ta->EyeBallMapXPos);
		const int16_t camZ = static_cast<int16_t>(ta->EyeBallMapYPos);
		const int biasX = 128 - static_cast<int>(camX);
		const int biasY = 32 - static_cast<int>(camZ);
		const BYTE* laserColorLut = ta->desktopGUI.WeaponColorLut;
		const BYTE* shadowSeq = reinterpret_cast<const BYTE*>(ta->ProjectileShadowGaf);
		const void* shadowHeader = (shadowSeq && *reinterpret_cast<const WORD*>(shadowSeq) > 0)
			? *reinterpret_cast<const void* const*>(shadowSeq + offsetof(FXGafStruct, FramePointers))
			: nullptr;

		const auto drawLine = reinterpret_cast<DrawLineFn>(0x004BE950u);
		const auto drawGafKeyed = reinterpret_cast<DrawGafFn>(0x004B7F90u);
		const auto drawGafBlended = reinterpret_cast<DrawGafFn>(0x004B8500u);
		const auto drawLens = reinterpret_cast<DrawLensFn>(0x004B9360u);
		const auto draw3DO = reinterpret_cast<Draw3DOFn>(0x0046BAE0u);
		uint32_t rng = g_lightningRng ^ (static_cast<uint32_t>(gameTime) * 2654435761u) ^ static_cast<uint32_t>(startIdx * 1664525u);
		g_lightningRng = NextRng(rng);

		for (int i = startIdx; i < numProjectiles; ++i)
		{
			const ProjectileStruct& p = projectileArray[i];
			if (p.InactiveFlag != 0) continue;
			const int32_t headXFp = (static_cast<int32_t>(p.XPos) << 16) | static_cast<uint16_t>(p.data0_1);
			const int32_t headAltFp = (static_cast<int32_t>(p.ZPos) << 16) | static_cast<uint16_t>(p.data0_2);
			const int32_t headZFp = (static_cast<int32_t>(p.YPos) << 16) | static_cast<uint16_t>(p.data0_3);
			const int headX = WholePixel(headXFp);
			const int headAlt = WholePixel(headAltFp);
			const int headZ = WholePixel(headZFp);
			const int fogY = headZ - (headAlt >> 1);
			if (!FogVisible(fog, headX, fogY)) continue;

			const WeaponStruct* w = p.Weapon;
			if (!w) continue;
			const BYTE renderType = static_cast<BYTE>(w->RenderType);
			const int hx = headX + biasX;
			const int hy = fogY + biasY;
			const int syShadow = headZ - static_cast<int>(p.GroundHeight >> 1) + biasY;

			if (renderType == 0)
			{
				const BYTE c1 = laserColorLut[w->Color1];
				int x0 = hx, y0 = hy;
				int x1 = WholePixel(p.XPosStart) + biasX;
				int y1 = WholePixel(p.YPosStart) - (WholePixel(p.ZPosStart) >> 1) + biasY;
				if (w->Color2 != 0)
				{
					const BYTE c2 = laserColorLut[w->Color2];
					if (std::abs(x0 - x1) > std::abs(y0 - y1))
					{
						if (x0 > x1) { std::swap(x0, x1); std::swap(y0, y1); }
						drawLine(targetPtr, x0, y0 - 1, x1, y1 - 1, c2);
					}
					else
					{
						if (y0 > y1) { std::swap(x0, x1); std::swap(y0, y1); }
						drawLine(targetPtr, x0 - 1, y0, x1 + 1, y1, c2);
					}
				}
				drawLine(targetPtr, x0, y0, x1, y1, c1);
			}
			else if (renderType == 2)
			{
				const RECT vis = ta->GameSreen_Rect;
				if (hx >= vis.left && hx <= vis.right && hy >= vis.top && hy <= vis.bottom && ta->LensGaf)
					drawLens(targetPtr, ta->LensGaf, hx, hy);
			}
			else if (renderType == 1 || renderType == 3 || renderType == 6)
			{
				if (shadowHeader) drawGafBlended(targetPtr, shadowHeader, hx, syShadow);
				const void* node = reinterpret_cast<const void*>(static_cast<uintptr_t>(w->ModelDebris));
				if (!node) continue;
				int32_t sp[3] = { headXFp - (static_cast<int32_t>(camX) << 16), headAltFp, headZFp - (static_cast<int32_t>(camZ) << 16) };
				WORD rot[3] = { 0, 0, 0 };
				if (renderType == 1)
				{
					rot[0] = p.PitchTurn;
					rot[1] = static_cast<WORD>(static_cast<WORD>(p.XTurn) + 0x8000u);
					rot[2] = static_cast<WORD>(static_cast<WORD>(p.ZTurn) + 0x8000u);
				}
				else if (renderType == 6)
				{
					rot[0] = p.PitchTurn; rot[1] = static_cast<WORD>(p.XTurn); rot[2] = static_cast<WORD>(p.ZTurn);
				}
				draw3DO(targetPtr, sp, node, rot);
				if (renderType == 1 && p.DeathTick > gameTime)
				{
					const void* child = static_cast<const Model3DONode*>(node)->pChild;
					if (child)
					{
						WORD flameRot[3] = { rot[0], rot[1], rot[2] };
						if ((w->WeaponTypeMask >> 21u) & 1u) flameRot[0] = p.FlameTurn;
						draw3DO(targetPtr, sp, child, flameRot);
					}
				}
			}
			else if (renderType == 4)
			{
				const BYTE color = w->Color1;
				if (color == 0xFFu) continue;
				if (shadowHeader) drawGafBlended(targetPtr, shadowHeader, hx, syShadow);
				if (color <= 4u)
				{
					const BYTE* seq = reinterpret_cast<const BYTE*>(ta->PlasmaGafSeqs[color]);
					if (seq)
					{
						const WORD numFrames = *reinterpret_cast<const WORD*>(seq);
						if (numFrames > 0)
						{
							const int frame = (gameTime - p.SpawnTick) % static_cast<int>(numFrames);
							if (frame >= 0 && frame < static_cast<int>(numFrames))
							{
								const void* header = *reinterpret_cast<const void* const*>(seq + offsetof(FXGafStruct, FramePointers) + static_cast<size_t>(frame) * 8u);
								if (header) drawGafKeyed(targetPtr, header, hx, hy);
							}
						}
					}
				}
			}
			else if (renderType == 5)
			{
				const BYTE* seq = reinterpret_cast<const BYTE*>(ta->FlareFireGaf);
				const WORD lifetime = w->Lifetime;
				if (seq && lifetime > 0)
				{
					const WORD numFrames = *reinterpret_cast<const WORD*>(seq);
					if (numFrames > 0)
					{
						const int n = static_cast<int>(numFrames);
						const int frame = n - ((p.DeathTick - gameTime) * n) / static_cast<int>(lifetime);
						if (frame >= 0 && frame < n)
						{
							const void* header = *reinterpret_cast<const void* const*>(seq + offsetof(FXGafStruct, FramePointers) + static_cast<size_t>(frame) * 8u);
							if (header) drawGafBlended(targetPtr, header, hx, hy);
						}
					}
				}
			}
			else if (renderType == 7)
			{
				const BYTE c1 = laserColorLut[w->Color1];
				const int32_t tailXFp = p.XPosStart, tailAltFp = p.ZPosStart, tailZFp = p.YPosStart;
				const double dx = static_cast<double>(static_cast<int64_t>(headXFp) - tailXFp);
				const double dy = static_cast<double>(static_cast<int64_t>(headAltFp) - tailAltFp);
				const double dz = static_cast<double>(static_cast<int64_t>(headZFp) - tailZFp);
				int steps = static_cast<int>(std::floor(std::sqrt(dx * dx + dy * dy + dz * dz) / (65536.0 * 5.0)));
				if (steps <= 0) continue;
				if (steps > 256) steps = 256;
				const int32_t stepX = static_cast<int32_t>((static_cast<int64_t>(headXFp) - tailXFp) / steps);
				const int32_t stepAlt = static_cast<int32_t>((static_cast<int64_t>(headAltFp) - tailAltFp) / steps);
				const int32_t stepZ = static_cast<int32_t>((static_cast<int64_t>(headZFp) - tailZFp) / steps);
				for (int pass = 0; pass < 2; ++pass)
				{
					int32_t baseX = tailXFp, baseAlt = tailAltFp, baseZ = tailZFp;
					int prevSx = WholePixel(baseX) + biasX;
					int prevSy = WholePixel(baseZ) - (WholePixel(baseAlt) >> 1) + biasY;
					for (int s = 0; s < steps; ++s)
					{
						baseX += stepX; baseAlt += stepAlt; baseZ += stepZ;
						const int curSx = WholePixel(baseX) + Jitter5(rng) + biasX;
						const int curSy = WholePixel(baseZ) + Jitter5(rng) - ((WholePixel(baseAlt) + Jitter5(rng)) >> 1) + biasY;
						drawLine(targetPtr, prevSx, prevSy, curSx, curSy, c1);
						prevSx = curSx; prevSy = curSy;
					}
				}
			}
		}
	}

	void SafeDrawRemainingStockProjectiles(void* targetPtr, const BYTE* root, int startIdx)
	{
		__try
		{
			DrawRemainingStockProjectiles(targetPtr, root, startIdx);
		}
		__except (EXCEPTION_EXECUTE_HANDLER)
		{
		}
	}

	int SafeBuildProjectileChunk(const NativeStockDraws::Target& target, const BYTE* root,
		int startIdx, int& nextIdx, PendingStockItem& pendingStock)
	{
		__try
		{
			return BuildProjectileChunk(target, root, startIdx, nextIdx, pendingStock);
		}
		__except (EXCEPTION_EXECUTE_HANDLER)
		{
			return -1;
		}
	}

	void __stdcall DrawWeaponsHook(void* targetPtr)
	{
		NativeStockDraws::Target target = {};
		const BYTE* root = nullptr;
		if (ReadTargetAndRoot(targetPtr, target, root))
		{
			// On retained GPU frames, the previous complete world frame already holds projectiles.
			if (HardwareFrameBridge::OmitRetainedWorldSprite(target.pixels, target.pitch))
			{
				return;
			}
			if (HardwareFrameBridge::NativeVulkanActive() &&
				HardwareFrameBridge::CanReplaceCPU() &&
				HardwareFrameBridge::WantsEffect(target.pixels, target.pitch))
			{
				bool anyCommitted = false;
				int startIdx = 0;
				struct ClearCommandsOnExit { ~ClearCommandsOnExit() { g_commands.clear(); } } clearCommands;
				try
				{
					for (int guard = 0; guard < kMaxProjectiles; ++guard)
					{
						int nextIdx = 0;
						PendingStockItem pendingStock;
						g_commands.clear();
						const int built = SafeBuildProjectileChunk(target, root, startIdx, nextIdx, pendingStock);
						if (built < 0)
						{
							if (anyCommitted)
							{
								SafeDrawRemainingStockProjectiles(targetPtr, root, startIdx);
								return;
							}
							break;
						}
						if (!g_commands.empty())
						{
							if (!HardwareFrameBridge::CaptureBattlePass(
								target.pixels, target.pitch, target.clip, g_commands,
								HardwareFrameBridge::BattlePass::Projectiles))
							{
								if (anyCommitted)
								{
									SafeDrawRemainingStockProjectiles(targetPtr, root, startIdx);
									return;
								}
								break;
							}
							g_commands.clear();
							anyCommitted = true;
						}
						if (pendingStock.kind != StockItemKind::None)
						{
							ExecutePendingStockItem(targetPtr, pendingStock);
							anyCommitted = true;
						}
						if (built != 2 || nextIdx <= startIdx)
						{
							return;
						}
						startIdx = nextIdx;
					}
					if (anyCommitted)
					{
						SafeDrawRemainingStockProjectiles(targetPtr, root, startIdx);
						return;
					}
				}
				catch (...)
				{
					if (anyCommitted)
					{
						SafeDrawRemainingStockProjectiles(targetPtr, root, startIdx);
						return;
					}
					// Fail closed to stock 0x49BE60.
				}
			}
		}
		if (g_drawWeaponsPatch && g_drawWeaponsPatch->Engine())
		{
			reinterpret_cast<DrawWeaponsFn>(g_drawWeaponsPatch->Engine())(targetPtr);
		}
	}

	struct DebrisPieceInputs
	{
		NativeStockDraws::Target target = {};
		const void* node = nullptr;
		int32_t wx = 0, walt = 0, wz = 0;
		std::array<WORD, 3> angles = {};
		BYTE playerColor = 0;
		int32_t gameTime = 0;
		int16_t camX = 0, camZ = 0;
		RECT vis = {};
	};

#pragma pack(push, 1)
	// Flying-debris piece state passed to 0x4211D0 (DrawDebrisPiece) from 0x421550.
	// Layout verified against TotalA.exe 0x4211D0..0x4213A0 and 0x421550..0x421614.
	struct FlyingDebrisPieceState
	{
		const void* node;          // +0x00 Model3DONode*
		BYTE unknown04[0x0C];      // +0x04..+0x0F
		WORD angleZ;               // +0x10 packed into angles[2] for RotateByAngles(0x4B6CC0)
		WORD angleY;               // +0x12 packed into angles[1]
		WORD angleX;               // +0x14 packed into angles[0]
		int32_t wx;                // +0x16 world X (16.16 fixed-point)
		int32_t walt;              // +0x1A world altitude (16.16 fixed-point)
		int32_t wz;                // +0x1E world Z (16.16 fixed-point)
		const void* rotatedVerts;  // +0x22
	};

	struct FlyingDebrisRecord
	{
		const UnitStruct* ownerUnit; // +0x00 used by 0x42132F..0x42134E for team colour
	};
#pragma pack(pop)
	static_assert(offsetof(FlyingDebrisPieceState, node) == 0x00, "FlyingDebrisPieceState::node");
	static_assert(offsetof(FlyingDebrisPieceState, angleZ) == 0x10, "FlyingDebrisPieceState::angleZ");
	static_assert(offsetof(FlyingDebrisPieceState, angleY) == 0x12, "FlyingDebrisPieceState::angleY");
	static_assert(offsetof(FlyingDebrisPieceState, angleX) == 0x14, "FlyingDebrisPieceState::angleX");
	static_assert(offsetof(FlyingDebrisPieceState, wx) == 0x16, "FlyingDebrisPieceState::wx");
	static_assert(offsetof(FlyingDebrisPieceState, walt) == 0x1A, "FlyingDebrisPieceState::walt");
	static_assert(offsetof(FlyingDebrisPieceState, wz) == 0x1E, "FlyingDebrisPieceState::wz");
	static_assert(offsetof(FlyingDebrisPieceState, rotatedVerts) == 0x22, "FlyingDebrisPieceState::rotatedVerts");
	static_assert(offsetof(FlyingDebrisRecord, ownerUnit) == 0x00, "FlyingDebrisRecord::ownerUnit");

	bool ReadDebrisPieceInputs(void* targetPtr, void* debrisPtr, void* pieceState, DebrisPieceInputs& out)
	{
		__try
		{
			if (!targetPtr || !debrisPtr || !pieceState) return false;
			const TAdynmemStruct* ta = *TAmainStruct_PtrPtr;
			if (!ta) return false;
			out.target = *reinterpret_cast<const NativeStockDraws::Target*>(targetPtr);
			if (!out.target.pixels || out.target.pitch <= 0) return false;
			const auto* ps = reinterpret_cast<const FlyingDebrisPieceState*>(pieceState);
			out.node = ps->node;
			if (!out.node) return false;
			// Match 0x4215AF..0x4215C5 angle packing for RotateByAngles(0x4B6CC0).
			out.angles[0] = ps->angleX;
			out.angles[1] = ps->angleY;
			out.angles[2] = ps->angleZ;
			out.wx = ps->wx;
			out.walt = ps->walt;
			out.wz = ps->wz;
			out.gameTime = ta->GameTime;
			out.camX = static_cast<int16_t>(ta->EyeBallMapXPos);
			out.camZ = static_cast<int16_t>(ta->EyeBallMapYPos);
			out.vis = ta->GameSreen_Rect;

			// Match 0x42132F..0x42134E team-colour lookup (gracefully defaults to 0 if null).
			out.playerColor = 0;
			const UnitStruct* unitPtr = reinterpret_cast<const FlyingDebrisRecord*>(debrisPtr)->ownerUnit;
			if (unitPtr && unitPtr->Owner_PlayerPtr0 && unitPtr->Owner_PlayerPtr0->PlayerInfo)
			{
				const BYTE c = static_cast<BYTE>(unitPtr->Owner_PlayerPtr0->PlayerInfo->PlayerLogoColor);
				if (c < 10u) out.playerColor = c;
			}
			return true;
		}
		__except (EXCEPTION_EXECUTE_HANDLER)
		{
			return false;
		}
	}

	void __stdcall DrawDebrisPieceHook(void* targetPtr, void* debrisPtr, void* pieceState)
	{
		DebrisPieceInputs in;
		if (ReadDebrisPieceInputs(targetPtr, debrisPtr, pieceState, in))
		{
			if (HardwareFrameBridge::OmitRetainedWorldSprite(in.target.pixels, in.target.pitch))
			{
				return;
			}
			const int sx = WholePixel(in.wx - (static_cast<int32_t>(in.camX) << 16)) + 128;
			const int sy = WholePixel(in.wz - (static_cast<int32_t>(in.camZ) << 16)) - (WholePixel(in.walt) >> 1) + 32;
			if (sx < in.vis.left || sx > in.vis.right || sy < in.vis.top || sy > in.vis.bottom)
			{
				return;
			}
			if (HardwareFrameBridge::NativeVulkanActive() &&
				HardwareFrameBridge::CanReplaceCPU() &&
				HardwareFrameBridge::WantsEffect(in.target.pixels, in.target.pitch))
			{
				try
				{
					FastProjectiles::DebrisMotion dm;
					std::shared_ptr<const VisualMotion::Track> safeMotion;
					if (ModelOptions::Smooth())
					{
						LARGE_INTEGER now, freq;
						QueryPerformanceCounter(&now);
						QueryPerformanceFrequency(&freq);
						g_debrisHistory.BeginTick(in.gameTime, in.camX, in.camZ, now.QuadPart, freq.QuadPart);
						const std::array<uint16_t, 3> body = { in.angles[2], in.angles[1], in.angles[0] };
						dm = g_debrisHistory.Resolve(
							reinterpret_cast<uintptr_t>(debrisPtr),
							reinterpret_cast<uintptr_t>(in.node),
							in.wx, in.walt, in.wz, body);
						if (ModelMotionInsideClip(sx, sy, in.target.clip, dm.motion, 64))
							safeMotion = dm.motion;
					}
					else
					{
						g_debrisHistory.Clear();
					}
					HardwareFrameBridge::Unit unit;
					if (ModelCapture::CaptureEffect(in.node, in.angles, unit, safeMotion, in.playerColor,
						dm.previousPose, dm.currentTick, dm.currentTickStart, dm.poseIdentity, true) &&
						HardwareFrameBridge::CaptureEffect(std::move(unit), in.target.pixels, in.target.pitch,
							in.target.clip, sx, sy, false))
					{
						return;
					}
				}
				catch (...)
				{
					// Fail closed to stock 0x4211D0.
				}
			}
		}
		if (g_drawDebrisPatch && g_drawDebrisPatch->Engine())
		{
			reinterpret_cast<DrawDebrisPieceFn>(g_drawDebrisPatch->Engine())(targetPtr, debrisPtr, pieceState);
		}
	}

	bool MemoryMatches(DWORD addr, const BYTE* expected, DWORD len)
	{
		__try
		{
			return std::memcmp(reinterpret_cast<const void*>(addr), expected, len) == 0;
		}
		__except (EXCEPTION_EXECUTE_HANDLER)
		{
			return false;
		}
	}
}

namespace FastProjectiles
{
	bool Install()
	{
		if (g_installed) return true;
		if (!MemoryMatches(kAddrDrawWeapons, kBytesDrawWeapons, sizeof(kBytesDrawWeapons)))
		{
			IDDrawSurface::OutptTxt("[FastProjectiles] refused: prologue mismatch at 0x49BE60; stock projectiles preserved");
			return false;
		}
		g_drawWeaponsPatch.reset(new FunctionPatch("[FastProjectiles]", kAddrDrawWeapons,
			kBytesDrawWeapons, sizeof(kBytesDrawWeapons)));
		if (!g_drawWeaponsPatch->Install(reinterpret_cast<const void*>(&DrawWeaponsHook),
			"installed GPU weapon projectile pass with VisualMotion interpolation at 0x49BE60", 8u))
		{
			g_drawWeaponsPatch.reset();
			IDDrawSurface::OutptTxt("[FastProjectiles] refused: patch failed at 0x49BE60; stock projectiles preserved");
			return false;
		}
		if (MemoryMatches(kAddrDrawDebrisPiece, kBytesDrawDebrisPiece, sizeof(kBytesDrawDebrisPiece)))
		{
			g_drawDebrisPatch.reset(new FunctionPatch("[FastProjectiles]", kAddrDrawDebrisPiece,
				kBytesDrawDebrisPiece, sizeof(kBytesDrawDebrisPiece)));
			if (!g_drawDebrisPatch->Install(reinterpret_cast<const void*>(&DrawDebrisPieceHook),
				"installed GPU flying debris pass with translation+tumble interpolation at 0x4211D0", 5u))
			{
				g_drawDebrisPatch.reset();
			}
		}
		g_installed = true;
		return true;
	}

	void Shutdown()
	{
		if (g_drawDebrisPatch)
		{
			g_drawDebrisPatch->Remove();
			g_drawDebrisPatch.reset();
		}
		if (g_drawWeaponsPatch)
		{
			g_drawWeaponsPatch->Remove();
			g_drawWeaponsPatch.reset();
		}
		g_installed = false;
		g_history.Clear();
		g_debrisHistory.Clear();
		g_blastDebrisHistory.Clear();
		g_commands.clear();
	}

	void ClearAll()
	{
		g_history.Clear();
		g_debrisHistory.Clear();
		g_blastDebrisHistory.Clear();
		g_commands.clear();
	}

	bool IsInstalled()
	{
		return g_installed;
	}

	void ResolveBlastDebris(uint64_t identity, const void* node,
		int32_t wx, int32_t walt, int32_t wz,
		const std::array<WORD, 3>& rawAngles,
		int32_t gameTime, int16_t camX, int16_t camZ,
		DebrisMotion& out)
	{
		if (!ModelOptions::Smooth())
		{
			g_blastDebrisHistory.Clear();
			out = {};
			return;
		}
		LARGE_INTEGER now, freq;
		QueryPerformanceCounter(&now);
		QueryPerformanceFrequency(&freq);
		g_blastDebrisHistory.BeginTick(gameTime, camX, camZ, now.QuadPart, freq.QuadPart);
		const std::array<uint16_t, 3> body = { rawAngles[2], rawAngles[1], rawAngles[0] };
		out = g_blastDebrisHistory.Resolve(identity, reinterpret_cast<uintptr_t>(node), wx, walt, wz, body);
	}
}

#endif // HARDWARE_RENDERER_ENABLE
