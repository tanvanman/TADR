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
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
script.hardpoints = { turret1 = { holds = "extension", takes = { "@GUN@" }, targetable = true } }
local lost

function script:UnitLost(unit, hardpoint) lost = hardpoint .. " " .. unit.name end

function script:Create()
	check.ok("the hull builds its turret", self:Build("@GUN@", "turret1"))
	self:WaitUntil(function() return self:UnitOn("turret1").progress == 1 end, 6)
	local hull = Game.Unit(self.id).health
	check.ok("it is shot to pieces", self:WaitUntil(function() return not self:UnitOn("turret1") end, 18))
	self:Sleep(0.2)
	check.eq("UnitLost says which", lost, "turret1 @GUN@")
	-- its own blast (ExplodeAs) reaches the hull, as any blast does; a shot of the tower's is 60
	local left = Game.Unit(self.id).health
	check.ok("no shot hurts the hull", hull - left < 60, left .. " of " .. hull)
	check.eq("and has nothing on its hardpoints", check.extensions(self), 0)
	local gun, why = self:Build("@GUN@", "turret1")
	check.ok("the hardpoint takes the next one", gun, why)
	check.ok("which is finished", self:WaitUntil(function() local e = self:UnitOn("turret1") return e and e.progress == 1 end, 6))
	check.done()
end
