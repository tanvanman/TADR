-- What net/funcs/again.lua is in between: the same place, for another type.
local probe = Game.Include("scripts/znprobe.lua")
local script = Game.UnitScript{}
script.hardpoints = { turret1 = { holds = "drone", takes = { "ARMFIG" }, range = 400 } }
local looks = {}
function looks.between(self)
	local rider = self:UnitOn("turret1")
	return rider and rider.role, #Game.Units{ host = self, role = "drone" }, rider and rider.layer
end
probe.on(script, looks)

function script:Became()
	self:Sleep(1)
	if not self.mine then return end
	probe.look(self, "between")
	self:Become("@SELF@")
end
return script
