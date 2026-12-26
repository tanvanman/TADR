#pragma once

#define TDRAW_CONFIG_NAME "mayhem"

// Automated extractor reclaim/build placement; selected per mod.
#define MEX_UPGRADE_ENABLE 0

// Alt turns the line tool's row into a filled building grid (tahook.cpp). Needs TA_HOOK_ENABLE 1.
#define GRID_BUILDING_ENABLE 0

// Alt-drawn unit formations (DrawnMove.cpp). Needs TA_HOOK_ENABLE 1.
#define DRAWN_MOVE_FORMATIONS_ENABLE 1

// Allied projectile collision is a mod build choice, never an INI preference.
#define ALLIED_PROJECTILE_COLLISION_ENABLE 1

//
// Snap radii
//
#define DEFAULT_MEX_SNAP_RADIUS 3
#define MAX_MEX_SNAP_RADIUS 3
#define DEFAULT_WRECK_SNAP_RADIUS 1
#define MAX_WRECK_SNAP_RADIUS 1

//
// Anti-share-abuse
//
// Structure shares are rate limited, and '.take' is refused when the target's
// commander has already been destroyed.  See ESCALATION_SHARE_GUARD_DESIGN.md.
#define SHARE_ABUSE_GUARD 0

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
// See CLAUDE.md / config_escalation.h -- Escalation-only balance nerf, not enabled here.
#define REPAIR_RATE_FIX_ENABLE 0
// Multipliers require REPAIR_RATE_FIX_ENABLE 1 (config.h enforces this at
// compile time) -- must be 1/1 here since the fix itself is off.
#define REPAIR_RATE_FIX_REPAIR_MULTIPLIER 1
#define REPAIR_RATE_FIX_SELFHEAL_MULTIPLIER 1
// Self-heal energy / SelfHealRate: Escalation-only (see config_escalation.h).
#define SELFHEAL_FREE_ENERGY 0
#define SELFHEAL_RATE_ENABLE 0
#define SELFHEAL_RATE_FBI_KEY "HealTime"

// Arena size from unsigned RAM (ArenaCapacityFix.h). Escalation's TotalA.exe only; the splice verifies its bytes.
#define ARENA_CAPACITY_FIX_ENABLE 0

// Faster simulation in big battles; cannot desync a game. See config.h.
#define FAST_SIMULATION_ENABLE 1

// Paths searched at the base weight while up to 200 units want one in a tick, and at 4 times above; only this
// machine's own units' paths change. Needs FAST_SIMULATION_ENABLE. See config.h.
#define PATHFIND_QUIET_200_ENABLE 0

// Every unit's COB scripts on TADR's own interpreter: memory-safe; differs from the engine's only where
// it touches memory its thread does not own or ends the game, so every player needs the same build.
#define COB_INTERPRETER_ENABLE 1

// Build-placement ghost also skips pieces named *grav*, *fx*, *energy*, *gib* or *shock*
// (TA:Zero's effect pieces). Display-only, but may hide real body parts in other mods; see buildghost.cpp.
#define BUILDGHOST_EXTRA_EFFECT_PIECES_ENABLE 0

//
// BuildWeaponSlotGuard -- stockpile-weapon divide-by-zero fix + weapon-slot bounds
// check.
//
// See BuildWeaponSlotGuard.h / config_escalation.h. Corrected 2026-09-14: earlier text
// here said these addresses were Escalation-specific -- PR #26's review disproved that
// (all six signatures match byte-for-byte on all seven shipped TotalA.exe builds, this
// is stock TA engine code). Still off here because this project has not independently
// re-verified that itself, not because the addresses are believed to differ.
#define BUILD_WEAPON_SLOT_GUARD_ENABLE 0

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

// PlayerMute: local .mute / .unmute -- see config.h.  Display-only and cannot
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
// the full description.  A `%` suffix on +setsharemetal / +setshareenergy keeps the
// threshold tracking max storage; a plain integer is unchanged vanilla behaviour.
// Purely local per-client state; not a Class B patch, does not require every player
// to run the same build.  Install() byte-checks both command handlers and skips
// installation (logged) if the exe does not match.
#define SHARE_PERCENT_ENABLE 1

