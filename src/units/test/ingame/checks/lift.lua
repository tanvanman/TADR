-- carrier: ARMATLAS
-- stimulus: load
-- then: unload 0 -120
-- seconds: 24
-- expect: ^note 
-- An air transport: the game asks where the passenger hangs, and puts it there itself.
local check = TA.Include("scripts/zchecklib.lua")
local script = TA.UnitScript{}
local base, link = TA.Pieces("base", "link")

function script:CarryAt(passenger)
	if not self.asked then
		self.asked = passenger
		check.ok("CarryAt gets the unit to carry", tostring(passenger):match("^unit %d+$"), tostring(passenger))
		check.eq("which is not carried yet", #self:Carried(), 0)
	end
	return link
end

function script:BeginTransport(height)
	check.ok("BeginTransport gets the passenger's height", type(height) == "number" and height > 0 and height < 200, height)
	TA.Log("note a kbot's height: " .. height)
	self:Move(link, "y", -height)
	self:Start(function(self)
		local waited = 0
		while #self:Carried() == 0 and waited < 8 do TA.Sleep(0.1) waited = waited + 0.1 end
		TA.Log("note the game took the passenger " .. waited .. " s after BeginTransport")
		local carried = self:Carried()
		check.eq("the game put the passenger on the unit: Carried has it", #carried, 1)
		check.ok("the unit CarryAt was asked about", carried[1] == self.asked, tostring(carried[1]))
		check.ok("a unit the game put there can be moved to another piece", self:Attach(carried[1], base) == true)
		self:Attach(carried[1], link)
	end)
end

function script:EndTransport()
	check.ok("EndTransport comes after BeginTransport", self.asked ~= nil)
	check.eq("and the passenger is set down", #self:Carried(), 0)
	check.done()
end
