-- carrier: ARMTHOVR
-- loaded: 4 what SetExtension changed holds in a loaded game
-- set: Builder=1 WorkerTime=3000
-- builds: ARMSTUMP
-- seconds: 6
-- A hardpoint's settings in a saved game: SetExtension refuses nothing in play, and in the loaded
-- game the turret is there and the calls work on. What is in force is read in host_test.c.
local check = TA.Include("scripts/zchecklib.lua")
local script = TA.UnitScript{}
script.hardpoints = { turret1 = "ARMSTUMP", turret2 = { "ARMSTUMP", targetable = true } }

local function run(self)
	check.eq("SetExtension on one with a turret", self:SetExtension("turret1", { targetable = true, healthBar = false }), true)
	check.eq("and on an empty one", self:SetExtension("turret2", { targetable = false }), true)
	local gun = self:Extension("turret1")
	check.ok("the turret stands", gun ~= nil and gun.role == "extension", tostring(gun) .. " " .. tostring(gun and gun.role))
	check.eq("whole", gun and gun.health, gun and gun.maxHealth)
end

function script:Create()
	TA.Sleep(0.5)                           -- in a loaded game Create runs too, and self is back after it
	if self.saved then return end
	self:BuildExtension("ARMSTUMP", "turret1")
	TA.WaitUntil(function() return self:Extension("turret1").role == "extension" end, 5)
	run(self)
	self.saved = true
	check.done()
end

function script:Loaded()
	TA.Sleep(1)
	run(self)
	check.done()
end
