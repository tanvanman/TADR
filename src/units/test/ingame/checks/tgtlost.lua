-- carrier: ARMTHOVR
-- stimulus: foe:CORLLT
-- set: Builder=1 WorkerTime=30000
-- builds: @GUN@
-- part: GUN ARMSTUMP gun.lua MaxDamage=300
-- then: shoot @GUN@
-- seconds: 28
-- expect: ^the turret's script was told it is killed$
-- A targetable turret is shot to pieces on a hull that takes none of the shots: its own script's Killed runs,
-- the hull is told, and the hardpoint takes the next one.
local check = TA.Include("scripts/zchecklib.lua")
local script = TA.UnitScript{}
script.hardpoints = { turret1 = { "@GUN@", targetable = true } }
local lost

function script:ExtensionLost(hardpoint, name) lost = hardpoint .. " " .. name end

function script:Create()
	check.ok("the hull builds its turret", self:BuildExtension("@GUN@", "turret1"))
	TA.WaitUntil(function() return self:Extension("turret1").role == "extension" end, 6)
	local hull = TA.Unit(self.id).health
	check.ok("it is shot to pieces", TA.WaitUntil(function() return not self:Extension("turret1") end, 18))
	TA.Sleep(0.2)
	check.eq("ExtensionLost says which", lost, "turret1 @GUN@")
	-- its own blast (ExplodeAs) reaches the hull, as any blast does; a shot of the tower's is 60
	local left = TA.Unit(self.id).health
	check.ok("no shot hurts the hull", hull - left < 60, left .. " of " .. hull)
	check.eq("and has nothing on its hardpoints", next(self:Extensions()), nil)
	local job, why = self:BuildExtension("@GUN@", "turret1")
	check.ok("the hardpoint takes the next one", job, why)
	check.ok("which is finished", TA.WaitUntil(function() local e = self:Extension("turret1") return e and e.role == "extension" end, 6))
	check.done()
end
