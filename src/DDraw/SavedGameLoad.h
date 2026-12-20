#pragma once

// A saved skirmish loads under the unit limit it was saved with.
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
// save's maxunits; any other load only passes through. A campaign save is left alone: its ranges come from
// the map's own maxunits (0x436037), the same at every load, while its [Summary] holds the configured
// limit. So is a save that holds no units (BetweenMissions, 0x497B1A).
//
// NO SWITCH. It acts only while a saved skirmish is restored, and a saved game never is a network game
// (0x4924CD..0x4924D3 refuse any type but campaign and skirmish). A save loaded under the limit it was
// made with loads as before.
//
// SAFE ACROSS BUILDS AND MODS. The call is redirected only when the bytes around it are the stock ones;
// otherwise it is left alone and one line is logged. The shipped recorders do not touch it. The recorder's
// source here does when its Colors option is on (Colors.pas, a jmp at 0x497581 whose stub makes the call
// itself), and would replace this one; Shutdown() then leaves that jmp alone.
//
// The shipped recorders only hand the configured limit to the engine's clamp and size nothing from it, so a
// larger unit array is safe for them; that source sizes one array from it (UnitsCustomFields,
// ExtensionsMem.pas), which a rebuild would have to change.
namespace SavedGameLoad
{
	void Install();
	void Shutdown();
}
