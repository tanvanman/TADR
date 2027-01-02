#include "ModelGuard.h"

#include <climits>
#include <cstring>

#include "EngineFiles.h"
#include "ModelFile.h"
#include "SitePatches.h"
#include "TellOnce.h"
#include "iddrawsurface.h"
#include "Gaf.h"
#include "tafunctions.h"

namespace
{
	// What is replaced, what the limits of ModelFile.h are read from, and what is called with them.
	// Other modules hook some of these, and the ranges go round them: ShadingFix the shaded draw, at 0x45A2EC;
	// ModelRenderer (0x459830, 0x459C70, 0x4586A0, 0x45A790, 0x46BAE0, 0x4C0310, 0x4C7580, 0x4B9D70) and
	// FastProjectiles (0x4211D0) the first instructions of others, which are therefore compared from what follows them.
	const StockRange kRelied[] = {
		{ 0x004CB560u, 0x024u, 0x95C655A2u, "the load of a model" },
		{ 0x004CB4C0u, 0x09Cu, 0x44CA0F9Cu, "the model's offsets made pointers" },
		{ 0x004CB370u, 0x145u, 0x1C5DBCF1u, "the sort of a model's faces" },
		{ 0x004CB590u, 0x05Fu, 0x51A1DA20u, "the turn of a model" },
		{ 0x0042A140u, 0x17Au, 0x698AF575u, "the match of a model's textures" },
		{ 0x004D83B0u, 0x00Eu, 0x9F394F46u, "the allocator" },
		{ 0x004D8E50u, 0x010u, 0x788F1600u, "the handler of missing memory" },
		{ 0x004584D0u, 0x1CEu, 0x7DAA489Au, "the draw of a piece" },
		{ 0x00458FA0u, 0x1C7u, 0xD4690E28u, "the draw of a frame being built" },
		{ 0x00459835u, 0x435u, 0xAABA2DBAu, "the plain draw of a unit" },
		{ 0x00459C75u, 0x677u, 0xFAA5E2BEu, "the shaded draw of a unit" },
		{ 0x0045A2F9u, 0x176u, 0x98D28F9Du, "the shaded draw of a unit" },
		{ 0x0045A610u, 0x17Bu, 0xAF9912CCu, "the draw of a shadow" },
		{ 0x0046BAE5u, 0x177u, 0xB618FE79u, "the draw of a weapon's model" },
		{ 0x004211D5u, 0x1D0u, 0xA38C61C5u, "the draw of debris" },
		{ 0x004C0318u, 0x3BCu, 0x4D621EEEu, "the fill of a polygon on the screen" },
		{ 0x004C0820u, 0x265u, 0xD9DED07Bu, "the outline of a polygon" },
		{ 0x004C0C70u, 0x390u, 0x916013EBu, "the shaded fill of a polygon" },
		{ 0x004C1000u, 0x317u, 0x0FB1A9C4u, "the fill of a polygon" },
		{ 0x004C7585u, 0x49Au, 0x9C493033u, "the draw of a texture on the screen" },
		{ 0x004C8760u, 0x446u, 0x8F9239C7u, "the draw of a texture" },
		{ 0x004C8BB0u, 0x4F2u, 0xC9A4F894u, "the shaded draw of a texture" },
		{ 0x004586A7u, 0x104u, 0x53018BE8u, "the picture of a unit" },
		{ 0x004581E0u, 0x121u, 0x48B62D7Cu, "the size of a unit's picture" },
		{ 0x0045A797u, 0x12Cu, 0xCFE98B29u, "the picture of a shadow" },
		{ 0x0045A510u, 0x0FEu, 0xDDDC0E60u, "the size of a shadow" },
		{ 0x004B9D77u, 0x0E3u, 0xE2150757u, "the cut of a unit out of its shadow" },
		{ 0x004B90A0u, 0x104u, 0x146C8733u, "the join of two pictures" },
		{ 0x0043E3E4u, 0x01Au, 0x6D91D1ABu, "the middle of the piece a unit is aimed at by" },
		{ 0x00491908u, 0x05Au, 0xE91CF669u, "the room for the points of a weapon's model" },
	};

