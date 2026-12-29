program taketest;
{ TakeHealth.pas rules, and the struct offsets GetTakeHealth depends on.
  Exit code = number of failures. Needs the full .dof switch set. }
{$APPTYPE CONSOLE}
uses
  TakeHealth, TA_MemoryStructures;

var
  Failures : Integer;

procedure Check( const What : string; Got, Want : Integer );
begin
if Got = Want then
  WriteLn( 'ok    ', What )
else
  begin
  WriteLn( 'FAIL  ', What, ': got ', Got, ' want ', Want );
  Inc( Failures );
  end;
end;

var
  U : PUnitStruct;
  D : PGameUnitfInfo;
begin
U := nil;
D := nil;
Check( 'sizeof unit',     SizeOf(TUnitStruct),              $118 );
Check( 'unit type',       Integer(@U^.nUnitCategoryID),     $A6 );
Check( 'unit def',        Integer(@U^.p_UnitDef),           $92 );
Check( 'unit health',     Integer(@U^.nHealth),             $108 );
Check( 'sizeof unit def', SizeOf(TGameUnitInfo),            $249 );
Check( 'def max health',  Integer(@D^.nMaxHP),              $1FA );

Check( 'synced, undamaged',            EstimateTakeHealth( 1334, 1334, 0 ),    1334 );
Check( 'finished, never synced',       EstimateTakeHealth( 0, 1334, 0 ),       1334 );
Check( 'partial at finish',            EstimateTakeHealth( 305, 1334, 0 ),     1334 );
Check( 'never synced, then hit',       EstimateTakeHealth( 0, 1334, 100 ),     1234 );
Check( 'synced, hit',                  EstimateTakeHealth( 1234, 1334, 100 ),  1234 );
Check( 'hit, repaired, synced',        EstimateTakeHealth( 1300, 1334, 900 ),  1300 );
Check( 'killed, never confirmed',      EstimateTakeHealth( 0, 1334, 1500 ),    0 );
Check( 'negative live health',         EstimateTakeHealth( -5, 100, 200 ),     0 );
Check( 'never above maximum',          EstimateTakeHealth( 5000, 1334, 0 ),    1334 );
Check( 'signed word limit',            EstimateTakeHealth( 0, 65000, 0 ),      32767 );

Check( 'damage adds',                  AddDamageTaken( 10, 30000, 4 ),         30010 );
Check( 'paralysis costs nothing',      AddDamageTaken( 10, 500, 2 ),           10 );
Check( 'heal subtracts',               AddDamageTaken( 100, 30, 10 ),          70 );
Check( 'heal stops at zero',           AddDamageTaken( 10, 30, 10 ),           0 );
Check( 'total is capped',              AddDamageTaken( 100000000, 65535, 1 ),  100000000 );
WriteLn( Failures, ' failure(s)' );
Halt( Failures );
end.
