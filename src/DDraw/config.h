#pragma once

//
// Exactly one config must be selected
//
#if (defined(TDRAW_CONFIG_PROTA) + \
     defined(TDRAW_CONFIG_ESCALATION) + \
     defined(TDRAW_CONFIG_OTA) + \
     defined(TDRAW_CONFIG_TAZERO) + \
     defined(TDRAW_CONFIG_BTA) + \
     defined(TDRAW_CONFIG_MAYHEM) + \
     defined(TDRAW_CONFIG_TWILIGHT)) != 1
#pragma message ( __FILE__ " - Warning: Exactly one TDRAW_CONFIG_* configurations must be #define'd. defaulting to TDRAW_CONFIG_PROTA" )
#define TDRAW_CONFIG_PROTA
// Implicit-default builds (no explicit config selected) get the profiler
// on; release builds with PROTA/ESC/OTA leave it off.
#define TDRAW_PROFILING 1
// Developer-build fallback: opt in to dumps too large for production.
#define TDRAW_DUMP_MAP_ON_ERROR 1
// Dev-only: auto-dump the live UnitDef table (UnitInfoID -> build costs) once
// per process when a game/replay loads, so unit costs can be recovered offline.
// Implicit-default (local) builds only; any explicit TDRAW_CONFIG_* (CI) -> off.
#define TDRAW_DUMP_UNITS_ON_LOAD 1
#endif

#if defined(TDRAW_CONFIG_PROTA)
#include "config_prota.h"
#elif defined(TDRAW_CONFIG_ESCALATION)
#include "config_escalation.h"
#elif defined(TDRAW_CONFIG_OTA)
#include "config_ota.h"
#elif defined(TDRAW_CONFIG_TAZERO)
#include "config_tazero.h"
#elif defined(TDRAW_CONFIG_BTA)
#include "config_bta.h"
#elif defined(TDRAW_CONFIG_MAYHEM)
#include "config_mayhem.h"
#elif defined(TDRAW_CONFIG_TWILIGHT)
#include "config_twilight.h"
#endif

#ifndef FACTORY_PREQUEUE_ENABLE
#error "Each mod config must define FACTORY_PREQUEUE_ENABLE"
#elif FACTORY_PREQUEUE_ENABLE != 0 && FACTORY_PREQUEUE_ENABLE != 1
#error "FACTORY_PREQUEUE_ENABLE must be 0 or 1"
#endif

// Each mod explicitly opts in or out of automated extractor upgrades.
#ifndef MEX_UPGRADE_ENABLE
#error "Each mod config must define MEX_UPGRADE_ENABLE"
#elif MEX_UPGRADE_ENABLE != 0 && MEX_UPGRADE_ENABLE != 1
#error "MEX_UPGRADE_ENABLE must be 0 or 1"
#endif
#if MEX_UPGRADE_ENABLE && !TA_HOOK_ENABLE
#error "MEX_UPGRADE_ENABLE requires TA_HOOK_ENABLE"
#endif

// Keep looping menu audio in TA's tracked sound slots. Override per config if needed.
#ifndef MENU_HUM_TRACKED_LOOPING
#define MENU_HUM_TRACKED_LOOPING 1
#endif

// Every mod explicitly selects this simulation rule at build time.
#ifndef ALLIED_PROJECTILE_COLLISION_ENABLE
#error "config_*.h must define ALLIED_PROJECTILE_COLLISION_ENABLE"
#endif
#if ALLIED_PROJECTILE_COLLISION_ENABLE != 0 && ALLIED_PROJECTILE_COLLISION_ENABLE != 1
#error "ALLIED_PROJECTILE_COLLISION_ENABLE must be 0 or 1"
#endif

#ifndef AI_COMMANDER_KEEPS_ORDERS_ENABLE
#error "config_*.h must define AI_COMMANDER_KEEPS_ORDERS_ENABLE"
#endif
#if AI_COMMANDER_KEEPS_ORDERS_ENABLE != 0 && AI_COMMANDER_KEEPS_ORDERS_ENABLE != 1
#error "AI_COMMANDER_KEEPS_ORDERS_ENABLE must be 0 or 1"
#endif

// Fix UnitIdFreeList recycling to use UnitStruct::cOwnerID (+0xFF) instead of
// OwnerIndex (+0xFC), with inRing duplicate tracking and 16-bit index handling.
#ifndef UNIT_ID_RECYCLE_OWNER_FIX
#error "config_*.h must define UNIT_ID_RECYCLE_OWNER_FIX"
#endif
#if UNIT_ID_RECYCLE_OWNER_FIX != 0 && UNIT_ID_RECYCLE_OWNER_FIX != 1
#error "UNIT_ID_RECYCLE_OWNER_FIX must be 0 or 1"
#endif

// Factory Repeat Queue and Pause Production controls; see FactoryControl.h.
#ifndef FACTORY_CONTROL_ENABLE
#error "config_*.h must define FACTORY_CONTROL_ENABLE"
#endif
#if FACTORY_CONTROL_ENABLE != 0 && FACTORY_CONTROL_ENABLE != 1
#error "FACTORY_CONTROL_ENABLE must be 0 or 1"
#endif

// ProCast-inspired economy panels. Mods explicitly opt in in config_*.h.
// Opted-in builds offer a local Classic/New choice and replay totals settings.
#ifndef MODERN_ALLY_RESOURCE_UI_ENABLE
#define MODERN_ALLY_RESOURCE_UI_ENABLE 0
#endif

//
// Weather report rows.  WEATHER_REPORT is the master switch for the whole
// top-of-screen overlay (wind / tidal / game time); these two select which of
// the environment rows are drawn within it.  Mods whose economy has no wind or
// tidal generators (e.g. TA:Zero) turn them off and keep just the game clock.
// Defaulted here so a config_*.h that predates them keeps the old behaviour.
//
#ifndef WEATHER_REPORT_WIND
#define WEATHER_REPORT_WIND WEATHER_REPORT
#endif
#ifndef WEATHER_REPORT_TIDAL
#define WEATHER_REPORT_TIDAL WEATHER_REPORT
#endif

