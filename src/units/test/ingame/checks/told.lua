-- carrier: ARMWIN
-- seconds: 14
-- expect: ^note 
-- A wind generator: the game tells it the wind.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}

function script:WindChanged(speed, heading)
	if self.told then return end
	self.told = true
	check.ok("WindChanged gets the speed, as the map sets its least and most", type(speed) == "number" and speed >= 0 and speed <= 100000, speed)
	check.ok("a whole number, as the game keeps it", speed == math.floor(speed), speed)
	check.ok("and where it blows, in degrees", type(heading) == "number" and heading >= -180 and heading <= 180, heading)
	Game.Log(("note the wind: %s towards %s"):format(speed, heading))
	check.done()
end
