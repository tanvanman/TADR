#pragma once

#define TDRAW_CONFIG_NAME "escalation"

// Automated extractor reclaim/build placement; selected per mod.
#define MEX_UPGRADE_ENABLE 1

// Alt turns the line tool's row into a filled building grid (tahook.cpp). Needs TA_HOOK_ENABLE 1.
#define GRID_BUILDING_ENABLE 1

// Alt-drawn unit formations (DrawnMove.cpp). Needs TA_HOOK_ENABLE 1.
#define DRAWN_MOVE_FORMATIONS_ENABLE 1

// Allied projectile collision is a mod build choice, never an INI preference.
#define ALLIED_PROJECTILE_COLLISION_ENABLE 0

//
// Snap radii
//
#define DEFAULT_MEX_SNAP_RADIUS 0
#define MAX_MEX_SNAP_RADIUS 0
#define DEFAULT_WRECK_SNAP_RADIUS 1
#define MAX_WRECK_SNAP_RADIUS 1

//
// Anti-share-abuse
//
// Structure shares are rate limited, and '.take' is refused when the target's
// commander has already been destroyed.  See ESCALATION_SHARE_GUARD_DESIGN.md.
#define SHARE_ABUSE_GUARD 1

//
// '.take' claim arbitration
//
// Per-target claims and a deterministic election replace dplayx's single global
// TakeStatus latch; '.take' gains an explicit target.  See TakeClaim.h.
#define TAKE_CLAIM_ENABLE 1

//
// Lag-switch mitigation
//
// Freezes the local simulation while every remote peer is silent, so a player
// pulling the plug on his own connection cannot manoeuvre while immune to
// incoming damage.  Purely local -- it only suppresses this client's own sim
// ticks, so it neither desyncs nor changes the wire protocol.  It does,
// however, stall the game on ordinary packet loss too.  See LagSwitchGuard.h.
#define LAG_SWITCH_GUARD_ENABLE 1

//
// Construction / AI behavior
//
#define FIXED_POSN_GUARDING_CONS_ENABLE 1
#define PATROLING_CONS_RECLAIM_OR_ASSIST_ENABLE 1
#define CONSTRUCTION_KICKOUT_ENABLE 1
// Host-only AI code, so no sync risk: turning it off is purely a balance choice.
#define AI_COMMANDER_KEEPS_ORDERS_ENABLE 1

//
// Balance
//
// See CLAUDE.md for the derivation. This is a global repair-rate nerf (removes a
// rounding-bug bonus that favored massed cheap repairers over fewer expensive
// ones), not a pure engine-bug fix, so it is scoped to this config only.
#define REPAIR_RATE_FIX_ENABLE 1

// HP delivered per tick is multiplied by one of these two factors -- which one
// applies is decided per call by RepairRateFix.cpp itself (return-address
// check against the one known passive-regen call site), NOT by anything in
// this file. Energy cost is computed independently and is NOT scaled by
// either -- per Wotan, the buff is meant to make healing cheaper in effective
// E/HP, not change the E drain itself.
//
// Deliberately separate knobs: a flat 3x lands very differently on the two
// mechanics. Repair ends up at 154-289% of pre-fix vanilla (a straightforward
// buff), but self-heal for most units is still far below pre-fix vanilla even
// at 3x -- RepairRateFix already cut it 1-2 orders of magnitude for units with
// huge BuildTime (median unit: 4.01% of vanilla regen retained at 1x -> 12.0%
// at 3x; corms: 0.28% -> 0.84%), while four fast-BuildTime units (corcom,
// armcom, cordecom, armdecom) OVERSHOOT vanilla at 3x. One knob can't serve
// both populations. Census: 59 of 547 units have HealTime > 0, re-verified
// 2026-08-18 from the shipping archives -- see ENGINE_NOTES.md SS25.7.1 and
// SS25.7.2 for the full per-unit table.
//
// Both require REPAIR_RATE_FIX_ENABLE 1 (config.h enforces this at compile
// time) and are Escalation-only, same rationale as the fix itself above.
// Agreed value for both is 3x for the initial playtest; flip either constant
// and rebuild to retune independently.
//
// With SELFHEAL_RATE_ENABLE 1 (below), REPAIR_RATE_FIX_SELFHEAL_MULTIPLIER no
// longer scales self-heal: the HealTime key is N HP per second as written. It
// applies only on the fallbacks: a SelfHealRate install that logs DISABLED
// (the engine's regen block then calls RepairRateFix as before), and units
// left on the HealTime formula (none in the tested Escalation data).
// REPAIR_RATE_FIX_REPAIR_MULTIPLIER (active repair) is not affected.
#define REPAIR_RATE_FIX_REPAIR_MULTIPLIER 3
#define REPAIR_RATE_FIX_SELFHEAL_MULTIPLIER 3