//
// Megamap nuke icon: a projectile is drawn with the nuke picture when its
// weapon is cruise + targetable (+ stockpile when this is 1), or when it is an
// interceptor.  TA:Zero's nukes are not stockpile weapons, so it sets this to 0
// (tanvanman/TADR#31).  Display-only.  Defaulted so a config_*.h that predates
// it keeps the old behaviour.
//
#ifndef MEGAMAP_NUKE_REQUIRES_STOCKPILE
#define MEGAMAP_NUKE_REQUIRES_STOCKPILE 1
#endif

//
// Extended weapon IDs (>= 256) — experimental, OFF by default for now.
//
// When enabled this installs two cooperating patches:
//   * WeaponIdOverflow  — heap-backed overflow weapon slots above TA's
//                         hard-coded Weapons[256] array (lets TDF authors
//                         define ID >= 256 without corrupting adjacent memory).
//   * WeaponFiredExt    — a CHAT_05-hijack network packet that transmits
//                         fire events for those overflow weapon IDs (TA's
//                         native WEAPON_FIRED_0D packet only carries a byte ID).
//
// Both modules ship compiled in but are not installed unless this flag is 1.
// Enable by defining TDRAW_EXTENDED_WEAPON_IDS=1 in a config_*.h or on the
// compiler command line.
//
#ifndef TDRAW_EXTENDED_WEAPON_IDS
#define TDRAW_EXTENDED_WEAPON_IDS 0
#endif

//
// AirCorpseFall: make the wreck of an aircraft killed over land fall to the
// ground instead of hanging at the altitude it died. Changes vanilla behaviour
// for every unit that dies airborne, so it is opt-in per config.
//
#ifndef AIR_CORPSE_FALL_ENABLE
#define AIR_CORPSE_FALL_ENABLE 0
#endif

//
// PlayerMute: the local, display-only `.mute` / `.unmute` typed command --
// see PlayerMute.h. Splices Net_PushChatHudMessage @0x00463CA0 and
// Chat_FormatAndSend @0x00463E50; touches no simulation state and needs no
// version gate in principle (a runtime ini key would do), but every other
// splice this codebase installs unconditionally on every config is either
// engine-version-signature-checked (ChatPosition) or itself opt-in
// (AlliedBuildQueueSync, AirCorpseFall) -- PlayerMute was neither. Gated the
// same way as those: every config_*.h defines this explicitly.
//
#ifndef PLAYER_MUTE_ENABLE
#define PLAYER_MUTE_ENABLE 0
#endif

//
// LagSwitchGuard: freeze the local simulation while every remote peer is
// silent, so a lag switch cannot buy the cheater invulnerable manoeuvring
// time.  Defaulted on so a config_*.h that predates the flag keeps the
// behaviour it shipped with; a mod that would rather ride out packet loss
// than stall sets it to 0.
//
#ifndef LAG_SWITCH_GUARD_ENABLE
#define LAG_SWITCH_GUARD_ENABLE 1
#endif

//
// AlliedBuildQueue: show allies' queued (not yet started) build placements --
// on the game screen while SHIFT is held with an allied builder under the
// cursor/camera, and on the megamap -- and share requested placements with
// mutual allies over CHAT_05-hijack version 2 (msgId 0x60). TA does not keep
// remote peers' complete future placement queues locally. Purely additive
// display: it changes no simulation state, and a client built without it
// neither sends nor parses the packet. Demand leases, acknowledged deltas and
// a wall-time budget bound traffic. This remains a choice per mod profile.
// Defaulted OFF so a config_*.h predating the flag does not pick it up
// silently.  When 0, AlliedBuildQueueSync.cpp compiles to nothing, no hook or
// packet handler is installed, neither overlay is drawn, and the "Show ally
// queues" dialog checkbox is not created.
//
#ifndef ALLIED_BUILD_QUEUE_ENABLE
#define ALLIED_BUILD_QUEUE_ENABLE 0
#endif

// Developer measurements only; no runtime/INI setting or production file I/O.
#ifndef TDRAW_ALLIED_BUILD_QUEUE_DIAGNOSTICS
#define TDRAW_ALLIED_BUILD_QUEUE_DIAGNOSTICS 0
#endif

//
// ArenaCapacityFix -- the unit-picture arena is sized from dwTotalPhys through a signed shift, so a PC with 2 GB or more
// of RAM gets the smallest arena (1920x1080: 5.14 MB instead of 25.7 MB) and thrashes on big models. 13-byte splice at
// 0x42D41E, specific to Escalation's TotalA.exe (the original bytes are verified first). Every config_*.h must define it
// explicitly as 0 or 1 (CONTRIBUTING.md: no fallback here).
//
#ifndef ARENA_CAPACITY_FIX_ENABLE
#error "ARENA_CAPACITY_FIX_ENABLE must be defined as 0 or 1 in the selected config_*.h"
#endif

//
// Faster simulation in big battles. One switch for all of them:
//   * TargetCandidates.h -- the enemies-in-range search (0x40AD80), the same
//     targets in the same order; inside the weapon scan (0x4089A0) it passes
//     over the units out of range from columns of their positions;
//   * ParticleWalk.h -- the particle layers' tick (0x471EB0) in one pass, the
//     same particles;
//   * ExactFpu.h -- the piece rotation (0x4B7173) from a table of this CPU's own
//     cosines and sines, and the C runtime's _hypot (0x4FB440) with one
//     control-word switch each way, each result the engine's bit for bit.
// All give the engine's results exactly, so none of these desyncs a peer without them.
// The pathfinder has a switch of its own, FAST_PATHFINDER_ENABLE. Every config_*.h must
// define it explicitly as 0 or 1 (CONTRIBUTING.md: no fallback here).
//
#ifndef FAST_SIMULATION_ENABLE
#error "config_*.h must define FAST_SIMULATION_ENABLE"
#endif
#if FAST_SIMULATION_ENABLE != 0 && FAST_SIMULATION_ENABLE != 1
#error "FAST_SIMULATION_ENABLE must be 0 or 1"
#endif

