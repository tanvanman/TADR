unit TAMemManipulations;

interface
uses
  sysutils,
  windows, Messages,
  Classes,
  MemMappedDataStructure;

type
  TCheatType = (ctMemory, ctProcesses);

type
  TEnumWindowsThread = class(TThread)
  protected
    procedure Execute; override;
  end;

type
  TCheckMemoryCheats = class(TThread)
  protected
    procedure Execute; override;
  end;

function TestByte( p : longword; b : byte) : Boolean; overload;
function TestByte( p : longword; b : byte; var failvalue : byte) : Boolean; overload;

function TestBytes( p : longword;
                    ExpectedData : PByteArray; len : integer;
                    var FailIndex : integer; var failvalue : byte) : Boolean;

procedure SetByte( p : pointer; data : Byte ); overload;
procedure SetByte( p : longword; data : Byte ); overload;
procedure SetWord( p : pointer; data : Word ); overload;
procedure SetWord( p : longword; data : Word ); overload;
procedure SetLongword( p : pointer; data : longword); overload;
procedure SetLongword( p : longword; data : longword); overload;

procedure CheckForCheats(CheatType: TCheatType);

implementation
uses
  idplay;

var
  ProhibitedFound: Boolean;

function TestByte(p : cardinal;b : byte) : Boolean;
begin
result:= IsBadReadPtr(Pbyte(p),1) or (Pbyte(p)^ = b);
end;

function TestByte( p : longword; b : byte; var FailValue : byte) : Boolean; overload;
begin
if not IsBadReadPtr(Pbyte(p),1) then
  begin
  FailValue := Pbyte(p)^;
  result := (FailValue = b);
  end
else
  begin
  result := false;
  failvalue := not b;
  end;
end;

function TestBytes( p : longword;
                    ExpectedData : PByteArray; len : integer;
                    var FailIndex : integer; var failvalue : byte) : Boolean;
var
  i : integer;
begin
for i := 0 to len -1 do
  begin
  if not TestByte( p, ExpectedData[i], FailValue) then
    begin
    FailIndex := i;
    result := false;
    exit;
    end;
  inc(p);  
  end;
FailIndex := -1;
failvalue := 0;
result := true;
end;

procedure SetByte( p : pointer; data : Byte );
begin
PByte(p)^ := data;
end;

procedure SetByte( p : longword; data : Byte );
begin
PByte(p)^ := data;
end;

procedure SetWord( p : pointer; data : Word );
begin
PWord(p)^ := data;
end;

procedure SetWord( p : longword; data : Word );
begin
PWord(p)^ := data;
end;

procedure SetLongword( p : pointer; data : longword);
begin
PLongword(p)^ := data;
end;

procedure SetLongword( p : longword; data : longword);
begin
PLongword(p)^ := data;
end;

procedure FindprohibitedProcesses;
var
  CheckThread: TEnumWindowsThread;
begin
  CheckThread:= TEnumWindowsThread.Create(False);
  CheckThread.FreeOnTerminate:= True;
end;

function EnumWindowsProc(Wnd: HWND): BOOL; stdcall;
var
  Caption: Array [0..128] of Char;
  sCaption: String;
begin
  SendMessage(Wnd, WM_GETTEXT, Sizeof(Caption), integer(@Caption));
  sCaption:= Caption;

  if Pos('Total Annihilation Trainer', sCaption) <> 0 then
  begin
    ProhibitedFound:= True;
    Result:= False;
  end else
    Result:= True;
end;

procedure TEnumWindowsThread.Execute;
var
  Cheats: TTACheats;
begin
  Cheats:= 0;
  try
    ProhibitedFound:= False;
    try
      EnumWindows(@EnumWindowsProc, 0);
    except
    end;
  finally
    if ProhibitedFound then
      Cheats:= Cheat_ProhibitedTask;
    if GlobalDPlay <> nil then
      GlobalDPlay.OnFinishedCheatsCheck(Cheats);
  end;
end;

procedure FindMemoryCheats;
var
  CheckThread: TCheckMemoryCheats;
begin
  CheckThread:= TCheckMemoryCheats.Create(False);
  CheckThread.FreeOnTerminate:= True;
end;

{ Cheat_Invisible probe - two legitimate variants of the same code.

  TestByte reads LIVE PROCESS MEMORY, so it sees both a hex-edited TotalA.exe on
  disk AND the runtime patches dplayx.dll applies from the patch script embedded
  in its RCDATA resource. Mods have used both delivery mechanisms and several
  have switched from one to the other mid-life, so inspecting the exe on disk
  does not tell you what this will see.

  The cloak code at $4017DF-$401825 exists in exactly TWO forms across the whole
  TAF ecosystem:
    variant 0  stock Cavedog
    variant 1  the community "prevent 'init_cloaked' units from being cloaked
               until after being built" fix

  Verified 2026-08-22 byte-identical over all 70 bytes of that region in ProTA
  4.5 (hex-edited exe) and 4.8 (runtime), BTA 3.2 and TA Resurrected (runtime),
  Mayhem 10.92 (hex-edited) and 11.3.0 (runtime), and TA Zero 3.1 (hex-edited).
  Zero mismatches. Tool: tools/check_cheat_probe_collisions.py.

  Accepting only variant 0 - which is what this did until now - flagged every
  player of every one of those mods as running an invisibility cheat, forever:
  >=99.3% of ProTA games, ~676 transitions per game, the bit set ~64% of in-game
  time for every player. That one false positive is also the ONLY cheat bit ever
  observed to fire across 13,293 archived demos.

  All four bytes must match the SAME variant. Testing them independently would
  accept mixtures that neither the stock game nor any mod ever produces. }
