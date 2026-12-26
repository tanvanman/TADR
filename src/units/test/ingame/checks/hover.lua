-- carrier: ARMSH
-- stimulus: move
-- seconds: 8
-- expect: ^note 
-- A hovercraft: the game says what it is over.
local check = TA.Include("scripts/zchecklib.lua")
local script = TA.UnitScript{}

function script:WaterState(n)
	if self.told then return end
	self.told = true
	check.ok("WaterState gets a whole number from 1 to 4", n == 1 or n == 2 or n == 3 or n == 4, n)
	check.eq("over dry land it is 4", n, 4)
	TA.Log("note over dry land: " .. tostring(n))
	check.done()
end
