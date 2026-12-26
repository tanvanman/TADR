-- carrier: ARMMEX
-- seconds: 4
-- expect: ^note 
-- A metal extractor: the game tells it once what lies under it.
local check = TA.Include("scripts/zchecklib.lua")
local script = TA.UnitScript{}

function script:Metal(amount)
	check.ok("Metal gets the ground's metal under the unit", type(amount) == "number" and amount >= 9, amount)
	check.eq("once", self.told, nil)
	self.told = true
	TA.Log("note metal under a 3 by 3 extractor on bare ground: " .. amount)
	self:Start(function(self) TA.Sleep(2) check.done() end)
end
