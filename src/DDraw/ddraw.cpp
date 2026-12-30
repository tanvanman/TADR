//---------------------------------------------------------------------------
#include "config.h"
#if HARDWARE_RENDERER_ENABLE
#include "DisplayBackend/FrontendWinApi.h"
#endif
#include "oddraw.h"
#include "iddraw.h"
#if HARDWARE_RENDERER_ENABLE
#include "DisplayBackend/OwnedBackend.h"
#endif

#include "iddrawsurface.h"
#if LUA_ENABLE
#include "FloatingHud.h"
#include "HudSettings.h"
#include "TenPlayerReplay.h"
#endif
#include "LuaCommands.h"

#include <vector>
using namespace std;

#include "weaponid.h"
#include <stdio.h>
#include "hook/etc.h"
#include "hook/hook.h"
#include "UnicodeSupport.h"
#include "MenuResolution.h"
#include "ChallengeResponse.h"

#include "tamem.h"
#include "tafunctions.h"
#include "ExternQuickKey.h"
#include "LimitCrack.h"
#include "taHPI.h"
#include "TAbugfix.h"
#include "fullscreenminimap.h"
#include "GUIExpand.h"
#include "StartPositions.h"
#include "AutoTeam.h"
#include "TakeClaim.h"
#include "ChatBackdrop.h"
#include "ChatPosition.h"
#include "ChatLayout.h"
#include "PlayerMute.h"
#include "MultiplayerSchemaUnits.h"
#include "UnitDefExtensions.h"
#include "unitrotate.h"
#include "buildghost.h"
#include "VeterancyHack.h"
#include "NotToAir.h"
#include "OffMapAircraft.h"
#include "AlliedProjectileCollision.h"
#include "SurfaceFire.h"
#include "TerrainFireGate.h"
#include "AirCorpseFall.h"
#include "PacketChatRouter.h"
#include "AlliedBuildQueueSync.h"
#include "VoteReject.h"
#include "ShareGuard.h"
#include "ShareUnitSettings.h"
#include "ShadingFix.h"
#if HARDWARE_RENDERER_ENABLE
#include "ModelRenderer.h"
#include "FastParticles.h"
#include "FastProjectiles.h"
#endif
#include "WeaponIdOverflow.h"
#include "WeaponFiredExt.h"
#include "UnitIdentity.h"
#include "ReloadBars.h"
#include "FactoryPrequeue.h"
#include "DrawnMove.h"
#include "HealthBarColors.h"
#include "NanoframeNoLos.h"
#include "BallisticDivZeroGuard.h"
#include "UnitMessageGuard.h"
#include "UnitStateGuard.h"
#include "GuardStandingOrders.h"
#include "CobStatics.h"
#include "AiProfileGuard.h"
#include "DataGuard.h"
#include "FeatureGuard.h"
#include "GuiGuard.h"
#include "MapGuard.h"
#include "MissionGuard.h"
#include "TranslationGuard.h"
#include "PathGuard.h"
#include "ArchiveGuard.h"
#include "SpriteGuard.h"
#include "ModelGuard.h"
#include "PictureGuard.h"
#include "SoundGuard.h"
#include "FontGuard.h"
#include "ListGuard.h"
#include "PaletteGuard.h"
#include "TdfGuard.h"
#include "TntGuard.h"
#include "PlayerInfoGuard.h"
#include "StaleAttackerGuard.h"
#include "UnitGuard.h"
#include "WeaponGuard.h"
#include "SavedGameLoad.h"
#include "NetTransportGuard.h"
#include "test/NetFuzz.h"
#if COMMANDER_INITIAL_SYNC_ENABLE
#include "CommanderInitialSync.h"
#endif
#include "VtolPickupContentionFix.h"
#include "TransportQueueCapacity.h"
#include "LoadedVtolStopFix.h"
#include "TransportUnloadOrientationFix.h"
#if FACTORY_EXIT_DEPTH_ENABLE
#include "FactoryExitDepth.h"
#endif
#include "FactoryPadFacing.h"
#include "MultiTransportOrders.h"
#if FACTORY_CONTROL_ENABLE
#include "FactoryControl.h"
#endif
#include "UnitStatusCounters.h"
#include "EngineLimits.h"
#include "RepairHealthSync.h"
#include "ZeroDamageMapWeapons.h"
#include "TeamColorNanolathe.h"
#include "RepairRateFix.h"
#include "SelfHealRate.h"
#include "ArenaCapacityFix.h"
#include "TargetCandidates.h"
#include "ExtraWeapons.h"
#include "ParticleWalk.h"
#include "Pathfinder.h"
#include "ExactFpu.h"
#include "CobInterpreter.h"
#include "BuildWeaponSlotGuard.h"
#include "TransportedExplosions.h"
#if TRANSPORT_ANIMATIONS_ENABLE
#include "TransportAnimations.h"
#endif
#include "AreaDamageOverflow.h"
#include "GridClaimTieBreak.h"
#include "SharePercent.h"
#include "GroundToAirGuard.h"
#include "VtolRepairBeamFix.h"
#include "PatrolReclaimThreshold.h"
#include "ShareSplit.h"
#include "GiveCommands.h"
#include "ReclaimAssist.h"
#ifdef TADR_DEBUG_PIPE
#include "DebugPipeServer.h"
#include "PipeIsolation.h"
#endif

#include "TAConfig.h"
//---------------------------------------------------------------------------
#include "ddraw.h"
//---------------------------------------------------------------------------


//#define DDRAW_INIT_STRUCT(ddstruct) { memset(&ddstruct,0,sizeof(ddstruct)); ddstruct.dwSize=sizeof(ddstruct); }

DataShare_* DataShare;
HANDLE hMemMap;
void *pMapView;

LocalShare_* LocalShare;
HANDLE LocalhMemMap;
void *LocalpMapView;

HANDLE TAHookhMemMap;
void *TAHookpMapView;



HINSTANCE SDDraw = NULL;

bool Windowed;
HINSTANCE HInstance;

InlineSingleHook * AddtionInitHook;
InlineSingleHook * AddtionInitAfterDDrawHook;// 

SingleHook * WndProc_SH;

int __stdcall AddtionInit (PInlineX86StackBuffer X86StrackBuffer)
{
	//EnableSound();

	IDDrawSurface::OutptTxt ("Init TAHPI");
	TAHPI= NULL;
	TAHPI= new _TAHPI ( FALSE);
	//break limit

	//IDDrawSurface::OutptTxt ("Init TAConfig");
//	MyConfig = new TADRConfig ();

// 	IDDrawSurface::OutptTxt ("Install Limit Crack");
// 	NowCrackLimit= new LimitCrack;
// 
// 	FixTABug= new TABugFixing;
// 
// 	GUIExpander= new GUIExpand;

	return 0;
}

