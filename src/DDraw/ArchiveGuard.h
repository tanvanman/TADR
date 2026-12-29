#pragma once

// The game's archives (HPI, UFO, CCX, GP3), opened when it starts, each with a directory the engine turns
// into pointers in place and follows without a test, and files in pieces it unpacks into 0x10000 bytes
// without one either. A damaged or malicious archive makes it write past that block, or read and write
// outside the directory.
//
// - The directory is checked once, when the archive is opened (HpiFile::Directory). What cannot be used is
//   left out of it, so that everything that looks files up or searches for them finds a sound one: such a
//   file is missing, or is the one of the next archive that has it. An archive whose root is not whole is
//   not opened, like a file that is no archive.
// - A packed file's table of pieces is checked when the file is opened: one that cannot be right makes the
//   file a missing one.
// - A piece that does not unpack makes the read fail (-1), and the whole buffer 0 for the callers that do
//   not look. The engine wrote past the block, or named the file in a box and ended the game.
// - A file too large for the memory there is, as an entry can say it is, counts as missing where it is read
//   whole (0x4BBE50). The engine ended the game.
//
// Not covered: saved games and the banks of units (units\*.OVR), which are packed the same way, are unpacked by the
// engine's own code still (0x4B384F, 0x4B432A), without a test.

namespace ArchiveGuard
{
	void Install();
	void Shutdown();
}
