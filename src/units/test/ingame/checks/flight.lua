-- carrier: ARMFIG
-- stimulus: move
-- seconds: 12
-- expect: ^note 
-- An aircraft: the game names its pace, and switches it on while it flies.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}

function script:PaceChanged(n)
	if self.paced then return end
	self.paced = true
	check.ok("PaceChanged gets the pace, 1 to 3", n == 1 or n == 2 or n == 3, n)
	Game.Log("note the first pace of a fighter sent a short way: " .. tostring(n))
end
function script:Activate()
	check.eq("Activate comes as it takes off, and self.on reads true", self.on, true)
	self.flew = true
end
function script:Deactivate()
	check.ok("Deactivate comes as it lands", self.flew)
	check.eq("and self.on reads false", self.on, false)
	check.ok("PaceChanged came in between", self.paced)
	check.done()
end