	SitePatches g_patches;

	typedef void (__stdcall *RelocateFn)(BYTE* file, BYTE* node);
	const RelocateFn EngineRelocate = reinterpret_cast<RelocateFn>(0x004CB4C0u);

	// For 0x4CB560. Null for a missing file, at which its callers end the game.
	BYTE* __stdcall LoadModel(const char* path)
	{
		ModelFile::Bytes bytes;
		if (!ReadWhole(path, bytes, 1))           // Mend() adds a byte or more
			return nullptr;

		ModelFile::Result result;
		const auto mended = [&]
		{
			result = ModelFile::Mend(bytes);
			return static_cast<BYTE*>(AllocOrNull(path, static_cast<DWORD>(bytes.size())));
		};
		BYTE* block = nullptr;
		try { block = mended(); }
		catch (const std::exception&) {}         // as in ReadWhole
		if (!block)                              // too large for the memory there is: as an empty file
		{
			bytes = ModelFile::Bytes();
			block = mended();
			if (!block)
				return nullptr;
		}
		if (result.Mended())
		{
			static TellOnce told;
			if (told.First(path))
			{
				if (result.unusable)
					IDDrawSurface::OutptFmtTxt("[ModelGuard] %.200s is too short to be a model, or too large to hold: nothing is drawn for it", path);
				else
					IDDrawSurface::OutptFmtTxt("[ModelGuard] %.200s is damaged: %u links, %u vertices and %u faces dropped, %u other values mended",
						path, result.pieces, result.vertices, result.faces, result.others + result.harmless);
			}
		}
		std::memcpy(block, bytes.data(), bytes.size());
		EngineRelocate(block, block);
		return block;
	}

	// The engine's routines that fill a polygon, each with a table on its stack of the rows it takes:
	// 2048 in those for one colour, 800 in those for a texture. They clip it to a picture, or to the
	// rectangle of a surface; a null surface is the screen.
	bool FitsRows(const GAFFrame* picture, const int* points, int stride, int count, int rows)
	{
		return ModelFile::Rows(points + 1, stride, count, 0, picture->Height - 1) <= rows;
	}
	bool FitsRows(const OFFSCREEN* surface, const int* points, int stride, int count, int rows)
	{
		return ModelFile::Rows(points + 1, stride, count, surface ? surface->ScreenRect.top : 0,
			surface ? surface->ScreenRect.bottom : SHRT_MAX) <= rows;
	}

	template <DWORD kAt, typename Target, int kStride>
	void __stdcall Fill(const Target* to, const int* points, int count, int colour)
	{
		if (FitsRows(to, points, kStride, count, 2048))
			reinterpret_cast<void (__stdcall*)(const Target*, const int*, int, int)>(kAt)(to, points, count, colour);
	}
	template <DWORD kAt, typename Target, int kStride>
	void __stdcall Texture(const Target* to, const void* texture, const int* points, const void* corners)
	{
		if (FitsRows(to, points, kStride, 4, 800))
			reinterpret_cast<void (__stdcall*)(const Target*, const void*, const int*, const void*)>(kAt)(to, texture, points, corners);
	}
	typedef void (__stdcall *FillFn)(const GAFFrame*, const int*, int, int);
	typedef void (__stdcall *FillScreenFn)(const OFFSCREEN*, const int*, int, int);
	typedef void (__stdcall *TextureFn)(const GAFFrame*, const void*, const int*, const void*);
	typedef void (__stdcall *TextureScreenFn)(const OFFSCREEN*, const void*, const int*, const void*);
	const FillFn kFill = &Fill<0x004C1000u, GAFFrame, 3>;
	const FillFn kFillShaded = &Fill<0x004C0C70u, GAFFrame, 4>;
	const FillScreenFn kFillScreen = &Fill<0x004C0310u, OFFSCREEN, 2>;
	const TextureFn kTexture = &Texture<0x004C8760u, GAFFrame, 3>;
	const TextureFn kTextureShaded = &Texture<0x004C8BB0u, GAFFrame, 4>;
	const TextureScreenFn kTextureScreen = &Texture<0x004C7580u, OFFSCREEN, 2>;

