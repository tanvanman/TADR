library dplayx;

uses
  ListsU in 'ListsU.pas',
  InitCode in 'InitCode.pas',
  InitCode_CoreExePatching in 'InitCode_CoreExePatching.pas',
  LOS_extensions in 'plugins\LOS_extensions.pas',
  LOS_GUIText in 'plugins\LOS_GUIText.pas',
  LOS_Radar in 'plugins\LOS_Radar.pas',
  PluginEngine in 'PluginEngine.pas',
  Plugins in 'Plugins.pas',
  SpeedHack in 'plugins\SpeedHack.pas',
  MultiAILimit in 'plugins\MultiAILimit.pas',
  TA_MemoryLocations in 'TAMem\TA_MemoryLocations.pas',
  logging in 'logging.pas',
  packet_old in 'packet_old.pas',
  textdata in 'textdata.pas',
  MemMappedDataStructure in 'MemMappedDataStructure.pas',
  DPLobbyWrapper in 'DPLobbyWrapper.pas',
  TADemoConsts in 'TADemoConsts.pas',
  Dplayx_exports in 'Dplayx_exports.pas',
  TAMemManipulations in 'TAMem\TAMemManipulations.pas',
  uDebug in 'uDebug.pas',
  TA_NetworkingMessages in 'netmsgHandling\TA_NetworkingMessages.pas',
  TextFileU in 'TextFileU.pas',
  PacketBufferU in 'packets\PacketBufferU.pas',
  DPlay in 'DPlay.pas',
  DPLobby in 'DPLobby.pas',
  log2 in 'log2.pas',
  PlayerDataU in 'PlayerDataU.pas',
  CommandHandlerU in 'CommandHandlerU.pas',
  idplay in 'idplay.pas',
  PluginCommandHandlerU in 'plugins\PluginCommandHandlerU.pas',
  InputHook in 'plugins\InputHook.pas',
  threadlogging in 'threadlogging.pas',
  LOS_MiniMapUnits in 'plugins\LOS_MiniMapUnits.pas',
  LOS_UpdateTables in 'plugins\LOS_UpdateTables.pas',
  COB_extensions in 'plugins\COB_extensions.pas',
  LOS_PlayerSeeUnit in 'plugins\LOS_PlayerSeeUnit.pas',
  PauseLock in 'plugins\PauseLock.pas',
  UnitLimit in 'plugins\UnitLimit.pas',
  TA_FunctionsU in 'TAMem\TA_FunctionsU.pas',
  LOS_AllyPlayer in 'plugins\LOS_AllyPlayer.pas',
  ErrorLog_ExtraData in 'plugins\ErrorLog_ExtraData.pas',
  Thread_marshaller in 'plugins\Thread_marshaller.pas',
  IniOptions in 'plugins\IniOptions.pas',
  ModsList in 'ModsList.pas',
  statslogging in 'statslogging.pas',
  Colors in 'plugins\Colors.pas',
  TA_MemoryStructures in 'TAMem\TA_MemoryStructures.pas',
  TA_MemoryConstants in 'TAMem\TA_MemoryConstants.pas',
  StopWatch in 'StopWatch.pas';

// --- units that arrived with 5e08c76 (3.9.2.437) and are NOT in the shipped 416 ---
// De-linked to restore the 416 feature set. Each contributes string literals that
// are absent from the shipped 3.9.2.416 binary; removing them takes the literal
// delta from 41 to 16. Registration is also switched off in Plugins.pas by
// {$DEFINE FeatureSet416}, but THESE lines are what actually keeps the code out of
// the image - a .dpr uses clause forces linkage regardless of registration.
//
//  Builders in 'plugins\Builders.pas',
//  KeyboardHook in 'plugins\KeyboardHook.pas',
//  ConsoleTimer in 'ConsoleTimer.pas',
//  HighTrajectory in 'plugins\HighTrajectory.pas',
//  BattleRoomScroll in 'plugins\BattleRoomScroll.pas',
//  AimPrimary in 'plugins\AimPrimary.pas',
//  RegPathFix in 'plugins\RegPathFix.pas',
//  HighTrajectory_GetWeaps in 'plugins\HighTrajectory_GetWeaps.pas',
//  HealthBarMod in 'plugins\HealthBarMod.pas',
//  ResurrectPatrol in 'plugins\ResurrectPatrol.pas';

// Generated from version.rc.in by build_recorder.ps1.
{$R version.res}

begin
end.