//
// FAST_PATHFINDER_ENABLE -- Pathfinder.h: the ground units' pathfinder. Each path is the engine's own search but for
// its crowd costs (below); searches are scheduled without the engine's budget and made on helper threads, so units are
// searched sooner than the engine would. A tick's paths are searched at the base weight while up to 64 units want one,
// and at 1.25 times it above: a higher weight makes a search cheaper and its path worse, and from 1.5 times paths weave
// or make detours on ground nothing is booked on (PathWeight.h). The turns of a path that go round nothing are then
// taken out. Crowd costs (PathCrowd.h): a path costs more where the player's other units are already going, most of all
// against them, so a crowd spreads out; no unit is moved, held or pushed by it. A search's weight rises with what the
// crowd charges on its straight line, to 2.5 times the base at most, which makes up for the charges the engine's
// estimate leaves out. All this changes when a unit is searched, at which weight and what path it gets, so it changes
// unit paths; each machine searches only for its own players' units and sends their moves, so it does not desync a peer
// without it. Independent of FAST_SIMULATION_ENABLE.
// Every config_*.h must define it explicitly as 0 or 1 (CONTRIBUTING.md: no fallback here).
//
#ifndef FAST_PATHFINDER_ENABLE
#error "config_*.h must define FAST_PATHFINDER_ENABLE"
#endif
#if FAST_PATHFINDER_ENABLE != 0 && FAST_PATHFINDER_ENABLE != 1
#error "FAST_PATHFINDER_ENABLE must be 0 or 1"
#endif

//
// CobInterpreter.h -- every unit's COB scripts on TADR's own interpreter, a unit
// whose scripts all sleep not visited until one wakes. The engine's results, but
// where the engine's interpreter reads or writes memory its thread does not own,
// calls through a word a script wrote, or ends the game:
//   - a script whose stack passes 32 words, to at most 128 and 32 wherever it
//     waits, keeps the words past 32 in its unit's own memory, where the engine
//     writes them over the unit's next script threads;
//   - a divide by zero gives 1000, where the engine faults;
//   - a script file whose code, tables or names lie outside the file, over its
//     header or misaligned, whose relocated tables share a word, or that counts
//     past this interpreter's limits on statics and pieces, is not loaded and its
//     unit type cannot be made (the game's chat says which); so is one the heap
//     has no memory to load;
//   - a piece past the model reads as 0, is written nowhere and arrives at once;
//   - a unit id past the unit array (GET's UNIT_XZ, UNIT_Y, UNIT_HEIGHT, ATTACH,
//     DROP) is given as 0, "no unit"; an emit, an explode or an ATTACH at a piece
//     the model lacks is not made, but an ATTACH at -1 and an explode with
//     BITMAPONLY on a unit with a model are (the explode's piece the engine
//     bounds itself; -1 reads the model allocation's header);
//   - a thread that would reach memory outside its unit's own blocks, call through
//     a word a script wrote, or start a script into its own record after it was
//     freed, stops (CobVm.h, EXACT).
// Any other script past 32 words, or one that names a local past its 32, still
// writes over the next script thread, as the engine does. Where a script reaches
// one of those cases, a game with a player on a build without this interpreter
// can desync: every player needs the same build. A mod whose ini sets the recorder's
// IncScriptSlotsLimit runs its scripts on the engine's interpreter even where this is
// 1: that rewrites the code this replaces (CobInterpreter.h). Every config_*.h must
// define it explicitly as 0 or 1 (CONTRIBUTING.md: no fallback here).
#ifndef COB_INTERPRETER_ENABLE
#error "config_*.h must define COB_INTERPRETER_ENABLE"
#endif
#if COB_INTERPRETER_ENABLE != 0 && COB_INTERPRETER_ENABLE != 1
#error "COB_INTERPRETER_ENABLE must be 0 or 1"
#endif

//
// EXTRA_WEAPONS_ENABLE -- up to sixteen weapons a unit: Weapon4= to Weapon16= and
// wN_badTargetCategory= in a unit's FBI (ExtraWeapons.h, docs/extra-weapons.md). It changes what
// units can do, so every player needs the same build with the same value: a game with it and a
// game without disagree on the checksum of each type that names a fourth weapon, and the engine
// then leaves those types out of the game on every machine. It also gives every unit's script more
// threads than the engine's eight: ten, and two for each weapon past the third (CobInterpreter.h, MORE
// THREADS), so a stock unit whose script runs out of eight does more with it. It needs
// COB_INTERPRETER_ENABLE and FAST_SIMULATION_ENABLE. For a unit with more than three
// weapons its own C runs the aim loop (0x49E1A0) in place of the engine's, so every unit
// keeps three where another DLL has patched that loop, the lob solver, the interceptor search's call
// or the slot setup's calls. The recorders' sources have plugins that would (ExtraWeapons.cpp,
// g_watched); the recorder DLLs TADR ships hold none of them. Every config_*.h must define it
// explicitly as 0 or 1 (CONTRIBUTING.md: no fallback here).
#ifndef EXTRA_WEAPONS_ENABLE
#error "config_*.h must define EXTRA_WEAPONS_ENABLE"
#endif
#if EXTRA_WEAPONS_ENABLE != 0 && EXTRA_WEAPONS_ENABLE != 1
#error "EXTRA_WEAPONS_ENABLE must be 0 or 1"
#endif
// TargetCandidates.cpp stands at the weapon scan's calls and hands the scanned units on.
#if EXTRA_WEAPONS_ENABLE && !FAST_SIMULATION_ENABLE
#error "EXTRA_WEAPONS_ENABLE requires FAST_SIMULATION_ENABLE"
#endif
// The interpreter gives a unit the script threads its extra weapons need (CobInterpreter.h, MORE THREADS).
#if EXTRA_WEAPONS_ENABLE && !COB_INTERPRETER_ENABLE
#error "EXTRA_WEAPONS_ENABLE requires COB_INTERPRETER_ENABLE"
#endif

