-- carrier: ARMTHOVR
-- set: Builder=1 WorkerTime=3000
-- builds: ARMSTUMP
-- then: bar @SHOWN@ ARMSTUMP
-- seconds: 12
-- A turret's health bar as its hardpoint has it: the screen shows one or none (abtest.py makes a
-- check of this file for the table and for the call, for shown and for hidden).
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
script.hardpoints = { turret1 = { holds = "extension", takes = { "ARMSTUMP" }, healthBar = @TABLE@ } }

function script:Create()
	check.ok("the hull builds its turret", self:Build("ARMSTUMP", "turret1"))
	check.ok("which is finished", self:WaitUntil(function() return self:UnitOn("turret1").progress == 1 end, 6))
	if @CALL@ ~= nil then check.eq("SetHealthBar", self:UnitOn("turret1"):SetHealthBar(@CALL@), true) end
	check.done()
end
