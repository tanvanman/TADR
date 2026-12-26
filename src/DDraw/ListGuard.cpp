#include "config.h"

#if LIST_GUARD_ENABLE

#include "ListGuard.h"

#include <cstdio>
#include <cstring>

#include "ListFile.h"
#include "SitePatches.h"
#include "iddrawsurface.h"
#include "tafunctions.h"
#include "tamem.h"

namespace
{
	// What is replaced, and its caller, which makes the path and passes it.
	const StockRange kRelied[] = {
		{ 0x0044B140u, 0x0E2u, 0x81EAE71Eu, "the load of a list of unit limits" },
		{ 0x0044B456u, 0x033u, 0x108D3373u, "the path of a list of unit limits" },
	};

	// The restriction screen's rows, one a unit; 0x44B1DB..0x44B1FE.
	UnitLimitRow* const* const kRows = reinterpret_cast<UnitLimitRow* const*>(0x005129B4u);
	const size_t kPath = 0x100;              // TA's main block +0x38C6B, up to +0x38D6B

	SitePatches g_patches;

	void Tell(const char* path, const char* what)
	{
		IDDrawSurface::OutptFmtTxt("[ListGuard] the list of unit limits %.200s %s", path, what);
	}

	// For 0x44B140; 0x44B484 is its one caller.
	void __stdcall LoadList(const char* path)
	{
		FILE* file = nullptr;
		if (fopen_s(&file, path, "rb") != 0 || !file)
		{
			Tell(path, "cannot be opened: nothing is changed");
			return;
		}

		// The units' definitions, as 0x44B1AA..0x44B1BE reads them. A list names a unit by its CRC_FBI (written at 0x44B2AF).
		const TAdynmemStruct* const main = *TAmainStruct_PtrPtr;
		const int units = static_cast<int>(main->UNITINFOCount);
		const UnitDefStruct* const unit = main->UnitDef;
		UnitLimitRow* const rows = *kRows;
		std::unordered_map<std::uint32_t, int> rowOfKey;
		if (unit && rows)
			rowOfKey = ListFile::RowsOfKeys(units,
				[unit](int index) { return static_cast<std::uint32_t>(unit[index].CRC_FBI); },
				[rows](int row) { return static_cast<std::int32_t>(rows[row].UnitIndex); });

		const ListFile::Fault fault = ListFile::Read(
			[file](void* out, size_t bytes) { return std::fread(out, 1, bytes, file); },
			[rows, &rowOfKey](const ListFile::Entry& entry)
			{
				const auto found = rowOfKey.find(entry.key);
				if (found != rowOfKey.end() && found->second >= 0)
					rows[found->second].Limit = entry.limit;
			});
		std::fclose(file);
		if (fault == ListFile::kNoCount)
			Tell(path, "is damaged: it has no count, and nothing is changed");
		else if (fault == ListFile::kShort)
			Tell(path, "is damaged: it is shorter than its count, and only its whole entries are taken");
	}

	// For the engine's sprintf at 0x44B46F, "%s\%s" of the lists' folder and the name chosen. One that does not
	// fit is no path, and no list is opened.
	int __cdecl ListPath(char* out, const char* format, const char* folder, const char* name)
	{
		const int made = PrintInto<kPath>(out, format, folder, name);
		if (made < 0)
			out[0] = '\0';
		return made;
	}
}

namespace ListGuard
{
	void Install()
	{
		if (!g_patches.Ready("[ListGuard]", kRelied, "a damaged list of unit limits"))
			return;
		g_patches.Jump(0x0044B140u, &LoadList);
		g_patches.Call(0x0044B46Fu, &ListPath);
		if (!g_patches.Placed("[ListGuard]"))
			return;
		IDDrawSurface::OutptFmtTxt("[ListGuard] installed: a list of unit limits is read no further than its file (0x44B140, 0x44B46F)");
	}

	void Shutdown() { g_patches.Remove(); }
}

#endif