//
// BuildWeaponSlotGuard -- fixes the stockpile ("Nanolathing") build-percent
// divide-by-zero crash. Real cause (corrected 2026-09-14, PR #26 review): a
// unit-identity divergence can make a legitimately-issued order reference a weapon
// slot that is locally unarmed, resolving to WeaponsTypedefArray[0] -- TA's permanent
// "no weapon" sentinel, whose reload divisor is 0 by construction. Both
// Unit_GetLinkedBuildWeaponPercent and MissionTick_BuildWeapon divide by that field
// unchecked; also bounds-checks the adjacent unchecked weapon-slot index in the same
// two functions. See BuildWeaponSlotGuard.h for the full derivation.
//
// Gated to Escalation only -- this project has verified these addresses against
// Escalation's TotalA.exe alone. PR #26's review found the same six hook/bail-out
// signatures byte-identical on all seven shipped TotalA.exe builds (stock TA engine
// code, not Escalation-specific), but this project has not re-run that verification
// itself, so this stays a staged rollout rather than an assumption either way. Every
// config_*.h defines this explicitly; this fallback is only for a future one that
// forgets to.
//
#ifndef BUILD_WEAPON_SLOT_GUARD_ENABLE
#define BUILD_WEAPON_SLOT_GUARD_ENABLE 0
#endif

//
// ReceiveWeaponFired: take the projectile-kind branch from the firing unit's own weapon slot
// rather than from the weapon id in the packet.
//
// TA picks the branch at 0x0049D42A from WeaponsTypedefArray[pkt[0x19]], but all three
// UNITS_FireProjectile_* callees build from -- and Ballistic divides by the weaponvelocity of --
// shooter->UnitWeapons[pkt[0x23]].p_Weapon, with nothing checking the two agree. When a client's
// copy of the shooter has the wrong unit type its slot can be the all-zero "no weapon" entry
// while the packet names a ballistic weapon: divide by zero, on a well-formed packet, killing
// only that client. Reading from p_Weapon is what TA's own local firing path does at 0x0049D742,
// so this is a no-op unless the client is already diverged. (The meteor test at the top of
// ReceiveWeaponFired still uses the packet weapon, correctly -- it has no unit at all.)
//
// Compile-time only per the standing rule: a fleet split over which projectile gets created is
// exactly the divergence that rule exists to prevent. 0 still installs the hook, but it only
// records the TRACE_CAT_WPNX breadcrumb.
//
#ifndef WEAPONFIRE_DISPATCH_FROM_SLOT
#define WEAPONFIRE_DISPATCH_FROM_SLOT 1
#endif

//
// Unit-identity audit: every ~900 ticks, walk each player's block of the unit array, compare the
// walked live count against that player's nNumUnits, and broadcast the owner's own count+digest
// on CHAT_05 hijack msgId 0x31 (ChatHijackId::UnitIdentityDigest) so every client can check its
// copy of that block against the authority. TA has never had an "am I in sync?" signal.
//
// Diagnostic only -- no simulation state. One block walk and one 65-byte packet per player per
// ~30 s. A disagreement must survive three consecutive audits before it is reported: the two
// clients sample different instants and TA is not lockstep. A client built without this neither
// sends nor parses the packet, and an old client ignores the unregistered msgId.
//
// The MORF/GHST/WPNX breadcrumbs in UnitIdentity.cpp are NOT gated by this -- always on.
//
#ifndef UNIT_IDENTITY_AUDIT_ENABLE
#define UNIT_IDENTITY_AUDIT_ENABLE 1
#endif

//
// 0x2C dirty-entry bailout. OBSERVE-ONLY until the 2CBD breadcrumbs explain what produces the bad
// entries. Prod bundles show 18 fatals inside Receive_UnitStatAndMove_2C (13 at 0048BA07 on a null
// move-class, 5 at 0048B9AD on a wild unit pointer), and the wild pointers are ~1000x further from
// the unit array than a 16-bit slotDelta can reach -- so this is not simply an unvalidated index,
// and a guard that skipped the entry would hide the fault while leaving it active. 1 bails to
// 0x0048BA28, the engine's own end-of-list fall-through.
//
#ifndef TDRAW_2C_ENTRY_BAILOUT
#define TDRAW_2C_ENTRY_BAILOUT 0
#endif

//
// Sound instance limiting: drop a local playback whose sound object already started inside this
// window, in milliseconds. 0 disables.
//
// TA plays a 3D sound per projectile event and every play reaches DirectSound, which does registry
// lookups per buffer play -- sampling put ~26% of the main thread in DSOUND, ~20% of it in
// RegOpenKeyExA. Hooks DSoundP_PlayBuffer @0x004CF582, the single choke point for 2D, 3D and
// remote players' sounds (Packet_Dispatcher @0045563F feeds wire sounds into PlaySound_3D_ID_P13),
// so one hook covers every origin. Audio only: no simulation state, no wire effect.
//
// A companion SOUND_BROADCAST_LIMIT_MS was removed 2026-09-09 -- it read "sent=0 dropped=0" in
// every log, because every caller passes priority 0 and TA never broadcasts sounds here. Do not
// re-add it without first confirming a caller that passes a non-zero priority.
//
#ifndef SOUND_INSTANCE_LIMIT_MS
#define SOUND_INSTANCE_LIMIT_MS 50
#endif

//
// Repair-rate fix heal multipliers -- see config_escalation.h for the tunable
// values and RepairRateFix.cpp for how they're applied. Every config_*.h must
// define both explicitly (same convention as REPAIR_RATE_FIX_ENABLE itself,
// SS9), so there is no #ifndef fallback here on purpose: a config that forgets
// one gets a hard compiler error at the #ifndef check below, not a silent 1.
//
#ifndef REPAIR_RATE_FIX_REPAIR_MULTIPLIER
#error "config_*.h must define REPAIR_RATE_FIX_REPAIR_MULTIPLIER explicitly (1 if REPAIR_RATE_FIX_ENABLE is 0)"
#endif
#ifndef REPAIR_RATE_FIX_SELFHEAL_MULTIPLIER
#error "config_*.h must define REPAIR_RATE_FIX_SELFHEAL_MULTIPLIER explicitly (1 if REPAIR_RATE_FIX_ENABLE is 0)"
#endif

// Rule: both multipliers are meaningless -- and forbidden -- unless the fix
// itself is installed. They scale RepairRateFix's accumulator formula, which
// only exists when REPAIR_RATE_FIX_ENABLE is 1 (ddraw.cpp guards Install()
// with it). A config that sets a multiplier != 1 while the fix is off would
// silently do nothing at runtime -- fail the build instead, loudly, so that
// mistake can't ship unnoticed.
#if !REPAIR_RATE_FIX_ENABLE && \
    (REPAIR_RATE_FIX_REPAIR_MULTIPLIER != 1 || REPAIR_RATE_FIX_SELFHEAL_MULTIPLIER != 1)
