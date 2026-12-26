#pragma once

#include <Windows.h>

// Closed-form emitter-driven particle engine replacing TA's per-tick CPU particle simulation
// (all 13 emitters at 0x471FD0..0x472C50, teardown 0x471DE0, tick 0x471EB0, draw 0x471F90).
//
// All 6 TA particle families (NanoSpray, Wake/Bubbles, Flare, Fire, Smoke2, Smoke1) are stored
// in compact per-layer POD arrays and evaluated lazily in closed form ONLY for viewport-visible
// particles at draw time, using an exact per-tick wind/rise prefix-sum ring buffer.
//
// Cosmetic-only: never reads or advances TA's simulation RNG or CRT rand(), so multiplayer
// lockstep sync is unaffected. Fail-closed: verifies all 14 retail prologues before patching.
namespace FastParticles
{
	// Verifies retail fingerprints atomically and installs the emitter + teardown hooks.
	// Call after ModelRenderer::Install() and before TeamColorNanolathe::Install().
	void Install();

	// Restores all patched bytes and clears internal buffers.
	void Shutdown();

	// True when all emitter/teardown hooks are active.
	bool IsInstalled();

	// Advances the wind/rise prefix-sum ring, ticks any sustained multi-tick spawners,
	// and compacts expired entries. Called once per simulation tick from ParticleWalk.
	void Tick();

	// Clears all live particle pools (called on level teardown 0x471DE0 and GameTime resets).
	void ClearAll();

	// Draws all offloaded particles in the requested layer (0..9) from 0x471F90's stack frame
	// (args[1] = Screen* target, args[2] = short layer). Returns true when handled.
	bool DrawLayer(const DWORD* args);
}