// Passive self-heal costs no energy and is not stopped by an energy stall.
// Vanilla charges max(1, ceil(BuildCostEnergy * t / BuildTime)) energy per
// regen firing (t = floor(HealTime * 16 / 15)), so raising HealTime to win back
// regen speed raised the drain with it. Active repair still pays. Requires
// REPAIR_RATE_FIX_ENABLE 1 (the cost is removed inside its hook).
#define SELFHEAL_FREE_ENERGY 1

// SelfHealRate.cpp takes over the passive-regen block (0x48AF37-0x48AF9A).
// FBI key `<SELFHEAL_RATE_FBI_KEY>=N;` = N HP per second as the player sees it,
// up to 3 decimals (12.5, 0.75): raw HP per second = N * DamageModifier, so two
// units with the same N regenerate the same effective HP whatever
// DamageModifier they use to fake their health. Applied every tick, free. A
// unit whose key is absent or <= 0 keeps the HealTime formula above
// (multiplier included), also free. Requires REPAIR_RATE_FIX_ENABLE 1 and
// SELFHEAL_FREE_ENERGY 1.
#define SELFHEAL_RATE_ENABLE 1
// Which FBI key holds N. "HealTime" (Escalation's choice) = HealTime itself is
// N for every unit: the engine reads HealTime nowhere else once the regen
// block is replaced, and the key matches case-insensitively like every FBI
// key. FBI data and this DLL must ship together: an older DLL (or a DISABLED
// install) reads the integer part with the old formula. Any other name = a new
// key, and units without it keep the HealTime formula.
// N uses the DamageModifier of the unit's UnitDef (the type's, or a recorder
// per-unit copy if a script granted one), not the live ARMORED state, so a
// unit that drops its armour (CORMS when stacked) does not heal faster. A
// script that writes the unit's HealTime (COB SET_UNITINFO) overrides N with
// that whole number of HP per second; 0 stops regen.
#define SELFHEAL_RATE_FBI_KEY "HealTime"

// Wrecks of aircraft killed over land fall to the ground instead of hanging at
// the altitude they died. Vanilla only seeds a fall velocity on the water path,
// so land wrecks are never simulated. Changes where reclaimable wreckage ends
// up, so it is scoped to this config.
#define AIR_CORPSE_FALL_ENABLE 1

// Feature reclaim assist: constructors of one player on the same feature (wreck, rock, tree) share one
// reclaim counter, each at the vanilla rate whatever its build power; one alone is exactly vanilla. A
// balance change, so off until the mod chooses it. See ReclaimAssist.h.
#define RECLAIM_ASSIST_ENABLE 0

// Arena size from unsigned RAM (ArenaCapacityFix.h). Escalation's TotalA.exe only; the splice verifies its bytes.
#define ARENA_CAPACITY_FIX_ENABLE 1

// Faster simulation in big battles; cannot desync a game. See config.h.
#define FAST_SIMULATION_ENABLE 1

// Paths searched at the base weight while up to 200 units want one in a tick, and at 4 times above; only this
// machine's own units' paths change. Needs FAST_SIMULATION_ENABLE. See config.h.
#define PATHFIND_QUIET_200_ENABLE 1

// Every unit's COB scripts on TADR's own interpreter: memory-safe; differs from the engine's only where
// it touches memory its thread does not own or ends the game, so every player needs the same build.
#define COB_INTERPRETER_ENABLE 1

