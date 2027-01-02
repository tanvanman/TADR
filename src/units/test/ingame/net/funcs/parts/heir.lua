-- What net/funcs/heir.lua becomes: its dock has the same place, and takes another type.
local probe = Game.Include("scripts/znprobe.lua")
local script = Game.UnitScript{}
script.hardpoints = { turret1 = { holds = "drone", takes = { "ARMFIG" }, range = 400 } }
local looks = {}
function looks.after(self)
	local rider = self:UnitOn("turret1")
	return rider and rider.role, rider and rider.host == self, #Game.Units{ host = self, role = "drone" }, rider and rider.layer
end
looks.later = looks.after
probe.on(script, looks)

function script:Became()
	self:Sleep(1)
	if not self.mine then return end
	probe.look(self, "after")
	self:Sleep(3)
	probe.look(self, "later")
	probe.done(self)
end
return script
