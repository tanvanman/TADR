-- carrier: ARMRAD
-- seconds: 3
-- A building: nothing of how a unit moves is its own.
local check = TA.Include("scripts/zchecklib.lua")
local script = TA.UnitScript{}

function script:Create()
	check.eq("its layer", self:Layer(), "ground")
	check.eq("it does not fly", self:Flying(), false)
	for name, call in pairs{ SetSpeedLimit = function() return self:SetSpeedLimit(0.5) end, SetTurnLimit = function() return self:SetTurnLimit(0.5) end,
		GoTo = function() local x, _, z = self:Position() return self:GoTo(x + 50, z) end, Halt = function() return self:Halt() end } do
		local ok, why = call()
		check.ok(name .. ": a building does not move", ok == false and tostring(why):find("does not move", 1, true), why)
	end
	check.done()
end

return script