// Build-placement ghost also skips pieces named *grav*, *fx*, *energy*, *gib* or *shock*
// (TA:Zero's effect pieces). Display-only, but may hide real body parts in other mods; see buildghost.cpp.
#define BUILDGHOST_EXTRA_EFFECT_PIECES_ENABLE 0

//
// BuildWeaponSlotGuard -- fixes the stockpile-weapon build-percent divide-by-zero
// crash (real cause, corrected 2026-09-14: unit-identity divergence resolving a
// weapon slot to WeaponsTypedefArray[0], TA's zero-divisor "no weapon" sentinel --
// see BuildWeaponSlotGuard.h), plus a bounds check on the adjacent unchecked
// weapon-slot index. See BuildWeaponSlotGuard.h for the full derivation and evidence.
//
// Gated to Escalation because this project has verified these addresses against
// Escalation's TotalA.exe alone -- not because the addresses are believed unique to
// it (PR #26's review found them byte-identical on all seven shipped TotalA.exe
// builds; this project has not re-run that check itself). config.h defaults this to
// 0 everywhere else. Active by default here: this is a fix, not a diagnostic -- both
// the reload-divisor clamp (Class A: only touches weapons that are already
// degenerate, bit-identical otherwise) and the weapon-slot bounds check (Class B, but
// the DLL ships with a new game version, so there is no mixed-client-version fleet to
// keep in lockstep) are meant to be on for every player, not staged behind further
// review.
#define BUILD_WEAPON_SLOT_GUARD_ENABLE 1

//
// Extended weapon IDs (>= 256)
//
// Installs WeaponIdOverflow (heap-backed weapon slots above TA's hard-coded
// Weapons[256]) plus WeaponFiredExt (the CHAT_05-hijack packet that carries
// fire events for those overflow IDs, which the native WEAPON_FIRED_0D byte ID
// cannot address).  See config.h for the full description.
#define TDRAW_EXTENDED_WEAPON_IDS 1

//
// Off-map aircraft
//
// Width, in map tiles (16 world units each), of the band outside the map where aircraft can
// still be seen, targeted and killed; stock TA cannot touch them at all.  0 disables the whole
// module, including the separate LOS-shear fix that this number does not bound.
// ~32 covers a whole attack-run overshoot; 1-3 covers only the immediate edge.
// Compile-time only, deliberately -- it decides who can shoot what, so a per-machine
// override would be a mixed-fleet vector.  See OFFMAP_AIRCRAFT.md.
#define OFFMAP_AIRCRAFT_TARGETABLE_MARGIN_TILES 32

//
// Environment / sim sync
//
#define WEATHER_REPORT 1
#define WEATHER_REPORT_WIND 1
#define WEATHER_REPORT_TIDAL 1
#define WIND_SPEED_SYNC 1
#define VISIBLE_MAP_DTS 1

//
// UI enhancements
//
#define TA_HOOK_ENABLE 1
#define USEMEGAMAP 1
#define MEGAMAP_FEATURES 1
#define USEWHITEBOARD 1

//
// Allied build-queue overlay -- see AlliedBuildQueueSync.h, and config.h for
// the full description.  Draws allies' queued build placements (game screen
// while SHIFT is held with an allied builder under the cursor/camera, and the
// megamap) and broadcasts the local player's own queue to allies on
// CHAT_05-hijack msgId 0x60.  Off: nothing is hooked, sent, parsed or drawn,
// and the "Show ally queues" dialog checkbox is not created.
#define ALLIED_BUILD_QUEUE_ENABLE 0

// PlayerMute: local `.mute` / `.unmute` -- see config.h.  Display-only and cannot
// desync; both splice sites are byte-checked at static-init time and the feature
// disables itself (logged) if the exe does not match, so it ships on every config.
#define PLAYER_MUTE_ENABLE 1