#error "REPAIR_RATE_FIX_REPAIR_MULTIPLIER / SELFHEAL_MULTIPLIER require REPAIR_RATE_FIX_ENABLE 1 -- they scale RepairRateFix's accumulator, which is not installed in this config."
#endif

//
// Self-heal energy and SelfHealRate -- see config_escalation.h. Both defined
// explicitly in every config_*.h, no fallback.
//
#ifndef SELFHEAL_FREE_ENERGY
#error "config_*.h must define SELFHEAL_FREE_ENERGY explicitly (0 or 1)"
#endif
#ifndef SELFHEAL_RATE_ENABLE
#error "config_*.h must define SELFHEAL_RATE_ENABLE explicitly (0 or 1)"
#endif
// The energy cost is removed inside RepairRateFix's hook: without it the flag
// would do nothing.
#if SELFHEAL_FREE_ENERGY && !REPAIR_RATE_FIX_ENABLE
#error "SELFHEAL_FREE_ENERGY requires REPAIR_RATE_FIX_ENABLE 1"
#endif
// SelfHealRate reproduces RepairRateFix's HealTime formula (exact accumulator,
// SELFHEAL multiplier) with no energy cost for units without the key.
#if SELFHEAL_RATE_ENABLE && !(REPAIR_RATE_FIX_ENABLE && SELFHEAL_FREE_ENERGY)
#error "SELFHEAL_RATE_ENABLE requires REPAIR_RATE_FIX_ENABLE 1 and SELFHEAL_FREE_ENERGY 1"
#endif
#ifndef SELFHEAL_RATE_FBI_KEY
#error "config_*.h must define SELFHEAL_RATE_FBI_KEY explicitly (the FBI key SelfHealRate reads, e.g. \"HealTime\")"
#endif

//
// GroundToAirGuard: lets a ground CanGuard unit be given an explicit Guard order on a
// flying ally (e.g. a ground constructor guarding/assisting an air constructor's
// build) -- vanilla only allows this when the GUARDIAN flies. Reachable only through
// the explicit Guard command; the Move-click-becomes-Guard convenience is patched to
// keep refusing this one pairing. See GroundToAirGuard.h for the full derivation.
//
// Class B: two of the six sites change simulation behaviour (which orders can be
// constructed and what the sim does with one), so every client in a game must run the
// same build. Gated to Escalation only -- this project has verified these addresses
// against Escalation's TotalA.exe alone. Every config_*.h defines this explicitly;
// this fallback is only for a future one that forgets to.
//
//
// VtolRepairBeamFix: stop an air constructor emitting the nanolathe beam while its
// repair is not actually being paid for. MissionTick_VTOL_RepairUnit is the only
// repair tick in the engine that ignores Unit_ApplyRepairHealProgress's return value
// before spawning the beam; its own ground counterpart and both other repair ticks
// test it and skip. One InlineSingleHook, redirecting to vanilla's own shared tail.
//
// Class B (uniform simulation change): the skipped region runs a COB script function
// (UnitScript_QueryNanoPiece), so every client in a game must run the same build.
// Compile-time only, no runtime switch. Addresses verified against Escalation's
// TotalA.exe; see VtolRepairBeamFix.h for the full derivation.
//
#ifndef VTOL_REPAIR_BEAM_FIX_ENABLE
#define VTOL_REPAIR_BEAM_FIX_ENABLE 0
#endif

#ifndef GROUND_TO_AIR_GUARD_ENABLE
#define GROUND_TO_AIR_GUARD_ENABLE 0
#endif

//
// SharePercent: accept a `%` suffix on +setsharemetal / +setshareenergy
// (e.g. `+setshareenergy 50%`) so the share threshold tracks a percentage of
// max storage instead of a fixed absolute that never adjusts as storage
// grows. A plain integer keeps vanilla behaviour unchanged. Local per-client
// state only -- cannot desync. Defaulted OFF; when 0, SharePercent.cpp
// compiles to nothing.
//
#ifndef SHARE_PERCENT_ENABLE
#define SHARE_PERCENT_ENABLE 0
#endif

//
// PatrolReclaimThreshold: +setreclaimmetal / +setreclaimenergy <0-100>[%] set, per player, the
// storage level below which a patrolling constructor reclaims features (vanilla: 20%). Local
// decision state, nothing replicated -- not a Class B patch. Escalation only: the addresses are
// specific to that TotalA.exe and the module refuses to install unless every byte matches.
// See PatrolReclaimThreshold.h.
//
#ifndef PATROL_RECLAIM_THRESHOLD_ENABLE
#define PATROL_RECLAIM_THRESHOLD_ENABLE 0
#endif

//
// PatrolReclaimThreshold air gate: a vanilla air constructor on patrol has no "stock is high, do not
// reclaim" check (a ground one does). 1 applies the ground rule to air constructors. THIS CHANGES
// DEFAULT AIR-CONSTRUCTOR BEHAVIOUR for every player of the config, including units whose patrol
// mode is Reclaim Only (the Hold Pos default), which vanilla never gated. Thresholds reset every
// game; 100% for both resources restores the old behaviour (except while both stocks are exactly
// full) and limits assisting to full energy. 0 leaves air patrol vanilla apart from honouring
// typed thresholds. Requires PATROL_RECLAIM_THRESHOLD_ENABLE.
//
#ifndef PATROL_RECLAIM_AIR_GATE_ENABLE
#define PATROL_RECLAIM_AIR_GATE_ENABLE 0
#endif
#if PATROL_RECLAIM_AIR_GATE_ENABLE && !PATROL_RECLAIM_THRESHOLD_ENABLE
#error "PATROL_RECLAIM_AIR_GATE_ENABLE requires PATROL_RECLAIM_THRESHOLD_ENABLE 1 -- the gate reads the per-player thresholds that module owns."
#endif

//
// ReclaimAssist (ReclaimAssist.h): a balance change, so every config_*.h chooses it explicitly.
//
#ifndef RECLAIM_ASSIST_ENABLE
#error "config_*.h must define RECLAIM_ASSIST_ENABLE"
#endif
#if RECLAIM_ASSIST_ENABLE != 0 && RECLAIM_ASSIST_ENABLE != 1
#error "RECLAIM_ASSIST_ENABLE must be 0 or 1"
#endif