void AddtionRelease (void)
{

// 	IDDrawSurface::OutptTxt ("Uninstall Limit Crack");
// 	delete NowCrackLimit;
// 
// 	delete FixTABug;

	delete TAHPI;

//	delete MyConfig;

	IDDrawSurface::OutptTxt ("Release AddtionRoutine_CircleSelect");
	
	//delete self :D
	delete AddtionInitHook;
}
int __stdcall AddtionInitAfterDDraw (PInlineX86StackBuffer X86StrackBuffer)
{
	EngineLimits::AbortIfInstallFailed();
	AlliedProjectileCollision::AbortIfInstallFailed();

	char FontName[0x100];
	FontName[0]= 0;
	MyConfig->GetIniStr ( "UnicodeSupport", FontName, 0x100, NULL);
	if (0!=FontName[0])
	{
		NowSupportUnicode= new UnicodeSupport ( FontName, MyConfig->GetIniInt ( "UnicodeSupport_Color", 0xffffff), MyConfig->GetIniInt ( "UnicodeSupport_Background", 0x000000));
	}
	else
	{
		NowSupportUnicode= NULL;
	}

	myExternQuickKey= new ExternQuickKey ;
 
	if ((*TAProgramStruct_PtrPtr)
		&&(*TAProgramStruct_PtrPtr)->TAClass_Hwnd)
	{// when TA is running, run another instance will cause TA hwnd is not create in here.
#if HARDWARE_RENDERER_ENABLE
		LocalShare->TAWndProc = (WNDPROC)DisplayFrontend::SetWindowLongA ( (*TAProgramStruct_PtrPtr)->TAClass_Hwnd, GWL_WNDPROC, (long)WinProc);
#else
		LocalShare->TAWndProc = (WNDPROC)SetWindowLong ( (*TAProgramStruct_PtrPtr)->TAClass_Hwnd, GWL_WNDPROC, (long)WinProc);
#endif
	}
 	

	return 0;
}
void AddtionReleaseAfterDDraw (void)
{
#if HARDWARE_RENDERER_ENABLE
	DisplayFrontend::SetWindowLongA ( (*TAProgramStruct_PtrPtr)->TAClass_Hwnd, GWL_WNDPROC, (long)LocalShare->TAWndProc);
#else
	SetWindowLong ( (*TAProgramStruct_PtrPtr)->TAClass_Hwnd, GWL_WNDPROC, (long)LocalShare->TAWndProc);
#endif
	if (NULL!=NowSupportUnicode)
	{
		delete NowSupportUnicode;
	}
	
	delete AddtionInitAfterDDrawHook;
}

