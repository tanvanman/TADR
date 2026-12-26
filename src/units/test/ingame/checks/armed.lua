-- carrier: ARMTHOVR
-- set: Builder=1 WorkerTime=3000 canattack=1 Weapon1=ARM_LIGHTLASER
-- builds: @GUN@
-- part: GUN ARMSTUMP gun.lua
-- then: unarmed
-- last: armed
-- seconds: 26
-- A hull with a hardpoint and no Aim of its own fights with its extension's gun alone. Until the
-- gun is there its Attack button is grey and it takes no attack order (`then`, at 10 seconds);
-- once a finished one is on it, the button is lit and it takes the order (`last`, at 20).
local check = TA.Include("scripts/zchecklib.lua")
local script = TA.UnitScript{}
script.hardpoints = { turret1 = "@GUN@" }

function script:OrderChanged()
	local order = self:Order()
	if order and order.kind ~= "Standby" then self.orders = (self.orders or "") .. order.kind .. "; " end
end

function script:Create()
	TA.Sleep(14)
	check.eq("an attack order without a gun is not taken", self.orders or "", "")
	local job, why = self:BuildExtension("@GUN@", "turret1")
	check.ok("the gun is begun", job ~= nil, why)
	TA.Sleep(3)
	local gun = self:Extension("turret1")
	check.ok("and finished", gun ~= nil and gun.role == "extension")
	TA.Sleep(7)
	check.ok("with the gun the order is taken", (self.orders or ""):find("^Suppressing") ~= nil, self.orders)
	check.done()
end

return script