//
// ShareSplit: the auto-share (the 2-second resource pulse of Share_AutoAllyResourcesAndMap) divides the surplus among
// every eligible ally with free storage -- mutual allies that are less full than the sender -- in equal shares capped at
// each ally's free storage, instead of sending all of it to the last qualifying slot. Local decision state: the amount
// travels in the packet, so it is not a Class B patch and interoperates with unpatched clients.
// Gated to Escalation as a staged rollout, not because the addresses differ: every relied-on byte was verified against
// Escalation's TotalA.exe and is byte-identical in Cavedog v3.1; other shipped builds have not been checked. The module
// refuses to install unless every byte matches. See ShareSplit.h.
//
#ifndef SHARE_SPLIT_ENABLE
#define SHARE_SPLIT_ENABLE 0
#endif

//
// GiveCommands: +givemetal / +giveenergy <player> <amount> and a fixed +give (allies only, capped at the giver's stock and
// the receiver's free storage, with a chat line for every result). Local command, same transfer and packet as vanilla.
// Gated and byte-verified like ShareSplit (staged rollout). See GiveCommands.h.
//
#ifndef GIVE_COMMANDS_ENABLE
#define GIVE_COMMANDS_ENABLE 0
#endif

//
// GiveCommands receive guard: the engine applies the amount of a received 0x16 resource packet without validating it. Two hooks
// on the packet switch drop a packet whose amount is not positive and finite, as if it had not arrived. Protects the receiving
// client only.
// Gated and byte-verified like ShareSplit (staged rollout). Requires GIVE_COMMANDS_ENABLE (the code lives in GiveCommands.cpp).
// See GiveCommands.h.
//
#ifndef GIVE_RECEIVE_GUARD_ENABLE
#define GIVE_RECEIVE_GUARD_ENABLE 0
#endif
#if GIVE_RECEIVE_GUARD_ENABLE && !GIVE_COMMANDS_ENABLE
#error "GIVE_RECEIVE_GUARD_ENABLE requires GIVE_COMMANDS_ENABLE 1 -- the guard is part of the GiveCommands module."
#endif

//
// HealthBarColors: the unit health bar in five colours (20 % steps) instead of thirds. Visual and
// client-local, nothing replicated. Tested on Escalation only; the other mods were not tested, so the
// flag is 0 in their configs. The colour slots were chosen from Escalation's palettes. The address is not
// what limits it: the same 19 bytes are in the other TotalA.exe builds checked, and the module refuses to
// install unless they match. See HealthBarColors.h.
//
#ifndef HEALTH_BAR_COLORS_ENABLE
#define HEALTH_BAR_COLORS_ENABLE 0
#endif

// NanoframeNoLos: a unit under construction gives no sight until it completes. Changes who automatic
// targeting can see, so every mod chooses it explicitly. Where it is 1, a unit type whose FBI has
// NanoframeSight=1 is exempt and keeps its sight. See NanoframeNoLos.h.
#ifndef NANOFRAME_NO_LOS_ENABLE
#error "config_*.h must define NANOFRAME_NO_LOS_ENABLE"
#endif
#if NANOFRAME_NO_LOS_ENABLE != 0 && NANOFRAME_NO_LOS_ENABLE != 1
#error "NANOFRAME_NO_LOS_ENABLE must be 0 or 1"
#endif

//
// RepairHealthSync: display-only synchronization of remote construction, completion,
// and repair health displays without mutating remote unit simulation state. Opt-in per
// build configuration (no totala.ini switch). All 10 hook sites are verified byte-for-byte
// before installation and fail closed on mismatch. See RepairHealthSync.h.
//
#ifndef REPAIR_HEALTH_SYNC_ENABLE
#error "config_*.h must define REPAIR_HEALTH_SYNC_ENABLE"
#endif
#if REPAIR_HEALTH_SYNC_ENABLE != 0 && REPAIR_HEALTH_SYNC_ENABLE != 1
#error "REPAIR_HEALTH_SYNC_ENABLE must be 0 or 1"
#endif

// Alt-held building grid -- see CTAHook::CalculateGrid. It extends the TA hook's line
// tool, so it needs TA_HOOK_ENABLE.
#ifndef GRID_BUILDING_ENABLE
#error "config_*.h must define GRID_BUILDING_ENABLE"
#endif
#if GRID_BUILDING_ENABLE != 0 && GRID_BUILDING_ENABLE != 1
#error "GRID_BUILDING_ENABLE must be 0 or 1"
#endif
#if GRID_BUILDING_ENABLE && !TA_HOOK_ENABLE
#error "GRID_BUILDING_ENABLE requires TA_HOOK_ENABLE 1"
#endif

// VtolPickupContentionFix: abort competing VTOL_Pickup orders when another transport has already
// picked up the target and wake active pickup observers on AttachUnit. Changes simulation
// behaviour, so every mod chooses it explicitly. See VtolPickupContentionFix.h.
#ifndef VTOL_PICKUP_CONTENTION_FIX_ENABLE
#error "config_*.h must define VTOL_PICKUP_CONTENTION_FIX_ENABLE"
#endif
#if VTOL_PICKUP_CONTENTION_FIX_ENABLE != 0 && VTOL_PICKUP_CONTENTION_FIX_ENABLE != 1
#error "VTOL_PICKUP_CONTENTION_FIX_ENABLE must be 0 or 1"
#endif

// TransportQueueCapacity: evaluate projected occupancy along a transport's existing order queue
// when Shift-queuing Load commands (restoring Unload -> Load -> Unload cycles with accurate
// TransportCapacity=1), and enforce ground-transport capacity at execution time. See
// TransportQueueCapacity.h.
#ifndef TRANSPORT_QUEUE_CAPACITY_ENABLE
#error "config_*.h must define TRANSPORT_QUEUE_CAPACITY_ENABLE"
#endif
#if TRANSPORT_QUEUE_CAPACITY_ENABLE != 0 && TRANSPORT_QUEUE_CAPACITY_ENABLE != 1
#error "TRANSPORT_QUEUE_CAPACITY_ENABLE must be 0 or 1"
#endif

