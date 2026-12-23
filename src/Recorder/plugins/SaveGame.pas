unit SaveGame;

interface
uses
  PluginEngine,
  Classes,
  TA_MemoryStructures;

// -----------------------------------------------------------------------------

const
  State_SaveGame : boolean = true;

function GetPlugin : TPluginData;

// -----------------------------------------------------------------------------

Procedure OnInstallSaveGame;
Procedure OnUninstallSaveGame;

// -----------------------------------------------------------------------------

procedure SaveGame_SaveAdditionHook;
procedure SaveGame_LoadAdditionHook;
procedure SaveGame_LoadNoScriptsFix;

implementation
uses
  TA_MemoryConstants,
  TA_MemoryLocations,
  TA_FunctionsU,
  ExtensionsMem,
  COB_Extensions;

Procedure OnInstallSaveGame;
begin
end;

Procedure OnUninstallSaveGame;
begin
end;

function GetPlugin : TPluginData;
begin
  if IsTAVersion31 and State_SaveGame then
  begin
    Result := TPluginData.create( False, 'SaveGame Plugin',
                                  State_SaveGame,
                                  @OnInstallSaveGame,
                                  @OnUninstallSaveGame );

    Result.MakeRelativeJmp( State_SaveGame,
                            'Save TADR structures to SAV file',
                            @SaveGame_SaveAdditionHook,
                            $00432A38, 0 );

    Result.MakeRelativeJmp( State_SaveGame,
                            'Load TADR structures from SAV file',
                            @SaveGame_LoadAdditionHook,
                            $0043267D, 1 );
                            
                             {
    Result.MakeRelativeJmp( State_SaveGame,
                            'Load game fix for units with no scripts',
                            @SaveGame_LoadNoScriptsFix,
                            $004875F9, 1 );
                             }
  end else
    Result := nil;
end;

procedure SaveGame_SaveAddition(HAPIBANK: Pointer); stdcall;
var
  Stream: TMemoryStream;
begin
  if TAData.GUICallbackState = gsPlaying then
  begin
    HAPIBANK_OpenAccount(nil, nil, HAPIBANK, PAnsiChar('TADR Extensions'));
    HAPIBANK_AccessSafeDeposit(nil, nil, HAPIBANK, PAnsiChar('UnitsSharedData'));
    HAPIBANK_WriteBinData(nil, nil, HAPIBANK, 1024, @UnitsSharedData[0]);

    if not UnitSearchResults.IsVoid then
    begin
      Stream := TMemoryStream.Create;
      try
        UnitSearchResults.SaveToStream(Stream);
        Stream.Position := 0;
        HAPIBANK_AccessSafeDeposit(nil, nil, HAPIBANK, PAnsiChar('UnitSearch')) ;
        HAPIBANK_WriteBinData(nil, nil, HAPIBANK, Stream.Size, Stream.Memory);
      finally
        Stream.Free;
      end;
    end;

    if not SpawnedMinions.IsVoid then
    begin
      Stream := TMemoryStream.Create;
      try
        SpawnedMinions.SaveToStream(Stream);
        Stream.Position := 0;
        HAPIBANK_AccessSafeDeposit(nil, nil, HAPIBANK, PAnsiChar('SpawnedMinions'));
        HAPIBANK_WriteBinData(nil, nil, HAPIBANK, Stream.Size, Stream.Memory);
      finally
        Stream.Free;
      end;
    end;
  end;
end;

procedure SaveGame_SaveAdditionHook;
asm
  pushAD
  lea     ecx, [esp+24h]
  push    ecx
  call    SaveGame_SaveAddition
  popAD
  mov     eax, [TADynMemStructPtr]
  push $00432A3D
  call PatchNJump;
end;

procedure SaveGame_LoadAddition(HAPIBANK: Pointer); stdcall;
var
  Stream: TMemoryStream;
  StreamSize: Integer;
begin
  if HAPIBANK_OpenAccount(nil, nil, HAPIBANK, PAnsiChar('TADR Extensions')) then
  begin
    if HAPIBANK_AccessSafeDeposit(nil, nil, HAPIBANK, PAnsiChar('UnitsSharedData')) then
      HAPIBANK_ReadBinData(nil, nil, HAPIBANK, 1024, @UnitsSharedData[0]);


    if HAPIBANK_AccessSafeDeposit(nil, nil, HAPIBANK, PAnsiChar('UnitSearch')) then
    begin
      Stream := TMemoryStream.Create;
      try
        StreamSize := HAPIBANK_GetItemSize(nil, nil, HAPIBANK);
        if StreamSize > 0 then
        begin
          Stream.SetSize(StreamSize);
          HAPIBANK_ReadBinData(nil, nil, HAPIBANK, StreamSize, Stream.Memory);
          Stream.Position := 0;
          if not UnitSearchResults.IsVoid then
            UnitSearchResults.LoadFromStream(Stream);
        end;
      finally
        Stream.Free;
      end;
    end;

    if HAPIBANK_AccessSafeDeposit(nil, nil, HAPIBANK, PAnsiChar('SpawnedMinions')) then
    begin
      Stream := TMemoryStream.Create;
      try
        StreamSize := HAPIBANK_GetItemSize(nil, nil, HAPIBANK);
        if StreamSize > 0 then
        begin
          Stream.SetSize(StreamSize);
          HAPIBANK_ReadBinData(nil, nil, HAPIBANK, StreamSize, Stream.Memory);
          Stream.Position := 0;
          if not SpawnedMinions.IsVoid then
            SpawnedMinions.LoadFromStream(Stream);
        end;
      finally
        Stream.Free;
      end;
    end;
  end;
end;

procedure SaveGame_LoadAdditionHook;
asm
  pushAD
  push    esi
  call    SaveGame_LoadAddition
  popAD
  mov     edx, [TADynMemStructPtr]
  push $00432683
  call PatchNJump;
end;

procedure SaveGame_LoadNoScriptsFix;
label
  AvoidLoad;
asm
  mov     ecx, [esi+TUnitStruct.p_UnitScriptsData]
  test    ecx, ecx
  jz      AvoidLoad
  push $004875FF
  call PatchNJump;
AvoidLoad:
  push $00487605
  call PatchNJump;
end;

end.