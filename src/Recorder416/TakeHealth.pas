unit TakeHealth;

{ The health a '.take' hands a unit over with.

  The give packet ($14) carries it, so the taker's new copy stands at whatever
  we write here. It used to come from UnitStatus[].Health, which is only
  refreshed by a $2C with no moving units in it and otherwise stays 0: in game
  209162, 76 of 110 units were handed over at 0 HP and the base chain-exploded
  at the first splash of damage.

  Reading the engine's copy of the unit is not enough by itself. TA creates a
  remote unit at 0 HP, its build-finished message ($12) does not raise that, and
  only the $2C round robin corrects it - which can take minutes, or never happen
  for a given slot. Hence the second bound: a finished unit was built up to full
  health less the damage it took, and every client is told of damage ($0B). }

interface

const
  DAMAGE_PARALYZE = 2;
  DAMAGE_HEAL     = 10;

{ Best known health of a FINISHED unit. <= 0 means it is dead, and only its
  owner - who is gone - could have confirmed that: do not hand it over. }
function EstimateTakeHealth(LiveHealth, MaxHealth, DamageTaken : Integer) : Integer;

{ DamageTaken after one more $0B. }
function AddDamageTaken(DamageTaken : Integer; Amount : Word; DamageType : Byte) : Integer;

implementation

const
  // The engine keeps health in a signed 16-bit word.
  HEALTH_LIMIT = 32767;
  // Keeps a long-lived unit's total clear of integer overflow ($Q+ raises).
  DAMAGE_LIMIT = 100000000;

function EstimateTakeHealth(LiveHealth, MaxHealth, DamageTaken : Integer) : Integer;
begin
Result := MaxHealth - DamageTaken;
if LiveHealth > Result then
  Result := LiveHealth;
if Result > MaxHealth then
  Result := MaxHealth;
if Result > HEALTH_LIMIT then
  Result := HEALTH_LIMIT;
if Result < 0 then
  Result := 0;
end;

function AddDamageTaken(DamageTaken : Integer; Amount : Word; DamageType : Byte) : Integer;
begin
Result := DamageTaken;
case DamageType of
  DAMAGE_PARALYZE : ;               // costs no health
  DAMAGE_HEAL     : Dec( Result, Amount );
else
  Inc( Result, Amount );
end;
if Result < 0 then
  Result := 0;
if Result > DAMAGE_LIMIT then
  Result := DAMAGE_LIMIT;
end;

end.