// LoadedVtolStopFix: prevent airborne air transports carrying cargo from queueing VTOL_LANDIFCAN
// when Stop (0x00401C20) is issued, matching VTOL_STANDBY (0x0040F7D0). Changes simulation
// behaviour, so every mod chooses it explicitly. See LoadedVtolStopFix.h.
#ifndef LOADED_VTOL_STOP_FIX_ENABLE
#error "config_*.h must define LOADED_VTOL_STOP_FIX_ENABLE"
#endif
#if LOADED_VTOL_STOP_FIX_ENABLE != 0 && LOADED_VTOL_STOP_FIX_ENABLE != 1
#error "LOADED_VTOL_STOP_FIX_ENABLE must be 0 or 1"
#endif

// TransportUnloadOrientationFix: zero inherited carrier pitch/roll (Turn.X / Turn.Z) when a
// transported unit is detached onto ground/surface in AttachUnit_Apply (0x0048ACAF), preventing
// Upright=1 / Floater=1 units from remaining permanently tipped over after unload. See
// TransportUnloadOrientationFix.h.
#ifndef TRANSPORT_UNLOAD_ORIENTATION_FIX_ENABLE
#error "config_*.h must define TRANSPORT_UNLOAD_ORIENTATION_FIX_ENABLE"
#endif
#if TRANSPORT_UNLOAD_ORIENTATION_FIX_ENABLE != 0 && TRANSPORT_UNLOAD_ORIENTATION_FIX_ENABLE != 1
#error "TRANSPORT_UNLOAD_ORIENTATION_FIX_ENABLE must be 0 or 1"
#endif

// Alt-drawn unit formations (DrawnMove.cpp), using the TA hook's input and overlay.
#ifndef DRAWN_MOVE_FORMATIONS_ENABLE
#error "config_*.h must define DRAWN_MOVE_FORMATIONS_ENABLE"
#endif
#if DRAWN_MOVE_FORMATIONS_ENABLE != 0 && DRAWN_MOVE_FORMATIONS_ENABLE != 1
#error "DRAWN_MOVE_FORMATIONS_ENABLE must be 0 or 1"
#endif
#if DRAWN_MOVE_FORMATIONS_ENABLE && !TA_HOOK_ENABLE
#error "DRAWN_MOVE_FORMATIONS_ENABLE requires TA_HOOK_ENABLE 1"
#endif

// MegamapDoubleClickOrderFix: on the megamap, the second press of a double-click (WM_LBUTTONDBLCLK)
// is handled as a press where a single press would be an order click, instead of DoubleClick()
// deselecting every unit and leaving the prepared order armed with nothing selected. Changes which
// orders a player's clicks give, so every mod chooses it explicitly. See MegamapControl.cpp.
#ifndef MEGAMAP_DOUBLECLICK_ORDER_FIX_ENABLE
#error "config_*.h must define MEGAMAP_DOUBLECLICK_ORDER_FIX_ENABLE"
#endif
#if MEGAMAP_DOUBLECLICK_ORDER_FIX_ENABLE != 0 && MEGAMAP_DOUBLECLICK_ORDER_FIX_ENABLE != 1
#error "MEGAMAP_DOUBLECLICK_ORDER_FIX_ENABLE must be 0 or 1"
#endif
#if MEGAMAP_DOUBLECLICK_ORDER_FIX_ENABLE && !USEMEGAMAP
#error "MEGAMAP_DOUBLECLICK_ORDER_FIX_ENABLE requires USEMEGAMAP 1"
#endif

// BallisticDivZeroGuard: stops the divide by zero at 0x49CF19 (UnitScript_FireWeaponBallistic) by
// moving a burnblow shot's pitch out of the band where MulCos is 0. Changes only shots that crash
// today. See BallisticDivZeroGuard.h.
#ifndef BALLISTIC_DIVZERO_GUARD_ENABLE
#error "config_*.h must define BALLISTIC_DIVZERO_GUARD_ENABLE"
#endif
#if BALLISTIC_DIVZERO_GUARD_ENABLE != 0 && BALLISTIC_DIVZERO_GUARD_ENABLE != 1
#error "BALLISTIC_DIVZERO_GUARD_ENABLE must be 0 or 1"
#endif

//
// TransportAnimations: replicates remote transport pickup/drop piece animations
// (including carried cargo following the animated attachment piece) and sends
// the cargo's authoritative release coordinates alongside the native 0x0A detach
// so unloaded cargo places immediately on observers. All hook sites and helper
// prologues are verified before installation and fail closed on mismatch.
// See TransportAnimations.h.
//
#ifndef TRANSPORT_ANIMATIONS_ENABLE
#error "config_*.h must define TRANSPORT_ANIMATIONS_ENABLE"
#endif
#if TRANSPORT_ANIMATIONS_ENABLE != 0 && TRANSPORT_ANIMATIONS_ENABLE != 1
#error "TRANSPORT_ANIMATIONS_ENABLE must be 0 or 1"
#endif

// MultiTransportOrders: coordinated per-click Load (nearest eligible unassigned transport) and
// Unload (chronological successful pickup order, preserved across selection changes) when
// multiple transports are selected. Client-local UI player assistance; every mod chooses it
// explicitly. See MultiTransportOrders.h.
#ifndef MULTI_TRANSPORT_ORDERS_ENABLE
#error "config_*.h must define MULTI_TRANSPORT_ORDERS_ENABLE"
#endif
#if MULTI_TRANSPORT_ORDERS_ENABLE != 0 && MULTI_TRANSPORT_ORDERS_ENABLE != 1
#error "MULTI_TRANSPORT_ORDERS_ENABLE must be 0 or 1"
#endif

// GuardStandingOrders: makes guard retaliation in Follow_Ground (0x004063F1) and VTOL_Follow
// (0x0040FD97) honour Hold Fire, Hold Position (shoot reachable attackers in range without moving),
// Maneuver (chase up to nManeuverLeashLength then resume guarding without a Move_Ground detour),
// and Roam (unleashed). See GuardStandingOrders.h.
#ifndef GUARD_STANDING_ORDERS_ENABLE
#error "config_*.h must define GUARD_STANDING_ORDERS_ENABLE"
#endif
#if GUARD_STANDING_ORDERS_ENABLE != 0 && GUARD_STANDING_ORDERS_ENABLE != 1
#error "GUARD_STANDING_ORDERS_ENABLE must be 0 or 1"
#endif

