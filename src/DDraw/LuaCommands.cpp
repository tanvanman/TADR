#include "config.h"
#include "LuaCommands.h"

#if LUA_ENABLE

#include <memory>

#include "oddraw.h"
#include "StockCode.h"
#include "iddrawsurface.h"
#include "tamem.h"
#include "tafunctions.h"
#include "HudSettings.h"
#include "LuaUnits.h"

namespace
{
	InternalCommandTableEntryStruct COMMANDS[] = {
		{ "hud", HudSettings::Command, InternalCommandRunLevel::CMD_LEVEL_NORMAL },
		{ "units", LuaUnits::Command, InternalCommandRunLevel::CMD_LEVEL_NORMAL },
		{ NULL, NULL, InternalCommandRunLevel::CMD_LEVEL_NULL } };
	int __stdcall AddCommands(PInlineX86StackBuffer)
	{
		InitInternalCommand(COMMANDS);
		return 0;
	}
	std::unique_ptr<InlineSingleHook> s_hook;
}

// The registration routine's last table site, 0x4195DD (push 4; push 0x417890), which AutoTeam also
// hooks: this goes first (ddraw.cpp), and AutoTeam's hook then moves this one's jmp. On other bytes
// (another hook first, another exe) the commands are not added; Ctrl+F3 still opens the HUD's panel.
void LuaCommands::Install()
{
	static const BYTE stock[] = { 0x6A, 0x04, 0x68, 0x90, 0x78, 0x41, 0x00 };
	if (memcmp((const void*)0x4195DD, stock, sizeof stock))
	{
		IDDrawSurface::OutptFmtTxt("[LuaCommands] +hud and +units not added: the bytes at 0x4195DD differ");
		return;
	}
	if (!StockCode::Observe(s_hook, 0x4195DD, 5, AddCommands))
	{
		s_hook.reset();
		IDDrawSurface::OutptFmtTxt("[LuaCommands] +hud and +units not added: the write at 0x4195DD did not take");
	}
}

#endif
