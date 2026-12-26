-- A unit with hardpoints and no ChooseHardpoint: the game is given the first free one that takes the type.
local script = TA.UnitScript{ hardpoints = { pad1 = "plane", pad2 = "tank", link = { "tank", "plane" } } }
function script:ExtensionBuilt(hardpoint, unit) print("freebuilt", hardpoint, unit) end
function script:ExtensionLost(hardpoint, name) print("freelost", hardpoint, name) end
return script