//
// Air-unit stacking / area-damage immunity -- see AreaDamageOverflow.h.
// Lets one explosion damage every airborne unit on a cell instead of only the one
// holding the cell's air slot. Air-only; ground/naval splash is unchanged.
// Class B patch: every player must run the same build, old demos will not replay.
#define AREA_DAMAGE_OVERFLOW_ENABLE 1
// 1 = dedup victims with no cap, which also repairs vanilla's 20-victim overflow bug
//     (unit 21+ otherwise takes one blast once per cell it occupies).
// 0 = restrict dedup to overflow slots, leaving vanilla ground behaviour bit-exact.
#define AREA_DAMAGE_OVERFLOW_FIX_DEDUP_CAP 1

// Contested-cell tie-break -- see GridClaimTieBreak.h, and READ ITS SCOPE WARNING.
// Replaces the client-relative "evict if the incumbent belongs to a remote human" rule
// with "the lower UnitInGameIndex wins", so every client agrees on who holds a cell.
// WIDER SCOPE THAN AreaDamageOverflow: this sits in the claim path used by every unit
// type on both layers, not just aircraft. Class B patch.
#define GRID_CLAIM_TIEBREAK_ENABLE 1

//
// Percentage-based resource share thresholds -- see SharePercent.h and config.h for
// the full description. Purely local per-client state; not a Class B patch, does not
// require every player to run the same build.
#define SHARE_PERCENT_ENABLE 1

// Ground-to-air Guard -- see GroundToAirGuard.h. Lets a ground CanGuard unit guard a
// flying ally (e.g. a ground constructor assisting an air constructor's build),
// reachable only via the explicit Guard command. Class B: changes which orders can be
// constructed and what the simulation does with one, so every client must run the
// same build. Active by default here, same rationale as BuildWeaponSlotGuard above:
// this is a feature this config ships with, not a diagnostic staged behind review.
#define GROUND_TO_AIR_GUARD_ENABLE 1

// VtolRepairBeamFix -- see VtolRepairBeamFix.h. On: a stalled air constructor stops
// showing the nanolathe beam, which is what every ground repair tick already does.
#define VTOL_REPAIR_BEAM_FIX_ENABLE 1

// Per-player patrol reclaim thresholds and the air-constructor gate; see PatrolReclaimThreshold.h.
#define PATROL_RECLAIM_THRESHOLD_ENABLE 1
#define PATROL_RECLAIM_AIR_GATE_ENABLE 1

// Fair split of the auto-share among allies, and +givemetal / +giveenergy; see ShareSplit.h and GiveCommands.h.
// Staged rollout: verified against Escalation's TotalA.exe (see config.h).
#define SHARE_SPLIT_ENABLE 1
#define GIVE_COMMANDS_ENABLE 1
// Drops received resource packets whose amount is not positive and finite; see GiveCommands.h.
#define GIVE_RECEIVE_GUARD_ENABLE 1

// Five-colour unit health bar; see HealthBarColors.h.
#define HEALTH_BAR_COLORS_ENABLE 1

// A unit under construction gives no sight, mapping or death eye until it completes (simulation
// change: automatic targeting reads the owner's sight); see NanoframeNoLos.h.
#define NANOFRAME_NO_LOS_ENABLE 1

// Recycle destroyed unit IDs into the owning player's UnitIdFreeList (cOwnerID +0xFF); see TABugFix.cpp.
#define UNIT_ID_RECYCLE_OWNER_FIX 1

// Display-only construction, completion, and repair health sync; see RepairHealthSync.h.
#define REPAIR_HEALTH_SYNC_ENABLE 0

// Click an unfinished factory to queue production before it completes; see FACTORY_PREQUEUE.md.
#define FACTORY_PREQUEUE_ENABLE 1

// Abort competing VTOL_Pickup orders once another transport picks up the target; see VtolPickupContentionFix.h.
#define VTOL_PICKUP_CONTENTION_FIX_ENABLE 0

// Evaluate projected transport capacity along Shift-queued Load/Unload orders; see TransportQueueCapacity.h.
#define TRANSPORT_QUEUE_CAPACITY_ENABLE 0