const
  CloakProbeAddr : array [0..3] of longword =
    ($4017E7, $401805, $401808, $40181E);
  CloakProbeVariant : array [0..1, 0..3] of byte =
    (($0F, $67, $76, $D9),   // stock Cavedog
     ($75, $76, $64, $D9));  // 'init_cloaked' build-completion fix

function CloakCodeIsUnmodified : Boolean;
var
  v, i : integer;
  Matched : Boolean;
begin
Result := False;
for v := Low(CloakProbeVariant) to High(CloakProbeVariant) do
  begin
  Matched := True;
  for i := Low(CloakProbeAddr) to High(CloakProbeAddr) do
    if not TestByte( CloakProbeAddr[i], CloakProbeVariant[v][i] ) then
      begin
      Matched := False;
      break;
      end;
  if Matched then
    begin
    Result := True;
    exit;
    end;
  end;
end;


procedure TCheckMemoryCheats.Execute;
var
  Cheats: TTACheats;
begin
  Cheats:= 0;
  // here be magic numbers
  if not TestByte($489CF5,4) then
    Cheats:=Cheats or Cheat_Invulnerability;

  if not CloakCodeIsUnmodified then
    Cheats:=Cheats or Cheat_Invisible;

  if not TestByte($402AD9,1) or not TestByte($402AD9,1) or
     not TestByte($403EFF,1) or not TestByte($4041F5,1) or
     not TestByte($4142D2,1) or not TestByte($4146F3,1) then
    Cheats:=Cheats or Cheat_FastBuild;
  if not TestByte($4018BD,$d8) or not TestByte($4018D9,$d8) then
    Cheats:=Cheats or Cheat_FastBuild;

  if not TestByte($4018BD,$d8) or not TestByte($4018D9,$d8) then
    Cheats:=Cheats or Cheat_InfiniteResources;

  if not TestByte($484470,$7d) or not TestByte($4844A9,$0f) or
     not TestByte($466CCB,$0f) or not TestByte($466C38,$0f) or
     not TestByte($466D16,$75) or not TestByte($466E31,8) or
     not TestByte($48BC5E,$1e) then
    Cheats:=Cheats or Cheat_LosRadar;

  if not TestByte($457ACF,$74) then
    Cheats:=Cheats or Cheat_ControlMenu;

  if not TestByte($47D4C0,$0f) then
    Cheats:=Cheats or Cheat_BuildAnywhere;

  if not TestByte($404298,$8a) then
    Cheats:=Cheats or Cheat_InstantCapture;

  if not TestByte($43cf98,$91) then
    Cheats:=Cheats or Cheat_SpecialMove;

  if not TestByte($46704A,$31) or not TestByte($467041,$88) then
    Cheats:=Cheats or Cheat_JamAll;

  if not TestByte($499DE7,$c1) then
    Cheats:=Cheats or Cheat_ExtraDamage;

  if not TestByte($41BACD,$db) or not TestByte($41BACE,$81) or
     not TestByte($41BB37,$81) or not TestByte($41BB38,$86) then
   Cheats:= Cheats or Cheat_InstantBuild;

  if TestByte($401AC1,$90) and TestByte($401AC2,$90) and
     TestByte($401AC3,$90) and TestByte($401AC4,$90) and
     TestByte($401AC5,$90) and TestByte($401AC6,$90) then
   Cheats:= Cheats or Cheat_ResourcesFreeze;
  if TestByte($401AFE,$90) and TestByte($401AFF,$90) and
     TestByte($401B00,$90) and TestByte($401B01,$90) and
     TestByte($401B02,$90) and TestByte($401B03,$90) then
   Cheats:= Cheats or Cheat_ResourcesFreeze;

{if (PByte(Plongword($511de8)^+$37F2F)^ and (1 shl 1) ) <> 0 then
 result:= result or Cheat_DeveloperMode; }

  if (PByte(Plongword($511DE8)^+$37F2F)^ and (1 shl 7) ) <> 0 then
   Cheats:= Cheats or Cheat_DoubleShot;

  if GlobalDPlay <> nil then
    GlobalDPlay.OnFinishedCheatsCheck(Cheats);
end;

procedure CheckForCheats(CheatType: TCheatType);
begin
  case CheatType of
    ctMemory: FindMemoryCheats;
    ctProcesses : FindProhibitedProcesses;
  end;
end; {CheckForCheats}

end.
