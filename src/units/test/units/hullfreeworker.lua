-- A unit with hardpoints and no ChooseHardpoint: the game is given the first free one that takes the type.
local script = Game.UnitScript{ hardpoints = {
	pad1 = { holds = "extension", takes = "plane" },
	pad2 = { holds = "extension", takes = "tank" },
	link = { holds = "extension", takes = { "tank", "plane" } },
} }
function script:UnitFinished(unit, hardpoint) print("freebuilt", hardpoint, unit) end
function script:UnitLost(unit, hardpoint) print("freelost", hardpoint, unit.name, unit.id, unit.health, unit.progress) end
return script
