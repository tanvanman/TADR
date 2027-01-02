-- What takes the mover's place (host_test.c, Mover).
local script = Game.UnitScript{}
function script:Became(old, ...) print("boat became", old, ...) end
return script