// CobStatics.h: a new unit's COB statics start at zero. Changes what a script that reads a static
// before writing it does.
#ifndef COB_STATICS_ZERO_ENABLE
#error "config_*.h must define COB_STATICS_ZERO_ENABLE"
#endif
#if COB_STATICS_ZERO_ENABLE != 0 && COB_STATICS_ZERO_ENABLE != 1
#error "COB_STATICS_ZERO_ENABLE must be 0 or 1"
#endif

// TntGuard.h: a map's TNT file is checked when it is read, by a level, by a menu showing its
// picture, or by a lobby working out its checksum. Only what would take the engine or TADR outside
// its own memory, or crash the load, is refused, mended or left out, and a map that loads plays the
// same game either way, so a lobby may mix builds (TntGuard.h says why, and what the one borderline
// case is).
#ifndef TNT_GUARD_ENABLE
#error "config_*.h must define TNT_GUARD_ENABLE"
#endif
#if TNT_GUARD_ENABLE != 0 && TNT_GUARD_ENABLE != 1
#error "TNT_GUARD_ENABLE must be 0 or 1"
#endif

// StaleAttackerGuard: clears dangling UnitStruct::Attacker_p (+0xF0) pointers on unit death and
// validates attacker liveness in Follow_Ground / VTOL_Follow so guarding units never chase an
// unrelated unit whose slot recycled a dead attacker's ID. See StaleAttackerGuard.h.
#ifndef STALE_ATTACKER_GUARD_ENABLE
#error "config_*.h must define STALE_ATTACKER_GUARD_ENABLE"
#endif
#if STALE_ATTACKER_GUARD_ENABLE != 0 && STALE_ATTACKER_GUARD_ENABLE != 1
#error "STALE_ATTACKER_GUARD_ENABLE must be 0 or 1"
#endif

// TdfGuard.h: TDF, FBI, OTA and GUI files are read by TADR's own parser. It gives the tree the engine's
// gives, checksums included, so a lobby may mix builds; only a value mended in a damaged file can differ,
// and the maxdamage of a few types that have no script and are never made.
#ifndef TDF_GUARD_ENABLE
#error "config_*.h must define TDF_GUARD_ENABLE"
#endif
#if TDF_GUARD_ENABLE != 0 && TDF_GUARD_ENABLE != 1
#error "TDF_GUARD_ENABLE must be 0 or 1"
#endif

// CommanderInitialSync.h: eliminates initial remote commander flashing, wrong spawn placement,
// and first-sync-cycle movement corruption in multiplayer games and replays. Buffers state-6-only
// packets that arrive during state-5 loading, initializes the starting remote commander complete
// in UNITS_CreateFromNetwork, replaces the legacy GhostComFix/GhostComFixAssist hooks with safe
// empty-slot seeding plus recorded tick-90 packet sanitisation, and sends one authoritative
// CHAT_05 (0x43) commander state snapshot at game start / post-Commander-Warp.
#ifndef COMMANDER_INITIAL_SYNC_ENABLE
#error "config_*.h must define COMMANDER_INITIAL_SYNC_ENABLE"
#endif
#if COMMANDER_INITIAL_SYNC_ENABLE != 0 && COMMANDER_INITIAL_SYNC_ENABLE != 1
#error "COMMANDER_INITIAL_SYNC_ENABLE must be 0 or 1"
#endif

// Embedded display backend (OwnedDisplay) and native Vulkan 3D hardware renderer (with OpenGL/CPU
// fallback), configured from the Ctrl+F2 Display tab. Display-only; changes no simulation state.
// Every config_*.h must define this explicitly as 0 or 1.
#ifndef HARDWARE_RENDERER_ENABLE
#error "config_*.h must define HARDWARE_RENDERER_ENABLE"
#endif
#if HARDWARE_RENDERER_ENABLE != 0 && HARDWARE_RENDERER_ENABLE != 1
#error "HARDWARE_RENDERER_ENABLE must be 0 or 1"
#endif

// Display-only Pass-A factory-exit depth fix (software CompositeBuffer + hardware Vulkan/OpenGL
// renderer): renders units exiting factories above the build pad/slipway regardless of direction
// while preserving tall factory geometry occlusion and exiting-unit shadows. See FactoryExitDepth.h.
// Every config_*.h must define this explicitly as 0 or 1.
#ifndef FACTORY_EXIT_DEPTH_ENABLE
#error "config_*.h must define FACTORY_EXIT_DEPTH_ENABLE"
#endif
#if FACTORY_EXIT_DEPTH_ENABLE != 0 && FACTORY_EXIT_DEPTH_ENABLE != 1
#error "FACTORY_EXIT_DEPTH_ENABLE must be 0 or 1"
#endif

// A player who quits does not kill units inside the other players' labs and transports; see LeaverCargoFix.h.
// Every config_*.h must define this explicitly as 0 or 1.
#ifndef LEAVER_CARGO_FIX_ENABLE
#error "config_*.h must define LEAVER_CARGO_FIX_ENABLE"
#endif
#if LEAVER_CARGO_FIX_ENABLE != 0 && LEAVER_CARGO_FIX_ENABLE != 1
#error "LEAVER_CARGO_FIX_ENABLE must be 0 or 1"
#endif

// In a network game the other players' units stand where their owners have them, and move evenly. Three parts:
// every moving unit of a big army is told in turn (UnitSyncTurns.h), with what its copies need for the same steps behind the
// engine's part of the message (UnitSyncTail.h), and the messages are taken in one a tick (UnitSyncPace.h). Sends more: up to
// 263 kB a second instead of 149 with ten armies of 1500 on the move. Older versions, recorders and recordings read the
// messages as before; on a poor connection their players see the units of those with it move less evenly.
// Every config_*.h must define this explicitly as 0 or 1.
#ifndef UNIT_SYNC_ENABLE
#error "config_*.h must define UNIT_SYNC_ENABLE"
#endif
#if UNIT_SYNC_ENABLE != 0 && UNIT_SYNC_ENABLE != 1
#error "UNIT_SYNC_ENABLE must be 0 or 1"
#endif