// Keep loaded airborne air transports hovering instead of landing on Stop; see LoadedVtolStopFix.h.
#define LOADED_VTOL_STOP_FIX_ENABLE 0

// Zero inherited carrier pitch/roll when unloading transported units onto ground/surface; see TransportUnloadOrientationFix.h.
#define TRANSPORT_UNLOAD_ORIENTATION_FIX_ENABLE 0

// Factory Repeat Queue and Pause Production controls; see FactoryControl.h.
#define FACTORY_CONTROL_ENABLE 0

// Megamap: the second press of a double-click gives the order a single press would; see MegamapControl.cpp.
#define MEGAMAP_DOUBLECLICK_ORDER_FIX_ENABLE 1

// Burnblow shells whose pitch would divide by zero at 0x49CF19 are fired at the nearest pitch that
// does not; see BallisticDivZeroGuard.h.
#define BALLISTIC_DIVZERO_GUARD_ENABLE 1

// Multiplayer transport pickup/drop animations and cargo unload placement; see TransportAnimations.h.
#define TRANSPORT_ANIMATIONS_ENABLE 0

// Coordinated multi-transport Load (nearest unassigned) and Unload (pickup order); see MultiTransportOrders.h.
#define MULTI_TRANSPORT_ORDERS_ENABLE 0

// Make guard retaliation respect Hold Fire, Hold Position, Maneuver leash, and Roam; see GuardStandingOrders.h.
#define GUARD_STANDING_ORDERS_ENABLE 0

// A new unit's COB statics start at zero instead of as the heap left them, as script authors write for;
// see CobStatics.h. Changes what a script that reads a static before writing it does.
#define COB_STATICS_ZERO_ENABLE 1

// A map's TNT file is checked when it is read: a damaged or malicious one is refused with a message
// instead of crashing the game or running code from it; see TntGuard.h.
#define TNT_GUARD_ENABLE 1

// Clear stale Attacker_p (+0xF0) pointers on unit death and require live attackers in guard retaliation;
// see StaleAttackerGuard.h.
#define STALE_ATTACKER_GUARD_ENABLE 0

// A damaged or malicious text file (TDF, FBI, OTA, GUI, a briefing, an AI profile, a translation) cannot
// crash the game or run code; every other one reads as before. See TdfGuard.h.
#define TDF_GUARD_ENABLE 1

// Initial remote commander visual and position sync from game start (replaces GhostComFix);
// see CommanderInitialSync.h.
#define COMMANDER_INITIAL_SYNC_ENABLE 1

// Embedded display backend and native Vulkan 3D hardware renderer (Ctrl+F2 Display tab); see config.h.
#define HARDWARE_RENDERER_ENABLE 0

// A damaged or malicious archive (HPI, UFO, CCX, GP3) cannot crash the game or run code; every other one
// reads as before. See ArchiveGuard.h.
#define HPI_GUARD_ENABLE 1

// A damaged or malicious picture file (GAF) cannot crash the game or run code; every other one draws as before,
// but for a sequence of no frames, which is clear. See SpriteGuard.h.
#define GAF_GUARD_ENABLE 1

// A damaged or malicious model (3DO) cannot crash the game or run code; every other one draws as before. See ModelGuard.h.
#define MODEL_GUARD_ENABLE 1

// A damaged or malicious PCX picture cannot crash the game or run code; every other one draws as before. See PictureGuard.h.
#define PCX_GUARD_ENABLE 1

// A damaged WAV sound cannot hang the game, and a briefing's long voice name cannot overflow; every other sound plays as before. See SoundGuard.h.
#define SOUND_GUARD_ENABLE 1

// A damaged or malicious font (.FNT) cannot crash the game or run code; every other one draws as before. See FontGuard.h.
#define FONT_GUARD_ENABLE 1

// A damaged or malicious list of unit limits (SAVEGAME\*.LST) cannot crash or hang the game; every other one loads as before. See ListGuard.h.
#define LIST_GUARD_ENABLE 1

// A short palette or colour table cannot make the game read past it; every other one is used as before. See PaletteGuard.h.
#define PALETTE_GUARD_ENABLE 1