//---------------------------------------------------------------------------
bool APIENTRY DllMain(HINSTANCE hinst, unsigned long reason, void*)
{
	HInstance = hinst;

	if(reason==DLL_PROCESS_ATTACH)
	{
		IDDrawSurface::OutptTxt("Process Attached.  config=" TDRAW_CONFIG_NAME);
#ifdef TADR_DEBUG_PIPE
		PipeIsolation::AtProcessAttach();
#endif
#if DRAWN_MOVE_FORMATIONS_ENABLE
		DrawnMove::LogBuild();
#endif

		/* 
			dplayx.dll TA Patch loader - https://github.com/FunkyFr3sh/Total-Annihilation-Patch-Loader 
			Does alter the registry path of the game so it must be loaded early before tdraw loads its settings
		*/
		LoadLibrary("dplayx.dll");
		
#if HARDWARE_RENDERER_ENABLE
		if (!OwnedBackend::Attach(hinst)) return FALSE;
		SDDraw = NULL;
#else
		SDDraw = LoadLibrary("ddraw.dll");
#endif
		SetupFileMap();
		DataShare = reinterpret_cast<DataSharePTR>(pMapView);
		SetupLocalFileMap();
		LocalShare = reinterpret_cast<LocalSharePTR>(LocalpMapView);

		if(!LocalShare)
			IDDrawSurface::OutptTxt("Error creating shared lmap");
		else
			IDDrawSurface::OutptTxt("lmap success");

		Windowed = false;
		SetupTAHookFileMap();

		DataShare->IsRunning = 5;

		EnableSound();

		IDDrawSurface::OutptTxt ("Init TAConfig");
		MyConfig = new TADRConfig ();
#if HARDWARE_RENDERER_ENABLE
		OwnedBackend::ConfigureDisplay(MyConfig->IniPath());
#endif

		IDDrawSurface::OutptTxt ("Install Limit Crack");
		NowCrackLimit= new LimitCrack;

		FixTABug= new TABugFixing;
		InstallCrashTrace();
		EngineLimits::Install();
#if LUA_ENABLE
		FloatingHud::Install();              // own bytes, each checked: GetCursorPos calls 0x4C2610/0x4C28AA and the uncalled 0x4C24DE/0x4C2318, SetCursorPos call 0x4C22FA (operands), the mouse thread's store 0x4C2624, the flip's pointer 0x4C641B/0x4C6544 and its reads 0x4C6830/0x4C6846/0x4C6867/0x4C686D, frame size 0x4981A7, mode switch 0x49836F/0x498382/0x4983DE/0x4983E4, scroll poll 0x41CEC5, centring 0x4A823E, draw 0x46A303, kills box 0x494A72 (checked from 0x494A6E, written in game), +clock's text 0x46A29E, +bps 0x469FB8
		TenPlayerReplay_EnsureEconomyPacketHook();      // an ally's income, for Game.players
		LuaCommands::Install();              // +hud and +units: 0x4195DD, before AutoTeam's hook at the same site
#endif

		StartPositions::GetInstance();
		AutoTeam::Install();
		// ChatPosition must go in before ChatBackdrop: the backdrop reads
		// ChatPosition::X()/Y() to keep its box under the relocated text.
		ChatPosition::Install();
		ChatLayout::Install();   // after ChatPosition, before ChatBackdrop (checks Active())
#if PLAYER_MUTE_ENABLE
		PlayerMute::Install();
#endif
		ChatBackdrop::Install();
		MultiplayerSchemaUnits::GetInstance();

#if USEMEGAMAP
		GUIExpander= new GUIExpand;
#endif

		AddtionInitAfterDDrawHook= new InlineSingleHook ( AddtionInitAfterDDrawAddr, 5, 
			INLINE_5BYTESLAGGERJMP, AddtionInitAfterDDraw);

		PacketChatRouter::GetInstance();
		TakeClaim::Install();          // owns the _ShowText hook; ShareGuard rides it
#if ALLIED_BUILD_QUEUE_ENABLE
		AlliedBuildQueueSync::Install();
#endif
		ChallengeResponse::GetInstance();
		UnitDefExtensions::GetInstance();
		TransportedExplosions::Install();
#if TRANSPORT_ANIMATIONS_ENABLE
		TransportAnimations::Install();
#endif
		AreaDamageOverflow::Install();
		GridClaimTieBreak::Install();
		CUnitRotate::RegisterUnitDefKeys();
		CBuildGhost::RegisterUnitDefKeys();
		// Eager-construct so the DrawGameScreen inline hook is
		// installed before TA renders the first frame.
		CBuildGhost::GetInstance();
		VeterancyHack::GetInstance();
		NotToAir::Install();
		AlliedProjectileCollision::Install();
#if OFFMAP_AIRCRAFT_TARGETABLE_MARGIN_TILES > 0
		OffMapAircraft::Install(OFFMAP_AIRCRAFT_TARGETABLE_MARGIN_TILES);
#endif
		SurfaceFire::Install();
		TerrainFireGate::Install();
#if AIR_CORPSE_FALL_ENABLE
		AirCorpseFall::Install();
#endif
		UnitStatusCounters::Install();
		ReloadBars::Install();
		FactoryPrequeue::Install();          // selection gates: 0x41AD02, 0x48AE31, 0x48BDA2, 0x48BEA2, 0x48BF8E, 0x48C4C7, 0x48C85E, 0x48C9D2, 0x48D34E, 0x48D7E8, 0x48DB48; sharing: 0x493441
#if HEALTH_BAR_COLORS_ENABLE
		HealthBarColors::Install();          // own bytes only: the 5-byte entry of Unit_DrawHealthBar 0x46A430 (ReloadBars and UnitStatusCounters hook its caller, 0x469CB1 / 0x469CF9)
#endif
		ShadingFix::Install();
#if HARDWARE_RENDERER_ENABLE
		ModelRenderer::Install();            // draw-pipeline observers/gates at 0x459200, 0x45894D, 0x4584B4/0x4584B9, 0x458997/0x45899C, 0x4593FF/0x459404, 0x459476/0x45947B, 0x459830, 0x459C70, 0x4586A0, 0x45A790, 0x46BAE0, 0x468D55, 0x4C6553, 0x4C6558, 0x4B7F90..0x4B8EC0, 0x4B9D70, 0x4BE950, 0x4BF4D0..0x4C0310, 0x4C7580, 0x4CBBE0, 0x4CBEF1, 0x4CC7AB, 0x4CCDEA, 0x4CCF60, 0x471F90, 0x420B46, 0x472E30, 0x4730F0, 0x475470, 0x475700, 0x469842..0x469BD0, 0x49692D, 0x496943; chains on TransportAnimations at 0x45AE73; coexists with GameTickHook (0x4969CB) and TntGuard (0x4B7F90)
#endif
#if REPAIR_HEALTH_SYNC_ENABLE
		RepairHealthSync::Install();
#endif
		ZeroDamageMapWeapons::Install();
#if FAST_SIMULATION_ENABLE
		ParticleWalk::Install();             // before FastParticles: FastParticles::Tick() runs inside ParticleWalk::WalkLayers()
#endif
#if HARDWARE_RENDERER_ENABLE
		FastParticles::Install();            // particle emitters 0x471FD0..0x472C50, teardown 0x471DE0, debris-tick gate 0x420B00, optional fallback 0x471F90 (requires ParticleWalk; before TeamColorNanolathe so it skips redundant emitter/palette hooks)
		FastProjectiles::Install();          // GPU projectile draw 0x49BE60 and flying debris draw 0x4211D0
#endif
		TeamColorNanolathe::Install();
		VoteReject::Install();
		ShareUnitSettings::Install();
#if SHARE_ABUSE_GUARD
		ShareGuard::Install();
#endif
#if SHARE_PERCENT_ENABLE
		SharePercent::Install();       // does not share a hook address with anything above; order-independent
#endif
#if PATROL_RECLAIM_THRESHOLD_ENABLE
		PatrolReclaimThreshold::Install();   // own bytes only: patrol handler operands/entries, one call operand, one registration site
#endif
#if SHARE_SPLIT_ENABLE
		ShareSplit::Install();               // own bytes only: one jne at 0x457D5F, one call operand at 0x49563B
#endif
#if GIVE_COMMANDS_ENABLE
		GiveCommands::Install();             // own bytes only: registration site at 0x4195C9 (disjoint from PatrolReclaimThreshold and AutoTeam); receive guard: 8 bytes each at 0x4558C2 / 0x4558E0
#endif
#if RECLAIM_ASSIST_ENABLE
		ReclaimAssist::Install();            // own bytes only: 5 bytes each at the reclaim counter stores 0x404C82 / 0x414964 (disjoint from PatrolReclaimThreshold's patrol-handler entries and the recorder's nanolathe splices at 0x404D35 / 0x414A1A)
#endif
#if TDRAW_EXTENDED_WEAPON_IDS
		WeaponIdOverflow::Install();
#endif
#if TDRAW_EXTENDED_WEAPON_IDS || EXTRA_WEAPONS_ENABLE
		WeaponFiredExt::Install();           // with EXTRA_WEAPONS_ENABLE alone: only its send hook at 0x451DF0 and the 0x33 message
#endif
		// After WeaponFiredExt: both hook ReceiveWeaponFired, but at different
		// addresses (0x0049D27E entry vs 0x0049D42A dispatch), so they do not
		// collide. Install order is not load-bearing; keep them adjacent.
		UnitIdentity::Install();
#if REPAIR_RATE_FIX_ENABLE
		RepairRateFix::Install();
#endif
#if SELFHEAL_RATE_ENABLE
		SelfHealRate::Install();             // own bytes only: 6-byte jmp at 0x48AF37 (regen block); RepairRateFix owns 0x41BD10
#endif
#if ARENA_CAPACITY_FIX_ENABLE
		ArenaCapacityFix::Install();
#endif
#if FAST_SIMULATION_ENABLE
		TargetCandidates::Install();   // 0x40AD80, 0x40B0D0, 0x408C9A, 0x408CA7, 0x46556D (fingerprints 0x4089A0 and cloak loop 0x467672..0x4676FE)
		ExactFpu::Install();      // before the pathfinder makes its threads: it moves the process's affinity
#endif
#if FAST_PATHFINDER_ENABLE
		Pathfinder::Install();    // after ExactFpu::Install, which moves the process's affinity: this one makes threads
#endif
#if EXTRA_WEAPONS_ENABLE
		// Function entries: 0x49E070, 0x49E1A0, 0x43E2E0, 0x43E240, 0x43E1E0, 0x406F80, 0x4897E0, 0x4898B0, 0x489800, 0x48A060, 0x48A0A0, 0x48A0F0, 0x49ADF0, 0x48A190.
		// Splices: 0x42D2E0, 0x42CEF2, 0x42B004, 0x49D364, 0x49CB86, 0x49CD41, 0x49CF65, 0x49D5B9, 0x49D63B, 0x49D6A3, 0x49D7D9, 0x49D9D4, 0x49DAD5, 0x49DB8D, 0x49DC27, 0x49DCA4, 0x49DD78, 0x49DDE5, 0x49DE73, 0x49D501, 0x40B965, 0x40B9FD, 0x49AAA5, 0x49ABC6, 0x48A1F6, 0x403135, 0x401C2E, 0x402D4F, 0x43B84B, 0x406424, 0x40FDCA, 0x4039BE.
		// Patches: 0x49CBAE, 0x49CD69, 0x49CF8D, 0x49D7EB. It reads 0x406FB4 (stock, or the jump TABugFix puts there), and stays out unless these are stock: 0x49AA50, 0x49E21E, 0x49E2E8, 0x49E35D, 0x49E4EC, 0x49DC2F, 0x485F04, 0x4860AC, 0x4862C4.
		// After TABugFix (the jump at 0x49D120), TargetCandidates (the weapon scan's two calls) and WeaponFiredExt (the shots' message), which it asks for.
		ExtraWeapons::Install();
#endif
#if COB_INTERPRETER_ENABLE
		// With LUA_ENABLE it installs LuaUnits, LuaExtensions and LuaDrones too. Function entries: 0x4B0A70, 0x4B0BC0, 0x4B07C0 whole, 0x48A060 where ExtraWeapons does not have it.
		// Calls: 0x4B2470, 0x42D926, 0x41B9A1, 0x41AC3C, 0x419A14, 0x419A39, 0x499278, 0x40F417, 0x40F57C, 0x43D912, 0x48AFB0 (0x48AFB4 in some mods), 0x48BA4C, 0x48CD51, 0x4025AE, 0x45958C, 0x469CB9, 0x49BD88 (after OffMapAircraft), 0x48CE15, 0x402518, 0x41055F, 0x4109B9, 0x410F95, 0x412613, 0x412B91, 0x413ADC (Escalation: 0x412620, 0x412B9E, 0x413AE9), 0x4153E3.
		// Splices: 0x42A816, 0x49E419, 0x40F490, 0x40654B, 0x40FEDC, 0x41B3F6, 0x43E512, 0x43E545, 0x43F154, 0x43FA00, 0x43FE39, 0x49A664, 0x47CD31; and with the first script that limits or steers 0x43CCD3, 0x43CFCD, 0x43D014, 0x43D2FB, 0x43D542, 0x43DD2B, 0x43CF12, 0x43D0BA.
		CobInterpreter::Install();          // the entries 0x4B0940 / 0x4B0B00 / 0x4B0A10 / 0x4B0C40 / 0x4B0D60 whole, the calls 0x4B245C / 0x4B26D5 / 0x485D88 / 0x485E33 / 0x48773D / 0x487600, the size at 0x485D74, the create's availability test 0x485FA0; nothing when another module or IncScriptSlotsLimit changed the code it fingerprints
#endif
		BuildWeaponSlotGuard::Install();
		GroundToAirGuard::Install();
		VtolRepairBeamFix::Install();
#if NANOFRAME_NO_LOS_ENABLE
		NanoframeNoLos::Install();           // own bytes only: entries 0x482AC0 / 0x4827B0 / 0x482090, 0x481796 in the LOS rebuild, the AddEyeball call 0x486748 (the recorder's LOS patches sit inside 0x481D50 / 0x482270)
#endif
#if COB_STATICS_ZERO_ENABLE
		CobStatics::Install();               // own bytes only: the rel32 of the call at 0x485DAC (the recorder's script-slot patch 0x485D74 and its NanoFrameUnits splice at 0x485DE1, 5 bytes returning to 0x485DE6, are outside it)
#endif
#if TNT_GUARD_ENABLE
		TntGuard::Install();                 // LoadTNTFile 0x429660 and the menus' picture 0x4295B0, whole; nothing else patches them (the recorder calls the first, MapExtensions.pas; the megamap's hook 0x483638 is after its return; TABugFix's 0x4666C0 is in what the second's caller does next); and the call at 0x43742A in the map's checksum
#endif
		NetTransportGuard::Install();        // own bytes only: 6 at 0x44FB0F in the frame decoder (TABugFix's log hook 0x44FA68 is before it), 5 at 0x463939 (CommanderInitialSync checks the 8 before it) and 8 at 0x463B33 and 6 at 0x46354F in the message queue, call rel32 at 0x453520 and 0x4535B1 (TenPlayerReplay detours the entry of the latter's target, 0x4C9840), 9 at 0x453D99 (disjoint from CommanderInitialSync 0x453D94 and TenPlayerReplay 0x453DA8), 7 at 0x4C9C69 in the games callback; the recorder patches none of them
		SavedGameLoad::Install();            // own bytes only: the rel32 of the call at 0x497581 (MultiplayerSchemaUnits' 0x49759F is outside it; the recorder source's Colors.pas jmps from the same address, no shipped recorder does)
#if COMMANDER_INITIAL_SYNC_ENABLE
		CommanderInitialSync::Install();     // own bytes only: call rel32 at 0x453D94 (disjoint from TenPlayerReplay 0x453DA8), 9 bytes at 0x45477F, call rel32 at 0x49842F (disjoint from recorder KeyboardHook 0x498362), call rel32 at 0x4862B8 / 0x486312 (disjoint from UnitIdentity/unitrotate 0x4861D0, recorder WeaponsExpand 0x4862C4, and NanoframeNoLos 0x482AC0), tail-jmp call rel32 at 0x4553E4 (preserves [esp]==0x4553E9 for UnitIdentity; disjoint from recorder WeaponsExpand 0x455433/0x455443/0x45544D), call rel32 at 0x4553F4 (replaces TABugFix GhostComFix 0x4553F2/0x4954ED; disjoint from TransportAnimations 0x455403), and 7 bytes at 0x48B9B6 (disjoint from UnitIdentity 0x48B9AD)
#endif
		if (NetFuzz::GuardsOn())
			UnitStateGuard::Install();           // own bytes only, in the 0x2C receiver 0x48B920: 0x48B960, 0x48B985, 0x48BA05, 0x48BA5E (disjoint from UnitIdentity 0x48B9AD and CommanderInitialSync 0x48B9B6, which run after the check at 0x48B985); in 0x48B3F0: 0x48B49C (disjoint from UnitIdentity 0x48B426); in 0x44E080: 0x44E0DE. No shipped recorder patches 0x48B3F0..0x48BAD1 or 0x44E080..0x44E17F
#if BALLISTIC_DIVZERO_GUARD_ENABLE
		BallisticDivZeroGuard::Install();    // own bytes only: 8 bytes at 0x49CE4F in UnitScript_FireWeaponBallistic (EngineLimits' cap operand 0x49CDF3 is outside its checked spans; TABugFix's UnitVolumeYequZero for 0x49CE65 is never hooked; the recorder's fire hooks 0x49D702 / 0x49D7AD are in the caller)
#endif
#if TDF_GUARD_ENABLE
		// Each compares the ranges its kRelied lists and patches the sites its Install() lists. Nothing else patches either in this
		// process, but for what is named here. The recorder's splices named here come when it loads, after these have compared.
		TdfGuard::Install();                 // the text files' parser 0x4C3E40, whole
		MapGuard::Install();                 // after TdfGuard, which it needs: 0x435430 whole; calls 0x434D40, 0x434D5A, 0x434D7A, 0x435A6B, 0x435F91, 0x435FA2, 0x43602C, 0x436103, 0x436114, 0x436163, 0x436174, 0x423254, 0x444AA8, 0x444C77, 0x444DFE, 0x444F47, 0x444FCC, 0x444FF4, 0x4450B2, 0x44A502, 0x47AAD5, 0x47AAF7, 0x47AB7C, 0x47ABA6, 0x47AC6A, 0x47AF77, 0x487C43, 0x48E2CC, 0x48E38A, 0x48E496, 0x48E57F, 0x496FA9; 0x487C6F, 0x436E2D, 0x47AF87, 0x47A9DF, 0x444D99, 0x4A1F67 (the recorder splices 0x436556, in a compared range and at no site, and calls 0x434BF0)
		PathGuard::Install();                // 0x4290F0 whole, 0x4BC4B0, 0x4BC5D3, 0x4BC66F, 0x4BC7CA (the recorder calls the first two, and 0x4BC640)
		WeaponGuard::Install();              // 0x42E3E7, 0x42EC8C, 0x42ED4C, 0x42EDBF, 0x42EDFA, 0x42EE36, 0x42EE85, 0x42EEC0, 0x42F340, 0x439D64 (not beside BuildWeaponSlotGuard), 0x49A764, 0x49A792, 0x49B8B3, 0x49BF44, 0x49CE68, 0x49CF18; after BallisticDivZeroGuard, which compares 0x49CE2E..0x49CE74 and 0x49CF13..0x49CF1A first (WeaponIdOverflow and WeaponTdfHook are at 0x42E310, 0x42E468 and 0x42E4AB, AreaDamageOverflow at 0x49A206..0x49A24E, the recorder at 0x42E46E and, with its WeaponsIDPatch, at 0x42EC99 and 0x49A769, the last two in compared ranges and at no site)
		FeatureGuard::Install();             // 0x4224B0, 0x42257B, 0x40516C
		UnitGuard::Install();                // 0x42AA65, 0x42AC7A, 0x42CF75, 0x42CFAC, 0x42D269, 0x42D39B, 0x42D972, 0x42DA58, 0x4918CA (JunkYardmapFix is at 0x42CF5E, UnitDefExtensions at 0x42AC7E, CanBuildArrayBufferOverrunFix at 0x42DAC7)
		AiProfileGuard::Install();           // 0x4B7440 and 0x4B7A30 whole, the call at 0x4179CF
		MissionGuard::Install();             // 0x4AC4C0, 0x476CD0 and 0x41EAA0 whole, 0x41DC97, 0x43523E, 0x476AA7, 0x476AC6, 0x476B2C, 0x477313, 0x4AF41E, 0x4AF53A
		GuiGuard::Install();                 // 0x4AAA17, 0x4AAA6E, 0x4AAA92, 0x4AAA9E, 0x4AAFAB, 0x4AAFB0, 0x4AACA6 and 0x4AEB28 in the load of a menu; 0x476FDF, the rows of a briefing; 0x4A7998, the focus's table; 0x4A094A, 0x4A0B59, 0x4A1C08, 0x4A4EC0, 0x4A5E14, 0x4A8E68; calls 0x441D30, 0x442267, 0x45BAA4, 0x45D0DB, 0x477425, 0x478428, 0x47BC19
		DataGuard::Install();                // 0x429F50, 0x431ADA, 0x42DDE3, 0x433195, 0x4333D9, 0x433500, 0x433733, 0x43375B, 0x45F9A1, 0x467CA1, 0x4768D6, 0x4768DB, 0x47A8FE, 0x47B1F0, 0x47FDA6, 0x483BB3, 0x49134D (the recorder splices 0x429F61, in a compared range and at no site)
		TranslationGuard::Install();         // the calls of 0x4C5740 and 0x4E42B0 in its two tables (the recorder's ClockPosition writes the format before one, at 0x46A254)
#endif
		ArchiveGuard::Install();             // 0x4BB4BF, 0x4BB7C0 whole, 0x4BBF3C, 0x4BDEF4 (the recorder calls 0x4BBC40, which opens through the first, and 0x4BBE50, which reads through the second)
		SpriteGuard::Install();              // 0x4B8C60 whole; calls 0x42A4FF, 0x4318E4, 0x4AEE51, the 55 of 0x4B8D40 in 0x4298A1..0x429E89, 0x431906, 0x4783B4, 0x4783E7, and of 0x4B7F30 at 0x46001B, 0x4679EB, 0x478B0A, 0x498748, 0x4A26E7..0x4A29B4, 0x4A86F2..0x4A891F (the recorder splices 0x429AC5 and 0x43190B, each after one of these calls, once this has compared 0x429870..0x429E93)
		ModelGuard::Install();               // 0x4CB560 whole; calls 0x42136C, 0x421380, 0x43E3F4, 0x458664, 0x458678, 0x4586C9, 0x459128, 0x459B96, 0x459BB1, 0x45A39C, 0x45A3BA, 0x45A750, 0x45A7B4, 0x46BC1E, 0x46BC3A; the jumps 0x4B90E3 (in what 0x4596D8 calls) and 0x4B9E28; operands 0x491909, 0x491921, 0x49193F (ShadingFix is at 0x45A2EC, LimitCrack at 0x458195, TABugFix at 0x458B87 and 0x458C5A, ModelRenderer and FastProjectiles at the entries of nine draws, all outside its compared ranges; the recorder's MinimapExpand is at 0x42122F, 0x42126E, 0x458533 and 0x46BB59, in them, once they are compared)
		PictureGuard::Install();             // 0x4CAF30 and 0x4CB080 whole; calls 0x4292BD, 0x425B8F (the recorder writes a colour at 0x425C56, in a compared range, later)
		SoundGuard::Install();               // 0x4D02A0 and 0x4D0680 compared whole; calls 0x4D02BA, 0x47F0B0; jumps 0x4D0359, 0x4D043A; operands 0x4D06B2, 0x4D06E2
		FontGuard::Install();                // 0x4CCF66, past the six bytes ModelRenderer hooks; calls 0x491378 (after the recorder's 0x491373), 0x431BF1, 0x4A8F8F, 0x4A8FDC, 0x4A95A7 (UnicodeSupport's 0x4C16D4 and 0x4C1744 lie outside its compared ranges)
		ListGuard::Install();                // 0x44B140 whole, call 0x44B46F
		PaletteGuard::Install();             // calls 0x4264EF, 0x42A407, 0x42E175, 0x42E205, 0x42E295, 0x49812E (PictureGuard compares 0x429330 and patches none of it)
#if GUARD_STANDING_ORDERS_ENABLE
		GuardStandingOrders::Install();      // own bytes only: 9 bytes at 0x4063F1 in Follow_Ground (disjoint from GroundToAirGuard 0x406350/0x406618, TABugFix 0x4066AC, and companion PR #84 StaleAttackerGuard 0x406381) and 9 bytes at 0x40FD97 in VTOL_Follow (disjoint from companion PR #84 StaleAttackerGuard 0x40FD29)
#endif
		// Keep this after DataGuard::Install() above: DataGuard compares all of 0x467C00, whose first 7 bytes this
		// patches, and leaves out every one of its checks where the code is not the stock one.
		if (NetFuzz::GuardsOn())
			PlayerInfoGuard::Install();          // own bytes only, all outside other patches: the calls 0x450B6F, 0x454720, 0x454732 and 0x494C80; 0x467C00, 0x454542, 0x454908 (disjoint from TABugFix 0x454927), 0x454A58 (disjoint from TenPlayerReplay 0x454AA8), 0x4523F4, 0x452679, 0x4973B5, 0x46D71F, 0x46D7CF and 0x45561A
#if STALE_ATTACKER_GUARD_ENABLE
		StaleAttackerGuard::Install();       // own bytes only: 0x489DBA in ApplyUnitDamage (disjoint from RepairHealthSync 0x489CE0 and recorder 0x489CF5/0x489D3F/0x489D59), 0x487212 in save-game unit load right after call 0x487080 at 0x48720D (disjoint from unitrotate 0x48718E), 0x486D7A in ApplyUnitDeath (disjoint from TransportedExplosions 0x486D55 and TABugFix 0x486DC1), 0x406381 in Follow_Ground (disjoint from GroundToAirGuard 0x406350/0x406618 and TABugFix 0x4066AC), 0x40FD29 in VTOL_Follow
#endif
#if VTOL_PICKUP_CONTENTION_FIX_ENABLE
		VtolPickupContentionFix::Install();  // own bytes only: 0x4111C5 in VTOL_Pickup (recorder Transporters.pas is at 0x411224/0x41125F, ScriptCallsExtend at 0x4114A0) and 0x48AC88 in AttachUnit_Apply
#endif
#if TRANSPORT_QUEUE_CAPACITY_ENABLE
		TransportQueueCapacity::Install();   // own bytes only: 0x489ACB in CanTransportUnit and 0x40679C in Ground_Pickup (recorder Transporters.pas is at 0x406789)
#endif
#if LOADED_VTOL_STOP_FIX_ENABLE
		LoadedVtolStopFix::Install();        // own bytes only: 0x401C55 in STOP (0x401C20); skips VTOL_LANDIFCAN when carrying cargo
#endif
#if TRANSPORT_UNLOAD_ORIENTATION_FIX_ENABLE
		TransportUnloadOrientationFix::Install(); // own bytes only: 0x48ACAF detach-only branch in AttachUnit_Apply (disjoint from 0x48AC88/0x48AD25 and UnitActions.pas 0x48A8B9)
#endif
#if FACTORY_EXIT_DEPTH_ENABLE
		FactoryExitDepth::Install();         // display-only Pass-A hooks: 0x469975 / 0x469AFD / 0x4596D8 (disjoint from ModelRenderer 0x469AF6, GUIEnhancements 0x4699EB, DrawPlayer11DT 0x469A7B, Builders.pas 0x45961B, SafeModelAddr 0x4596EB)
#endif
		FactoryPadFacing::Install();          // own bytes only: 0x48ACA7 attach-only branch in AttachUnit_Apply (disjoint from VtolPickupContentionFix 0x48AC88, TransportUnloadOrientationFix 0x48ACAF, MultiTransportOrders 0x48AD25; no recorder patch in 0x48AB70); calls 0x43E180, unpatched
#if MULTI_TRANSPORT_ORDERS_ENABLE
		MultiTransportOrders::Install();     // own bytes only: 0x48AD25 (CALL 0x48C9B0), 0x48CF30, 0x48D220, 0x499092 (disjoint from Recorder OrdersOverride at 0x48D126 and Transporters.pas)
#endif
#if FACTORY_CONTROL_ENABLE
		FactoryControl::Install();           // own bytes only: BuildingBuild 0x40278B/0x4027D9/0x4029CA/0x402B34, GetBuilt 0x402F31, Orders UI 0x41A120/0x41A490/0x4A6110
#endif
		if (NetFuzz::GuardsOn())
			UnitMessageGuard::Install();         // own bytes only: 5 bytes at 0x45485F before the dispatcher's switch, 7 at 0x49D270 and 8 at 0x49D3FA in the receiver of shots (disjoint from WeaponFiredExt 0x49D27E, EngineLimits 0x49D2BE/0x49D4B5, UnitIdentity 0x49D42A), 11 at 0x486CCF in ApplyUnitDeath (disjoint from TransportedExplosions 0x486D55 and StaleAttackerGuard 0x486D7A), the rel32 of the calls at 0x48BA00 and 0x48B497 (the target's entry 0x4861D0 stays UnitIdentity's and unitrotate's)
#ifdef TADR_DEBUG_PIPE
		DebugPipeServer::Start();            // input hooks: the exe's and tdraw's imports, and 0x4C2610 (call ds:[0x4FC2E4])
#endif

	}
	if(reason==DLL_PROCESS_DETACH)
	{
		AlliedProjectileCollision::Shutdown();
		EngineLimits::Uninstall();
#ifdef TADR_DEBUG_PIPE
		DebugPipeServer::Stop();
#endif
#if PLAYER_MUTE_ENABLE
		PlayerMute::Shutdown();
#endif
		ChatLayout::Shutdown();
		ChatPosition::Shutdown();
#if LUA_ENABLE
		FloatingHud::Shutdown();
#endif
#if HEALTH_BAR_COLORS_ENABLE
		HealthBarColors::Shutdown();
#endif
#if NANOFRAME_NO_LOS_ENABLE
		NanoframeNoLos::Shutdown();
#endif
		UnitMessageGuard::Shutdown();
		UnitStateGuard::Shutdown();
#if BALLISTIC_DIVZERO_GUARD_ENABLE
		BallisticDivZeroGuard::Shutdown();
#endif
#if COMMANDER_INITIAL_SYNC_ENABLE
		CommanderInitialSync::Shutdown();
#endif
		SavedGameLoad::Shutdown();
		NetTransportGuard::Shutdown();
#if COB_STATICS_ZERO_ENABLE
		CobStatics::Shutdown();
#endif
#if TNT_GUARD_ENABLE
		TntGuard::Shutdown();
#endif
		PaletteGuard::Shutdown();
		ListGuard::Shutdown();
		FontGuard::Shutdown();
		SoundGuard::Shutdown();
		PictureGuard::Shutdown();
		ModelGuard::Shutdown();
		SpriteGuard::Shutdown();
		ArchiveGuard::Shutdown();
#if TDF_GUARD_ENABLE
		TranslationGuard::Shutdown();
		DataGuard::Shutdown();
		GuiGuard::Shutdown();
		MissionGuard::Shutdown();
		AiProfileGuard::Shutdown();
		UnitGuard::Shutdown();
		FeatureGuard::Shutdown();
		WeaponGuard::Shutdown();
		PathGuard::Shutdown();
		MapGuard::Shutdown();
		TdfGuard::Shutdown();
#endif
#if GUARD_STANDING_ORDERS_ENABLE
		GuardStandingOrders::Shutdown();
#endif
#if STALE_ATTACKER_GUARD_ENABLE
		StaleAttackerGuard::Shutdown();
#endif
		PlayerInfoGuard::Shutdown();
		FactoryPrequeue::Shutdown();

#if VTOL_PICKUP_CONTENTION_FIX_ENABLE
		VtolPickupContentionFix::Shutdown();
#endif
#if TRANSPORT_QUEUE_CAPACITY_ENABLE
		TransportQueueCapacity::Shutdown();
#endif
#if LOADED_VTOL_STOP_FIX_ENABLE
		LoadedVtolStopFix::Shutdown();
#endif
#if TRANSPORT_UNLOAD_ORIENTATION_FIX_ENABLE
		TransportUnloadOrientationFix::Shutdown();
#endif
#if FACTORY_EXIT_DEPTH_ENABLE
		FactoryExitDepth::Shutdown();
#endif
		FactoryPadFacing::Shutdown();
#if MULTI_TRANSPORT_ORDERS_ENABLE
		MultiTransportOrders::Shutdown();
#endif
#if FACTORY_CONTROL_ENABLE
		FactoryControl::Shutdown();
#endif
		ReloadBars::Shutdown();
		UnitStatusCounters::Shutdown();
#if REPAIR_HEALTH_SYNC_ENABLE
		RepairHealthSync::Shutdown();
#endif
#if ALLIED_BUILD_QUEUE_ENABLE
		AlliedBuildQueueSync::Shutdown();
#endif
		ShadingFix::Shutdown();
		TeamColorNanolathe::Shutdown();
#if HARDWARE_RENDERER_ENABLE
		FastProjectiles::Shutdown();
		FastParticles::Shutdown();
#endif
		ZeroDamageMapWeapons::Shutdown();
#if HARDWARE_RENDERER_ENABLE
		ModelRenderer::Shutdown();
#endif
#if SHARE_ABUSE_GUARD
		ShareGuard::Shutdown();
#endif
#if SHARE_PERCENT_ENABLE
		SharePercent::Shutdown();
#endif
#if PATROL_RECLAIM_THRESHOLD_ENABLE
		PatrolReclaimThreshold::Shutdown();
#endif
#if SHARE_SPLIT_ENABLE
		ShareSplit::Shutdown();
#endif
#if GIVE_COMMANDS_ENABLE
		GiveCommands::Shutdown();
#endif
#if RECLAIM_ASSIST_ENABLE
		ReclaimAssist::Shutdown();
#endif
		ShareUnitSettings::Shutdown();
		UnitIdentity::Shutdown();
#if TDRAW_EXTENDED_WEAPON_IDS || EXTRA_WEAPONS_ENABLE
		WeaponFiredExt::Shutdown();
#endif
#if TDRAW_EXTENDED_WEAPON_IDS
		WeaponIdOverflow::Shutdown();
#endif
#if REPAIR_RATE_FIX_ENABLE
		RepairRateFix::Shutdown();
#endif
#if SELFHEAL_RATE_ENABLE
		SelfHealRate::Shutdown();
#endif
#if ARENA_CAPACITY_FIX_ENABLE
		ArenaCapacityFix::Shutdown();
#endif
#if EXTRA_WEAPONS_ENABLE
		ExtraWeapons::Shutdown();
#endif
#if FAST_PATHFINDER_ENABLE
		Pathfinder::Shutdown();
#endif
#if FAST_SIMULATION_ENABLE
		TargetCandidates::Shutdown();
		ParticleWalk::Shutdown();
		ExactFpu::Shutdown();
#endif
#if COB_INTERPRETER_ENABLE
		CobInterpreter::Shutdown();
#endif
		BuildWeaponSlotGuard::Shutdown();
		GroundToAirGuard::Shutdown();
		VtolRepairBeamFix::Shutdown();
#if TRANSPORT_ANIMATIONS_ENABLE
		TransportAnimations::Shutdown();
#endif
		/* KillTimer(NULL, Timer);
		KillTimer(NULL, DetectTimer); */
		AddtionReleaseAfterDDraw ( );
		AddtionRelease ( );

		IDDrawSurface::OutptTxt ("Uninstall Limit Crack");
		delete NowCrackLimit;

		delete FixTABug;

		delete MyConfig;

		IDDrawSurface::OutptTxt ("Release AddtionRoutine_CircleSelect");



#if HARDWARE_RENDERER_ENABLE
		OwnedBackend::Detach();
#else
		FreeLibrary(SDDraw);
#endif
		ShutdownLocalFileMap();
		ShutDownTAHookFileMap();
	}

#if HARDWARE_RENDERER_ENABLE
	if (reason == DLL_THREAD_ATTACH || reason == DLL_THREAD_DETACH)
		OwnedBackend::ThreadEvent(reason);
#endif

	return 1;
}
//---------------------------------------------------------------------------

