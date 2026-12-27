-- A mothership for checks/droneorphan.lua: two drones, one of them sent out to guard her.
local script = TA.UnitScript{}
script.drones = { "@BIRD@", range = 500, orphans = "stay" }
local turret1, turret2 = TA.Pieces("turret1", "turret2")

function script:Create()
	while self:BuildLeft() > 0 or self:Layer() == "carried" do TA.Sleep(0.1) end
	local out, why = self:Build("@BIRD@", turret1)
	if not out then return print("note", why) end
	self:Build("@BIRD@", turret2)
	TA.WaitUntil(function() return #self:Jobs() == 0 end, 10)
	out.unit:Guard(self)
end
return script
