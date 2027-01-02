-- carrier: ARMFAV
-- stimulus: room
-- set: StandingMoveOrder=0
-- part: ROAM ARMFAV stance.lua StandingMoveOrder=2
-- seconds: 20
-- A unit whose file says hold moves when its script says so, and so does one whose file says roam
-- (checks/parts/stance.lua). Between two machines every probe of net/funcs holds, and orders.lua roams.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}

function script:Create()
	self:Sleep(0.1)
	check.stance(self, "hold")
	local unit, why = self:Become("@ROAM@")
	check.ok("Become", unit, why)
end
return script