HRESULT WINAPI DirectDrawCreate(GUID FAR *lpGUID, LPDIRECTDRAW FAR *lplpDD, IUnknown FAR *pUnkOuter)
{
	EngineLimits::AbortIfInstallFailed();
	AlliedProjectileCollision::AbortIfInstallFailed();
	IDDrawSurface::OutptTxt("DirectDrawCreate");
#if !HARDWARE_RENDERER_ENABLE
	if(SDDraw == NULL)
	{
		SDDraw = LoadLibrary("ddraw.dll");
		SetupFileMap();
		DataShare = reinterpret_cast<DataSharePTR>(pMapView);
	}
#endif

	DirectDrawCreateProc Proc;
#if HARDWARE_RENDERER_ENABLE
	Proc = (DirectDrawCreateProc)OwnedBackend::Entry("DirectDrawCreate");
#else
	Proc = (DirectDrawCreateProc) GetProcAddress(SDDraw, "DirectDrawCreate");
#endif
	HRESULT Result = Proc(lpGUID, lplpDD, pUnkOuter);

	IDDraw *DClass = new IDDraw(*lplpDD, Windowed);
	*lplpDD = (IDirectDraw*)DClass;

	IDDrawSurface::OutptTxt("returning from DirectDrawCreate");
	Windowed = false;

	return Result;
}

