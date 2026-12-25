{
  PeerCheatAnnouncement (MemMappedDataStructure.pas) test driver.

  Covers the re-labelling introduced 2026-08-22: a peer reporting Cheat_Invisible
  is reporting an OUTDATED RECORDER, not a cheat.  The bit is the only signature
  available - the recorder-to-recorder protocol carries no version field - so the
  exact bit combinations matter, and getting them wrong either accuses innocent
  un-updated players of cheating or silently swallows a real detection.

  The cases that matter:
    - invisible ALONE          -> outdated recorder, no accusation
    - invisible + other bits   -> the other bits ARE announced, plus the note
    - other bits only          -> unchanged wording
    - nothing set              -> say nothing at all
}
program cheatmsgtest;
{$APPTYPE CONSOLE}
uses
  SysUtils,
  MemMappedDataStructure;

var
  Failures: Integer = 0;

procedure Check(const Name, Got, Want: string);
begin
  if Got = Want then
    WriteLn('  ok    ', Name)
  else
    begin
    WriteLn('  FAIL  ', Name);
    WriteLn('        got  "', Got, '"');
    WriteLn('        want "', Want, '"');
    Inc(Failures);
    end;
end;

procedure CheckContains(const Name, Got, Needle: string; Want: Boolean);
var
  Has: Boolean;
begin
  Has := Pos(Needle, Got) > 0;
  if Has = Want then
    WriteLn('  ok    ', Name)
  else
    begin
    WriteLn('  FAIL  ', Name, '  ("', Needle, '" present=', Has, ', wanted ', Want, ')');
    WriteLn('        got  "', Got, '"');
    Inc(Failures);
    end;
end;

const
  P = 'SomePlayer';
var
  s: string;
begin
  WriteLn('PeerCheatAnnouncement');

  { 1. nothing set - no chat line at all }
  Check('no bits -> silent', PeerCheatAnnouncement(P, 0), '');

  { 2. invisible alone - the outdated-recorder case, the whole point of this }
  s := PeerCheatAnnouncement(P, Cheat_Invisible);
  Check('invisible alone', s, P + ' has an outdated tplayx.dll (please update)');
  CheckContains('invisible alone does NOT accuse', s, 'cheats enabled', False);
  CheckContains('invisible alone never says "invisible"', s, 'invisible', False);

  { 3. a real cheat bit on its own - wording must be unchanged }
  Check('other bit alone',
        PeerCheatAnnouncement(P, Cheat_LosRadar),
        P + ' has cheats enabled: los&radar');

  { 4. invisible PLUS a real bit - the real one must still be announced }
  s := PeerCheatAnnouncement(P, Cheat_Invisible or Cheat_LosRadar);
  CheckContains('mixed still announces the real bit', s, 'los&radar', True);
  CheckContains('mixed still flags outdated', s, 'outdated tplayx.dll', True);
  CheckContains('mixed does not leak "invisible"', s, 'invisible', False);

  { 5. several real bits alongside invisible }
  s := PeerCheatAnnouncement(P, Cheat_Invisible or Cheat_LosRadar or Cheat_ExtraDamage);
  CheckContains('multi: los&radar kept', s, 'los&radar', True);
  CheckContains('multi: extra damage kept', s, 'extra damage', True);
  CheckContains('multi: outdated noted', s, 'outdated tplayx.dll', True);

  { 6. every non-invisible bit must survive re-labelling untouched }
  Check('all bits except invisible unchanged',
        PeerCheatAnnouncement(P, not Cheat_Invisible),
        P + ' has cheats enabled: ' + ListCheats(not Cheat_Invisible));

  { 7. ListCheats itself must be untouched - the .tad/corpus vocabulary }
  Check('ListCheats(invisible) unchanged', ListCheats(Cheat_Invisible), 'invisible');

  WriteLn;
  if Failures = 0 then
    WriteLn('ALL PASS')
  else
    WriteLn(Failures, ' FAILURE(S)');
  ExitCode := Failures;
end.
