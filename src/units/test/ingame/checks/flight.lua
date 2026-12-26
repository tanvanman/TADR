-- carrier: ARMFIG
-- stimulus: move
-- seconds: 12
-- expect: ^note 
-- An aircraft: the game names its pace, and switches it on while it flies.
local check = TA.Include("scripts/zchecklib.lua")
local script = TA.UnitScript{}

function script:MoveRate(n)
	if self.paced then return end
	self.paced = true
	check.ok("MoveRate gets the pace, 1 to 3", n == 1 or n == 2 or n == 3, n)
	TA.Log("note the first pace of a fighter sent a short way: " .. tostring(n))
end
function script:Activate()
	check.eq("Activate comes as it takes off, and On reads true", self:On(), true)
	self.flew = true
end
function script:Deactivate()
	check.ok("Deactivate comes as it lands", self.flew)
	check.eq("and On reads false", self:On(), false)
	check.ok("MoveRate came in between", self.paced)
	check.done()
end
