unit Plugins;

{ FeatureSet416 - drop the features that arrived with 5e08c76 (3.9.2.437) so this
  build matches the feature set of the shipped 3.9.2.416 recorder.

  DEFINED ON THE COMMAND LINE (dcc32 -DFeatureSet416), not here, because it also
  gates code in IniOptions.pas - a compiler-directive define is scoped to the unit
  that declares it, so a local one would not reach another unit.

  Evidence: each affected unit contributes string literals that are absent from the
  shipped 416 binary (checked by extracting Delphi AnsiString constants from both
  images). Cross-checked against the unit list in 5e08c76:.../Dplayx.map - but that
  map is stale (it is the 2013-12-19 build's, carried forward unchanged), so it
  corroborates rather than proves. The string diff is the gate. }

{$IFNDEF FeatureSet416}
  {$DEFINE KeyboardHookPlugin}
  {$DEFINE ExtraPlugins}
  {$DEFINE HealthBarModPlugin}
  {$DEFINE RegPathFixPlugin}
{$ENDIF}

interface

// some code injects must occur before the exe's main has run
procedure Do_LoadTime_CodeInjections( OnMainRun : boolean );

Procedure UninstallCodeInjections;

implementation
uses
  PluginEngine,
  ErrorLog_ExtraData,
  Thread_marshaller,
  InputHook,
  SpeedHack,
  PauseLock,
  UnitLimit,
  MultiAILimit,
  {$IFDEF KeyboardHookPlugin}KeyboardHook,{$ENDIF}
  IniOptions,
  Colors,
  {$IFDEF RegPathFixPlugin}RegPathFix,{$ENDIF}
  {$IFDEF ExtraPlugins}
  Builders,
  AimPrimary,
  HighTrajectory,
  HighTrajectory_GetWeaps,
  ResurrectPatrol,
  {$ENDIF}
  {$IFDEF HealthBarModPlugin}HealthBarMod,{$ENDIF}
  COB_extensions,
  LOS_extensions;


procedure Do_LoadTime_CodeInjections( OnMainRun : boolean );
begin
// only register once
if OnMainRun then
  begin
  RegisterPlugin( ErrorLog_ExtraData.GetPlugin() );
  RegisterPlugin( Thread_marshaller.GetPlugin() );

  RegisterPlugin( IniOptions.GetPlugin() );
  {$IFDEF RegPathFixPlugin}RegisterPlugin( RegPathFix.GetPlugin() );{$ENDIF}
  RegisterPlugin( InputHook.GetPlugin() );
  RegisterPlugin( SpeedHack.GetPlugin() );
  RegisterPlugin( PauseLock.GetPlugin() );
  RegisterPlugin( UnitLimit.GetPlugin() );

  RegisterPlugin( LOS_extensions.GetPlugin() );
  RegisterPlugin( COB_extensions.GetPlugin() );
  RegisterPlugin( MultiAILimit.GetPlugin() );
  {$IFDEF KeyboardHookPlugin}RegisterPlugin( KeyboardHook.GetPlugin() );{$ENDIF}
  //RegisterPlugin( BattleRoomScroll.GetPlugin() );
  if IniSettings.Plugin_Colors then
    RegisterPlugin( Colors.GetPlugin() );

  {$IFDEF ExtraPlugins}
  RegisterPlugin( Builders.GetPlugin() );
  RegisterPlugin( AimPrimary.GetPlugin() );
  RegisterPlugin( HighTrajectory.GetPlugin() );
  RegisterPlugin( HighTrajectory_GetWeaps.GetPlugin() );
  //RegisterPlugin( ResurrectPatrol.GetPlugin() );
  {$ENDIF}

  {$IFDEF HealthBarModPlugin}
  if (IniSettings.Plugin_HBWidth <> -1) or
     (IniSettings.Plugin_HBHeight <> -1) or
     (IniSettings.Plugin_HBDynamicSize) then
    RegisterPlugin( HealthBarMod.GetPlugin() );
  {$ENDIF}

  end;
// Run the code injection engine
InstallPlugins( OnMainRun );
end;

Procedure UninstallCodeInjections;
begin
UnInstallPlugins;
end;

end.