//---------------------------------------------------------------------------
bool SetupFileMap()
{
	bool bExists;

	//create the mapping to the file
	hMemMap = CreateFileMapping((HANDLE)0xFFFFFFFF,
		NULL,
		PAGE_READWRITE,
		0,
		sizeof(DataShare_),
		"TADemo-MKChat");

	//see weather this is the first time this file has been mapped to
	bExists = (GetLastError() == ERROR_ALREADY_EXISTS);

	//Map a view into the Mapped file
	pMapView = MapViewOfFile(hMemMap,
		FILE_MAP_ALL_ACCESS,
		0,
		0,
		sizeof(DataShare_));


	if (!bExists)
	{
		//if it is the first time this map has been made,
		//set all the members of our struct to NULL
		memset (reinterpret_cast<DataSharePTR>(pMapView), NULL, sizeof(DataShare_));
	}

	return true;
}

bool SetupLocalFileMap()
{
	bool bExists;
	LocalhMemMap = CreateFileMapping((HANDLE)0xFFFFFFFF,
		NULL,
		PAGE_READWRITE,
		0,
		sizeof(LocalShare_),
		"TAOverlayShare");

	bExists = (GetLastError() == ERROR_ALREADY_EXISTS);
	LocalpMapView = MapViewOfFile(LocalhMemMap,
		FILE_MAP_ALL_ACCESS,
		0,
		0,
		sizeof(LocalShare_));

	if(!LocalpMapView)
		IDDrawSurface::OutptTxt("Error creating shared lmap");


	if (!bExists)
	{
		memset (reinterpret_cast<LocalSharePTR>(LocalpMapView), NULL, sizeof(LocalShare_));
	}
	return true;
}

