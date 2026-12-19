#pragma once

// Loading a game: saved, mission or skirmish.
//
// THE CRASH. Units made while a game loads run their Create there: a saved game's (0x487080) and the
// map's own (0x488310). Escalation's ARMFIELD (Obelisk) and CORFIELD (Monolith) compute
// (get MY_ID - 1) / (get MAX_ID / 10) in it. MAX_ID (get 70) is the recorder's: the shipped ones answer
// ActualUnitLimit * 10 while main+0x589 is set, otherwise MaxUnitNumberPerPlayer * 10 (the source here
// answers PlayerUnitsNumber_Skim * 10 in any game). The process init sets main+0x589 (0x491649), and only
// the first game to reach play clears it (0x49846C). ActualUnitLimit is the battle room's: the process init
// copies it from MaxUnitNumberPerPlayer before the ini is read into that (0x491308, 0x491653), so without
// a battle room it is 0. A save with either building, loaded as the first game since the program was
// started, divided by zero at 0x4B1510.
//
// THE LOST UNITS. A saved unit keeps its slot in the unit array, and 0x486026..0x486030 refuses a slot
// outside its owner's range, which the loader 0x487080 skips without a word. The ranges are cut from
// PlayerUnitsNumber_Skim (main+0x37EE6) when the level load 0x4917D0 allocates the array (0x4854A0),
// and for a skirmish that is the configured limit (0x4973CD). The save's own limit is its [Summary]
// maxunits, which is read only afterwards (0x432646), so a skirmish loaded under another UnitLimit than
// it was saved with lost units: 136 of 137 in a save made at 1000 and loaded at 500.
//
// WHAT THIS DOES. The level load's one call (0x497581, to 0x4917D0), before any unit is made, goes through
// a wrapper. For a skirmish save it first sets PlayerUnitsNumber_Skim and MaxUnitNumberPerPlayer to the
// save's maxunits. A campaign save is left alone: its ranges come from the map's own maxunits (0x436037),
// the same at every load, while its [Summary] holds the configured limit. So is a save that holds no units
// (BetweenMissions, 0x497B1A). Then, outside a network game, it gives ActualUnitLimit the value of
// PlayerUnitsNumber_Skim, the limit the unit array is about to be cut from (a skirmish's configured or saved
// one, a campaign's the map's), so MAX_ID is the array's last slot while the first game loads. Any other
// script that reads MAX_ID in Create gets that too, where it got 0. A network game is left as it is: its
// host's battle room writes ActualUnitLimit (0x449C42), and a player who joins keeps what was there, unless
// a lobby launch gave a limit (0x449D9B).
//
// NO SWITCH. Both act only in a game on one machine: the first leaves network games alone, and a saved game
// never is one (0x4924CD..0x4924D3 refuse any type but campaign and skirmish).
//
// SAFE ACROSS BUILDS AND MODS. The call is redirected only when the bytes around it are the stock ones;
// otherwise it is left alone and one line is logged. The shipped recorders do not touch it. The recorder's
// source here does when its Colors option is on (Colors.pas, a jmp at 0x497581 whose stub makes the call
// itself), and would replace this one.
//
// The shipped recorders only hand the configured limit to the engine's clamp and size nothing from it, so a
// larger unit array is safe for them; that source sizes one array from it (UnitsCustomFields,
// ExtensionsMem.pas), which a rebuild would have to change.
namespace SavedGameLoad
{
	void Install();
	void Shutdown();
}
