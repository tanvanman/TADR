unit MemMappedDataStructure;

interface

const
 MemMapName = 'TADemo-MKChat';
 TAHookName = 'GlobalMap';
 TAHookSize = 6084;

type TTACheats = type longint;
const
  Cheat_Invulnerability : TTACheats = 1;
  Cheat_Invisible : TTACheats = 2;
  Cheat_FastBuild : TTACheats = 4;
  Cheat_InfiniteResources : TTACheats = 8;
  Cheat_LosRadar : TTACheats = $10;
  Cheat_ControlMenu : TTACheats = $20;
  Cheat_BuildAnywhere : TTACheats = $40;
  Cheat_InstantCapture : TTACheats = $80;
  Cheat_SpecialMove : TTACheats = $100;
  Cheat_JamAll : TTACheats = $200;
  Cheat_ExtraDamage : TTACheats = $400;
  Cheat_InstantBuild : TTACheats = $800;
  Cheat_ResourcesFreeze : TTACheats = $1000;
  //Cheat_DeveloperMode: TTACheats = $2000;
  Cheat_DoubleShot : TTACheats = $2000;
  Cheat_ProhibitedTask : TTACheats = $4000;

type
  PMKChatMem = ^MKChatMem;
  MKChatMem = record
    chat             : array [1..100] of char;
    NewData          : longint;
    { longword, NOT longint: fed from LastMsgTimeStamp (timeGetTime), which exceeds
      MaxInt after 24.9 days uptime - under -$R+ that store raised "Range check
      error" in PacketHandler. Same 4 bytes, so the layout shared with tdraw is
      unchanged. }
    deathtimes       : array [1..10] of longword;
    tastatus         : longint;
    playernames      : array [1..10,1..20] of char;
    incomeM          : array [1..10] of single;
    incomeE          : array [1..10] of single;
    totalM           : array [1..10] of single;
    totalE           : array [1..10] of single;
    playingDemo      : longint;
    allies           : array [1..10] of longint;
    yehaplayground   : array [1..10] of longint;
    storedM          : array [1..10] of single;
    storedE          : array [1..10] of single;
    storageM         : array [1..10] of single;
    storageE         : array [1..10] of single;
    ehaWarning       : longint;
    ehaOff           : longint;
    toAllies         : array [1..100] of char;
    toAlliesLength   : longint;
    fromAllies       : array [1..100] of char;
    fromAlliesLength : longint;
    mapX             : longint;
    mapY             : longint;
    otherMapX        : array [1..10] of longint;
    otherMapY        : array [1..10] of longint;
    F1Disable        : longint;
    commanderWarp    : longint;
    mapname          : array [1..100] of char;
    myCheats         : TTACheats;
    playerColors     : array [1..10] of longint;
    lockviewon       : longint;
    unitCount        : longword;
    ta3d             : longint;
  end;

Procedure OpenMemMap( var hMemMap : Cardinal; var chatview : PMKChatMem);
Procedure CloseMemMap( var hMemMap : Cardinal; var chatview : PMKChatMem);
function IsTAHookRunning : Boolean;

function ListCheats( cheats : TTACheats ) : string;

{ Chat line to announce a PEER's reported cheat bits, or '' for nothing to say.
  Handles the outdated-recorder case - see the implementation. }
function PeerCheatAnnouncement( const PlayerName : string;
                                cheats : TTACheats ) : string;
implementation
uses windows, SysUtils;


function ListCheats( cheats : TTACheats ) : string;

  function CheatEnabled( a : TTACheats ) : Boolean;
  begin
  Result := (cheats and a) = a;
  end;

  procedure AddCheatDescription(const s : string);
  begin
  if Result <> '' then
    Result := s+', '+Result
  else
    Result := s;
  end;

begin
Result := '';
if CheatEnabled(Cheat_Invulnerability) then
  AddCheatDescription('invulnerability');
if CheatEnabled(Cheat_Invisible) then
  AddCheatDescription('invisible');
if CheatEnabled(Cheat_FastBuild) then
  AddCheatDescription('fast build');
if CheatEnabled(Cheat_InfiniteResources) then
  AddCheatDescription('infinite resources');
if CheatEnabled(Cheat_LosRadar) then
  AddCheatDescription('los&radar');
if CheatEnabled(Cheat_ControlMenu) then
  AddCheatDescription('control menu');
