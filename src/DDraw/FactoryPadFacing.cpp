#include "FactoryPadFacing.h"

#include <windows.h>

#include <cstring>
#include <memory>

#include "FunctionPatch.h"
#include "hook/hook.h"
#include "iddrawsurface.h"
#include "tamem.h"

namespace
{
	const DWORD kAttachUnitAttachedAddr = 0x0048ACA7u;

	// 0048ACA7: mov [esi+0x110], edx (attach-only branch of AttachUnit_Apply @0x0048AB70, after the
	// child is linked to the carrier at 0x48AC70..0x48AC82 and its hidden bit set at 0x48AC88..0x48ACA5)
	const BYTE kExpectedAttachBytes[6] = {
		0x89, 0x96, 0x10, 0x01, 0x00, 0x00
	};

	// 0x43E180(out, carrier, piece), stdcall, ret 0xC: writes the carrier's turn plus the piece's
	// into out's six bytes and returns out.
	const DWORD kCarrierPieceTurnAddr = 0x0043E180u;
	typedef Volume_Word* (__stdcall* CarrierPieceTurnFn)(Volume_Word* out, UnitStruct* carrier, int piece);

	const StockRange kRelied[] = {
		{ kCarrierPieceTurnAddr, 0x60u, 0xE0AE8F82u, "the turn of a carrier's piece" },
	};

	std::unique_ptr<InlineSingleHook> g_attachHook;
	bool g_installed = false;

	int __stdcall AttachUnitAttachedProc(PInlineX86StackBuffer buf)
	{
		// At 0x0048ACA7: Esi = UnitStruct* child, Edi = UnitStruct* carrier, both alive and linked;
		// the child's piece byte is already stored (0x48AC68).
		UnitStruct* child = reinterpret_cast<UnitStruct*>(buf->Esi);
		UnitStruct* carrier = reinterpret_cast<UnitStruct*>(buf->Edi);
		if (child->Nanoframe == 0.0f || (carrier->UnitSelected & UnitStructure_State) == 0)
			return 0;

		// 0x43E180 reads the piece's record unbounded; -1 is the hidden piece.
		const int piece = child->CarrierPiece;
		if (!carrier->Object3do || piece < 0 || piece >= carrier->Object3do->NumParts)
			return 0;

		reinterpret_cast<CarrierPieceTurnFn>(kCarrierPieceTurnAddr)(&child->Turn, carrier, piece);
		return 0;
	}
}

namespace FactoryPadFacing
{
	void Install()
	{
		if (g_installed)
			return;

		const StockRange* const changed = FirstNotStock(kRelied, _countof(kRelied));
		if (changed || std::memcmp(reinterpret_cast<const void*>(kAttachUnitAttachedAddr),
			kExpectedAttachBytes, sizeof(kExpectedAttachBytes)) != 0)
		{
			IDDrawSurface::OutptFmtTxt("[FactoryPadFacing] disabled: %s is not the stock code",
				changed ? changed->what : "the attach at 0x0048ACA7");
			return;
		}

		g_attachHook.reset(new InlineSingleHook(
			kAttachUnitAttachedAddr,
			static_cast<int>(sizeof(kExpectedAttachBytes)),
			INLINE_5BYTESLAGGERJMP,
			AttachUnitAttachedProc));
		g_installed = true;
	}

	void Shutdown()
	{
		if (!g_installed)
			return;

		g_attachHook.reset();
		g_installed = false;
	}
}