	// For the outline, 0x459128, whose routine does not clip.
	void __stdcall Outline(const GAFFrame* to, const int* points, int count, int colour)
	{
		for (int i = 0; i < count; ++i)
			if (points[i * 3] < 0 || points[i * 3] >= to->Width || points[i * 3 + 1] < 0 || points[i * 3 + 1] >= to->Height)
				return;
		Fill<0x004C0820u, GAFFrame, 3>(to, points, count, colour);
	}

	// Units are put together in one picture, the scratch: two planes, one after the other, of as many
	// pixels as LimitCrack has made it (600 x 600 in the stock game).
	uint64_t Pixels(const CompositeBitmap* picture) { return picture->depth - picture->color; }

	// A frame keeps these in 16 bits, the last two with a sign. None can be negative (0x4581E0, 0x45A510).
	bool FitsFrame(int width, int height, int left, int top)
	{
		return width <= SHRT_MAX && height <= SHRT_MAX && left <= SHRT_MAX && top <= SHRT_MAX;
	}

	// For 0x4586C9, the size of a unit's own picture, which is copied to the scratch, or first drawn there
	// at twice the size for a structure with anti-aliasing on (0x459859, 0x459C94). One that does not
	// fit is given a size that the cache has no room for: the unit is then drawn piece by piece.
	typedef void (__stdcall *BoundsFn)(int* width, int* height, int* left, int* top, Object3doStruct* model, const void* at);
	void __fastcall UnitSize(ModelDrawContext* context, void*, int* width, int* height, int* left, int* top, Object3doStruct* model, const void* at)
	{
		reinterpret_cast<BoundsFn>(0x004581E0u)(width, height, left, top, model, at);
		const bool twice = ((*TAmainStruct_PtrPtr)->GameOptionMask & 2) && (model->ThisUnit->UnitSelected & UnitStructure_State);
		if (static_cast<uint64_t>(*width) * *height * (twice ? 4 : 1) > Pixels(context->scratch) || !FitsFrame(*width, *height, *left, *top))
			*width = *height = SHRT_MAX;
	}

	// For 0x45A7B4, the size of a shadow. It is drawn in the scratch, then packed into the second plane: a
	// row takes two bytes a pixel and two more at worst (0x4B9E60), and the cache must have room for the
	// whole. One that does not fit is cut to a pixel.
	typedef void (__stdcall *ShadowBoundsFn)(int* width, int* height, int* left, int* top, Object3doStruct* model);
	void __fastcall ShadowSize(ModelDrawContext* context, void*, int* width, int* height, int* left, int* top, Object3doStruct* model)
	{
		reinterpret_cast<ShadowBoundsFn>(0x0045A510u)(width, height, left, top, model);
		const uint64_t packed = 2 * static_cast<uint64_t>(*width + 1) * *height;
		if (packed <= Pixels(context->scratch) && packed + 0x20 <= context->CacheSize &&
			FitsFrame(*width, *height, *left, *top))
			return;
		*width = *height = 1;
		*left = *top = 0;
	}

	// What a unit carries is joined to it in the scratch by 0x4B90A0, called for that only (0x4596D8). The scratch
	// was sized for both, but not past its end (TABugFix's clamp at 0x458B87), and the join does not clip.
	// `left` and `top`, where it starts, are not negative (0x4B90D5, 0x4B90DD).
	BOOL __stdcall JoinFits(const GAFFrame* from, const GAFFrame* scratch, int left, int top)
	{
		return (static_cast<int64_t>(top) + from->Height - 1) * scratch->Width + left + from->Width
			<= static_cast<int64_t>(Pixels(reinterpret_cast<const CompositeBitmap*>(scratch)));
	}