// Ground-to-air Guard -- see GroundToAirGuard.h. Lets a ground CanGuard unit guard a
// flying ally (e.g. a ground constructor assisting an air constructor's build),
// reachable only via the explicit Guard command. Class B: changes which orders can be
// constructed and what the simulation does with one, so every client must run the
// same build. On here; the six windows are byte-checked at install and the module
// patches nothing if the exe does not match.
#define GROUND_TO_AIR_GUARD_ENABLE 1

// VtolRepairBeamFix -- see VtolRepairBeamFix.h. On: a stalled air constructor stops
// showing the nanolathe beam, which is what every ground repair tick already does.
#define VTOL_REPAIR_BEAM_FIX_ENABLE 1

// Per-player patrol reclaim thresholds (+setreclaimmetal / +setreclaimenergy) and the
// air-constructor gate; see PatrolReclaimThreshold.h.  Local decision state only, nothing
// replicated.  The addresses were derived from Escalation's TotalA.exe, so Install() checks
// every patched byte against the live image and disables the module (logged, nothing patched)
// on any mismatch -- a build whose exe differs loses the feature instead of misbehaving.
#define PATROL_RECLAIM_THRESHOLD_ENABLE 1
#define PATROL_RECLAIM_AIR_GATE_ENABLE 1

// Feature reclaim assist: constructors of one player on the same feature (wreck, rock, tree) share one
// reclaim counter, each at the vanilla rate whatever its build power; one alone is exactly vanilla. A
// balance change, so off until the mod chooses it. See ReclaimAssist.h.
#define RECLAIM_ASSIST_ENABLE 0

// Fair split of the auto-share among allies, and +givemetal / +giveenergy; see ShareSplit.h and GiveCommands.h.
// Off here as a staged rollout (verified against Escalation's TotalA.exe only), not because the addresses differ.
#define SHARE_SPLIT_ENABLE 0
#define GIVE_COMMANDS_ENABLE 0
// Drops received resource packets whose amount is not positive and finite; see GiveCommands.h.
#define GIVE_RECEIVE_GUARD_ENABLE 0

// Five-colour unit health bar; see HealthBarColors.h.
#define HEALTH_BAR_COLORS_ENABLE 0

// A unit under construction gives no sight, mapping or death eye until it completes (simulation
// change: automatic targeting reads the owner's sight); see NanoframeNoLos.h.
#define NANOFRAME_NO_LOS_ENABLE 1

// Recycle destroyed unit IDs into the owning player's UnitIdFreeList (cOwnerID +0xFF); see TABugFix.cpp.
#define UNIT_ID_RECYCLE_OWNER_FIX 1

// Display-only construction, completion, and repair health sync; see RepairHealthSync.h.
#define REPAIR_HEALTH_SYNC_ENABLE 0

// Click an unfinished factory to queue production before it completes; see FACTORY_PREQUEUE.md.
#define FACTORY_PREQUEUE_ENABLE 0

// Abort competing VTOL_Pickup orders once another transport picks up the target; see VtolPickupContentionFix.h.
#define VTOL_PICKUP_CONTENTION_FIX_ENABLE 1

// Evaluate projected transport capacity along Shift-queued Load/Unload orders; see TransportQueueCapacity.h.
#define TRANSPORT_QUEUE_CAPACITY_ENABLE 1

// Keep loaded airborne air transports hovering instead of landing on Stop; see LoadedVtolStopFix.h.
#define LOADED_VTOL_STOP_FIX_ENABLE 1

// Zero inherited carrier pitch/roll when unloading transported units onto ground/surface; see TransportUnloadOrientationFix.h.
#define TRANSPORT_UNLOAD_ORIENTATION_FIX_ENABLE 1

// Factory Repeat Queue and Pause Production controls; see FactoryControl.h.
#define FACTORY_CONTROL_ENABLE 1

// Megamap: the second press of a double-click gives the order a single press would; see MegamapControl.cpp.
#define MEGAMAP_DOUBLECLICK_ORDER_FIX_ENABLE 0

// Burnblow shells whose pitch would divide by zero at 0x49CF19 are fired at the nearest pitch that
// does not; see BallisticDivZeroGuard.h.
#define BALLISTIC_DIVZERO_GUARD_ENABLE 0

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
