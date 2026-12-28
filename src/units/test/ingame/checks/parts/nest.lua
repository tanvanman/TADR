-- A mothership for checks/droneorphan.lua: two drones, one of them sent out to guard her.
local script = Game.UnitScript{}
local DOCK = { holds = "drone", takes = { "@BIRD@" }, range = 500, orphans = "stay" }
script.hardpoints = { turret1 = DOCK, turret2 = DOCK }
local turret1, turret2 = Game.Pieces("turret1", "turret2")

function script:Create()
	while self.progress < 1 or self.layer == "carried" do self:Sleep(0.1) end
	local out, why = self:Build("@BIRD@", turret1)
	if not out then return print("note", why) end
	self:Build("@BIRD@", turret2)
	self:WaitUntil(function() return #Game.Units{ host = self } == 2 and self:UnitOn(turret1).progress == 1 and self:UnitOn(turret2).progress == 1 end, 10)
	out:Guard(self)
end
return script
