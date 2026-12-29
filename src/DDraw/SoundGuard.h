#pragma once

// A damaged WAV file cannot hang the game, and a briefing's voice cannot write past the engine's room for
// its name.
//
// Every sound goes through the engine's load of a sound (0x4D02A0): those the sound table loads when a
// weapon or a unit names one, those played from a file (explode.wav, 0x47F290, 0x47FED6) and a briefing's
// voice and glamour sound, which it streams. For a WAV it walks the chunks to "fmt " and to "data", and a
// size that steps back or past the end of the file keeps it walking for ever, or for 4 GB in steps of 8
// bytes: the game hangs at its loading screen. The walk now only goes on, and inside the file
// (WavFile::Goes); every such walk is the engine's. A file whose "fmt " or "data" it cannot reach so is not
// played, as one the engine cannot read, and the game goes on without that sound. Each is logged once.
//
// The voice of a mission (its .ota's narration or glamoursound, in camps\briefs) is copied by name into
// 0x70 bytes (0x51FF60) with no test, and a mission can name 255 characters (0x4356C0). It is kept in room
// for those instead, so a long name plays; one longer still is not played, and logged.
//
// What else the engine does with a sound is DirectSound's to refuse: the format, and a size it cannot make
// a buffer of. A file the walk reaches is played as before.

namespace SoundGuard
{
	void Install();
	void Shutdown();
}