void ShutdownFileMap()
{
	//cleanup
	if(pMapView!=NULL)
		UnmapViewOfFile(pMapView);

	if(hMemMap != NULL)
		CloseHandle(hMemMap);
}

void ShutdownLocalFileMap()
{
	//cleanup
	if(LocalpMapView!=NULL)
		UnmapViewOfFile(LocalpMapView);

	if(LocalhMemMap != NULL)
		CloseHandle(LocalhMemMap);
}

void SetupTAHookFileMap()
{
	//initiate a tahook filmap so the recorder detects tahook running
	bool bExists;
	TAHookhMemMap = CreateFileMapping((HANDLE)0xFFFFFFFF,
		NULL,
		PAGE_READWRITE,
		0,
		6084,  //correct size so tahook doesnt krash if yank is running it
		"GlobalMap");

	bExists = (GetLastError() == ERROR_ALREADY_EXISTS);
	TAHookpMapView = MapViewOfFile(TAHookhMemMap,
		FILE_MAP_ALL_ACCESS,
		0,
		0,
		6084);
	if (!bExists)
	{
		//memset (TAHookpMapView, NULL, 6084);
	}
}

void ShutDownTAHookFileMap()
{
	//cleanup
	if(TAHookpMapView!=NULL)
		UnmapViewOfFile(TAHookpMapView);

	if(TAHookhMemMap != NULL)
		CloseHandle(TAHookhMemMap);
}

