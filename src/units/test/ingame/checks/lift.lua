-- carrier: ARMATLAS
-- stimulus: load
-- then: unload 0 -120
-- seconds: 24
-- expect: ^note 
-- An air transport: the game asks where the passenger hangs, and puts it there itself.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
local base, link = Game.Pieces("base", "link")

script.hardpoints = { link = { holds = "passenger" } }
function script:ChooseHardpoint(name, passenger)
	if not self.asked then
		self.asked = passenger
		check.ok("ChooseHardpoint gets the type and the unit to carry", tostring(passenger):match("^unit %d+$") and passenger.name == name, tostring(passenger))
		check.eq("which is not carried yet", #Game.Units{ host = self }, 0)
	end
	return "link"
end

function script:StartTransport(height)
	check.ok("StartTransport gets the passenger's height", type(height) == "number" and height > 0 and height < 200, height)
	Game.Log("note a kbot's height: " .. height)
	self:Move(link, "y", -height)
	self:Start(function(self)
		local waited = 0
		while #Game.Units{ host = self } == 0 and waited < 8 do self:Sleep(0.1) waited = waited + 0.1 end
		Game.Log("note the game took the passenger " .. waited .. " s after StartTransport")
		local carried = Game.Units{ host = self }
		check.eq("the game put the passenger on the unit", #carried, 1)
		check.ok("the unit ChooseHardpoint was asked about", carried[1] == self.asked, tostring(carried[1]))
		check.ok("a unit the game put there can be moved to another piece", self:Attach(carried[1], base) == true)
		self:Attach(carried[1], link)
	end)
end

function script:StopTransport()
	check.ok("StopTransport comes after StartTransport", self.asked ~= nil)
	check.eq("and the passenger is set down", #Game.Units{ host = self }, 0)
	check.done()
end
