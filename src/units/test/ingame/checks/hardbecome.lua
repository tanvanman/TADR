-- carrier: ARMTHOVR
-- fire: hold
-- set: Builder=1 WorkerTime=3000
-- builds: @GUN@
-- part: GUN ARMSTUMP gun.lua
-- part: NEXT ARMTHOVR hardheir.lua
-- seconds: 16
-- A hull with a turret on a hardpoint becomes another type that has the hardpoint too: the turret
-- is the new unit's extension, and nothing tells it or the old hull's script that it was lost.
local check = TA.Include("scripts/zchecklib.lua")
local script = TA.UnitScript{}
script.hardpoints = { turret2 = "@GUN@" }

local built = {}
function script:ExtensionBuilt(hardpoint, unit) built[#built + 1] = unit end
function script:ExtensionLost(hardpoint, name)
	check.ok("the hull that becomes another is not told its turret is lost", false, hardpoint)
end

function script:Create()
	TA.Sleep(0.5)
	local job, why = self:BuildExtension("@GUN@", "turret2")
	check.ok("a turret is built on the hardpoint", job ~= nil, why)
	for _ = 1, 100 do
		if #built == 1 then break end
		TA.Sleep(0.1)
	end
	check.eq("it is finished", #built, 1)
	local turret = built[1]
	if not turret then return check.done() end
	TA.Sleep(0.5)
	local unit, no = self:Become("@NEXT@", turret, TA.Unit(turret.id).health)
	check.ok("the hull becomes another type", unit ~= nil and unit.name == "@NEXT@", no)
end

return script