void EnableSound()
{
	//primary buffer
	int adress = 0x4011;
	WriteProcessMemory(GetCurrentProcess(), (void*)0x4CEFE2, &adress, 4, NULL);

	//secondary buffer
	adress = 0x4092;
	WriteProcessMemory(GetCurrentProcess(), (void*)0x4CF3CF, &adress, 4, NULL);
}

/*
int WINAPI VidMemLargestFree(LPVOID arg1)
{
VidMemLargestFreeProc Proc;
Proc = (VidMemLargestFreeProc)GetProcAddress(SDDraw, "VidMemLargestFree");
return Proc(arg1);
}

int WINAPI VidMemAmountFree(LPVOID arg1)
{
VidMemAmountFreeProc Proc;
Proc = (VidMemAmountFreeProc)GetProcAddress(SDDraw, "VidMemAmountFree");
return Proc(arg1);
}

int WINAPI VidMemFini(LPVOID arg1)
{
VidMemFiniProc Proc;
Proc = (VidMemFiniProc)GetProcAddress(SDDraw, "VidMemFini");
return Proc(arg1);
}

int WINAPI VidMemFree(LPVOID arg1, LPVOID arg2)
{
VidMemFreeProc Proc;
Proc = (VidMemFreeProc)GetProcAddress(SDDraw, "VidMemFree");
return Proc(arg1, arg2);
}

int WINAPI VidMemAlloc(LPVOID arg1, LPVOID arg2, LPVOID arg3)
{
VidMemAllocProc Proc;
Proc = (VidMemAllocProc)GetProcAddress(SDDraw, "VidMemAlloc");
return Proc(arg1, arg2, arg3);
}

int WINAPI VidMemInit(LPVOID arg1, LPVOID arg2, LPVOID arg3, LPVOID arg4, LPVOID arg5)
{
VidMemInitProc Proc;
Proc = (VidMemInitProc)GetProcAddress(SDDraw, "VidMemInit");
return Proc(arg1, arg2, arg3, arg4, arg5);
}        */