if CheatEnabled(Cheat_BuildAnywhere) then
  AddCheatDescription('build anywhere');
if CheatEnabled(Cheat_InstantCapture) then
  AddCheatDescription('instant capture');
if CheatEnabled(Cheat_SpecialMove) then
  AddCheatDescription('special move');
if CheatEnabled(Cheat_JamAll) then
  AddCheatDescription('jam all' );
if CheatEnabled(Cheat_ExtraDamage) then
  AddCheatDescription('extra damage');
if CheatEnabled(Cheat_InstantBuild) then
  AddCheatDescription('instant build');
if CheatEnabled(Cheat_ResourcesFreeze) then
  AddCheatDescription('resources freeze');
{if CheatEnabled(Cheat_DeveloperMode) then
  AddCheatDescription('developer mode');}
if CheatEnabled(Cheat_DoubleShot) then
  AddCheatDescription('double shot');
if CheatEnabled(Cheat_ProhibitedTask) then
  AddCheatDescription('running cheat tools');
end;

{ A peer reporting Cheat_Invisible is reporting an OUTDATED RECORDER, not a cheat.

  Until 2026-08-22 the Cheat_Invisible probe accepted only stock Cavedog cloak code,
  so it fired permanently for every player of every mod carrying the community
  'init_cloaked' fix - ProTA, BTA, Mayhem, TA Zero and others. Our own detector no
  longer does that (see CloakCodeIsUnmodified), but a peer still running a pre-fix
  tplayx.dll keeps setting the bit and broadcasting it, and we would otherwise relay
  their false positive as a cheat accusation for the whole rollout window.

  The recorder-to-recorder protocol carries no version field, so an outdated peer
  cannot be identified directly - this bit IS the signature. That does mean a genuine
  invisibility cheat on a stock-cloak build is re-labelled as an outdated recorder;
  accepted deliberately, because the probe cannot tell the two apart (which is what
  made it a false positive in the first place) and accusing every un-updated player
  of cheating is the worse error. Nothing is lost forensically: the Rec2Rec broadcast
  and the .tad record still carry the raw bits, so the corpus is unaffected.

  Any OTHER bit is reported normally - only Cheat_Invisible is re-labelled. This is
  the peer path only; our own announcement is unchanged, because if our own probe
  sets this bit our recorder is by definition not outdated. }
function PeerCheatAnnouncement( const PlayerName : string;
                                cheats : TTACheats ) : string;
var
  OtherCheats : TTACheats;
  OtherText   : string;
begin
OtherCheats := cheats and not Cheat_Invisible;
OtherText   := ListCheats(OtherCheats);

if (cheats and Cheat_Invisible) = 0 then
  begin
  if OtherText <> '' then
    Result := PlayerName + ' has cheats enabled: ' + OtherText
  else
    Result := '';
  end
else if OtherText = '' then
  Result := PlayerName + ' has an outdated tplayx.dll (please update)'
else
  Result := PlayerName + ' has cheats enabled: ' + OtherText +
            ' (and an outdated tplayx.dll)';
end;

function IsTAHookRunning : boolean;
var
  hMemMap :thandle;
begin
hmemmap := CreateFileMapping ($ffffffff, nil, PAGE_READWRITE, 0, TAHookSize, TAHookName);
result := GetLastError = ERROR_ALREADY_EXISTS;
if hmemmap <> 0 then
  CloseHAndle (hmemmap);
end; 

Procedure OpenMemMap( var hMemMap : Cardinal; var chatview : PMKChatMem);
begin
hMemMap := CreateFileMapping($ffffffff,nil,PAGE_READWRITE,0,sizeof(MKChatMem),MemMapName );
if hMemMap = 0 then
  RaiseLastOSError;
chatview := MapViewOfFile(hMemMap,FILE_MAP_ALL_ACCESS,0,0,sizeof(MKChatMem));
if chatview = nil then
  RaiseLastOSError;
end;

Procedure CloseMemMap( var hMemMap : Cardinal; var chatview : PMKChatMem);
begin
if chatview <> nil then
  begin
  UnmapViewOfFile(chatview);
  chatview := NIL;
  end;
if hMemMap <> 0 then
  begin
  CloseHandle(hMemMap);
  hMemMap:= 0;
  end;
end;

end.
