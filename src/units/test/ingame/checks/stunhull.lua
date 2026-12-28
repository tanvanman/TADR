-- carrier: ARMTHOVR
-- stimulus: stun
-- fire: at_will
-- reach: 300
-- set: Builder=1 WorkerTime=30000
-- menus: ARMVP
-- builds: @GUN@
-- part: GUN ARMSTUMP eager.lua
-- seconds: 20
-- A hull with no weapon but a turret on its hardpoint, which shoots at the ground without a
-- pause: a paralysed hull's turret is as silent as a gun of its own.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
local turret1 = Game.Pieces("turret1")
script.hardpoints = { turret1 = { holds = "extension", takes = { "@GUN@" } } }

function script:Create()
	local gun, why = self:Build("@GUN@", "turret1")
	check.ok("the hull builds its turret", gun, why)
	local function shots() return self.owner.shared["@GUN@ shots"] or 0 end
	check.ok("which shoots", self:WaitUntil(function() return shots() > 0 end, 6), shots())
	local quiet, last, most = 0, 0, 0
	for _ = 1, 24 do
		self:Sleep(0.5)
		quiet = shots() == last and quiet + 1 or 0
		last, most = shots(), math.max(most, quiet)
	end
	check.ok("until the hull is paralysed", most >= 8, most / 2 .. " s of silence, " .. last .. " shots")
	check.done()
end