FARPROC WINAPI GetAddress(PCSTR pszProcName)
{
	FARPROC fpAddress;

#if HARDWARE_RENDERER_ENABLE
	fpAddress = OwnedBackend::Entry(pszProcName);
#else
	fpAddress = GetProcAddress ( SDDraw, pszProcName);
#endif

	return fpAddress;
}

ALCDECL AheadLib_AcquireDDThreadLock(void)
{
	GetAddress("AcquireDDThreadLock");
	__asm JMP EAX;
}
////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////



////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
// 导出函数
ALCDECL AheadLib_CompleteCreateSysmemSurface(void)
{
	GetAddress("CompleteCreateSysmemSurface");
	__asm JMP EAX;
}
////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////



////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
// 导出函数
ALCDECL AheadLib_D3DParseUnknownCommand(void)
{
	GetAddress("D3DParseUnknownCommand");
	__asm JMP EAX;
}
////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////



////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
// 导出函数
ALCDECL AheadLib_DDGetAttachedSurfaceLcl(void)
{
	GetAddress("DDGetAttachedSurfaceLcl");
	__asm JMP EAX;
}
////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////



////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
// 导出函数
ALCDECL AheadLib_DDInternalLock(void)
{
	GetAddress("DDInternalLock");
	__asm JMP EAX;
}
////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////



////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
// 导出函数
ALCDECL AheadLib_DDInternalUnlock(void)
{
	GetAddress("DDInternalUnlock");
	__asm JMP EAX;
}
////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////



////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
// 导出函数
ALCDECL AheadLib_DSoundHelp(void)
{
	GetAddress("DSoundHelp");
	__asm JMP EAX;
}
////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////



////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
// 导出函数
ALCDECL AheadLib_DirectDrawCreateClipper(void)
{
	GetAddress("DirectDrawCreateClipper");
	__asm JMP EAX;
}
////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////



////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
// 导出函数
ALCDECL AheadLib_DirectDrawCreateEx(void)
{
	GetAddress("DirectDrawCreateEx");
	__asm JMP EAX;
}
////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////



////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
// 导出函数
ALCDECL AheadLib_DirectDrawEnumerateA(void)
{
	GetAddress("DirectDrawEnumerateA");
	__asm JMP EAX;
}
////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////



////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
// 导出函数
ALCDECL AheadLib_DirectDrawEnumerateExA(void)
{
	GetAddress("DirectDrawEnumerateExA");
	__asm JMP EAX;
}
////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////



////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
// 导出函数
ALCDECL AheadLib_DirectDrawEnumerateExW(void)
{
	GetAddress("DirectDrawEnumerateExW");
	__asm JMP EAX;
}
////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////



////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
// 导出函数
ALCDECL AheadLib_DirectDrawEnumerateW(void)
{
	GetAddress("DirectDrawEnumerateW");
	__asm JMP EAX;
}
////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////



////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
// 导出函数
ALCDECL AheadLib_DllCanUnloadNow(void)
{
	GetAddress("DllCanUnloadNow");
	__asm JMP EAX;
}
////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////



////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
// 导出函数
ALCDECL AheadLib_DllGetClassObject(void)
{
	GetAddress("DllGetClassObject");
	__asm JMP EAX;
}
////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////



////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
// 导出函数
ALCDECL AheadLib_GetDDSurfaceLocal(void)
{
	GetAddress("GetDDSurfaceLocal");
	__asm JMP EAX;
}
////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////



////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
// 导出函数
ALCDECL AheadLib_GetOLEThunkData(void)
{
	GetAddress("GetOLEThunkData");
	__asm JMP EAX;
}
////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////



////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
// 导出函数
ALCDECL AheadLib_GetSurfaceFromDC(void)
{
	GetAddress("GetSurfaceFromDC");
	__asm JMP EAX;
}
////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////



////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
// 导出函数
ALCDECL AheadLib_RegisterSpecialCase(void)
{
	GetAddress("RegisterSpecialCase");
	__asm JMP EAX;
}
////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////



////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
// 导出函数
ALCDECL AheadLib_ReleaseDDThreadLock(void)
{
	GetAddress("ReleaseDDThreadLock");
	__asm JMP EAX;
}
////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////



////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
// 导出函数
ALCDECL AheadLib_SetAppCompatData(void)
{
	GetAddress("SetAppCompatData");
	__asm JMP EAX;
}
////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