	// For 0x4B90E3, in the join, past those two tests: `from` in ebp, the scratch in edx, left in ebx, top in eax.
	const DWORD kJoin = 0x004B90EBu, kNotJoined = 0x004B919Au;
	__declspec(naked) void JoinStub()
	{
		__asm
		{
			pushad
			push  eax
			push  ebx
			push  edx
			push  ebp
			call  JoinFits
			test  eax, eax
			popad
			jz    past
			mov   ecx, [ebp + 10h]
			cmp   word ptr [ebp + 2], 0                // for the jump at 0x4B90FA
			jmp   dword ptr [kJoin]
		past:
			jmp   dword ptr [kNotJoined]
		}
	}

	// For 0x43E3F4, the middle of a piece, by the number the unit's script gives. One that the model does not
	// have gives the unit's own place, as it does where the engine tests it (0x43DEF0).
	typedef void (__stdcall *MiddleFn)(UnitStruct* unit, int* out, int piece);
	void __stdcall Middle(UnitStruct* unit, int* out, int piece)
	{
		if (piece >= 0 && piece < unit->Object3do->NumParts)
			reinterpret_cast<MiddleFn>(0x0043E0B0u)(unit, out, piece);
		else
			std::memcpy(out, &unit->XPos__, 3 * sizeof(int));
	}
}

// The engine turns a file's offsets into pointers in place (ModelFile.h), so the loaded pieces are
// the file's objects, and the offsets this guard checks are Model3DONode's.
static_assert(ModelFile::kOffName == offsetof(Model3DONode, pNameStr) && ModelFile::kOffSibling == offsetof(Model3DONode, pSibling)
	&& ModelFile::kOffChild == offsetof(Model3DONode, pChild), "the loaded model's pieces are its file's, made in place");

namespace ModelGuard
{
	void Install()
	{
		if (!g_patches.Ready("[ModelGuard]", kRelied, "a damaged model"))
			return;
		g_patches.Jump(0x004CB560u, &LoadModel);
		g_patches.Call(0x00459128u, &Outline);
		g_patches.Call(0x00459BB1u, kFill);
		g_patches.Call(0x0045A750u, kFill);
		g_patches.Call(0x0045A3BAu, kFillShaded);
		g_patches.Call(0x00459B96u, kTexture);
		g_patches.Call(0x0045A39Cu, kTextureShaded);
		for (const DWORD at : { 0x00421380u, 0x00458678u, 0x0046BC3Au })
			g_patches.Call(at, kFillScreen);
		for (const DWORD at : { 0x0042136Cu, 0x00458664u, 0x0046BC1Eu })
			g_patches.Call(at, kTextureScreen);
		g_patches.Call(0x004586C9u, &UnitSize);
		g_patches.Call(0x0045A7B4u, &ShadowSize);
		// The cut of a structure's picture out of its shadow goes on for ever, past the scratch, for fewer columns than
		// none, as a model with nothing to draw has, or one whose shadow ShadowSize cut: je becomes jle.
		const BYTE jle = 0x7E;
		g_patches.Write(0x004B9E28u, &jle, sizeof(jle));
		g_patches.Jump(0x004B90E3u, &JoinStub);
		g_patches.Call(0x0043E3F4u, &Middle);
		// A weapon's model is turned in blocks with room for 200 points, and 20 in a face: here for as many as
		// the other draws have.
		const auto room = [](DWORD operand, DWORD bytes) { g_patches.Write(operand, reinterpret_cast<const BYTE*>(&bytes), sizeof(bytes)); };
		room(0x00491909u, ModelFile::kMaxVertices * 12);
		room(0x00491921u, ModelFile::kMaxVertices * 8);
		room(0x0049193Fu, ModelFile::kMaxPoints * 8);
		if (!g_patches.Placed("[ModelGuard]"))
			return;
		IDDrawSurface::OutptFmtTxt("[ModelGuard] installed: a damaged model is mended, and drawn in the room there is "
			"(0x4CB560, 0x42136C, 0x421380, 0x43E3F4, 0x458664, 0x458678, 0x4586C9, 0x459128, 0x459B96, 0x459BB1, "
			"0x45A39C, 0x45A3BA, 0x45A750, 0x45A7B4, 0x46BC1E, 0x46BC3A, 0x4B90E3, 0x4B9E28, 0x491909, 0x491921, 0x49193F)");
	}

	void Shutdown() { g_patches.Remove(); }
}
