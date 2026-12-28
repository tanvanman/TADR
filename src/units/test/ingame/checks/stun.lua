-- carrier: ARMLLT
-- stimulus: stun
-- fire: at_will
-- reach: 300
-- seconds: 19
-- A paralysed unit is silent, whatever target its script holds for it: this one shoots at the
-- ground without a pause until an enemy paralyses it, and goes on doing so.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
local flare, turret = Game.Pieces("flare", "turret")

function script:Aim(weapon, heading)
	self:Restart(weapon)
	self:Turn(turret, "y", heading, 600)
	self:WaitTurn(turret, "y")
	return true
end

function script:Fire() self.shots = self.shots + 1 end
function script:FireFrom() return flare end
function script:AimFrom() return turret end

function script:Create()
	self.shots = 0
	local w = self.weapons[1]
	local x, z = self.x, self.z
	self:WaitUntil(function() return w:SetTarget(x - 100, z) end)
	self:WaitUntil(function() return self.shots > 0 end)
	-- the enemy's hits add up, so once the unit is silent it stays so
	local quiet, last, most = 0, 0, 0
	for _ = 1, 24 do
		self:Sleep(0.5)
		quiet = self.shots == last and quiet + 1 or 0
		last, most = self.shots, math.max(most, quiet)
	end
	check.ok("a paralysed unit does not shoot at the target its script set", most >= 8, most / 2 .. " s of silence, " .. last .. " shots")
	check.ok("which its script may set meanwhile", w:SetTarget(x - 100, z + 10))
	self:Sleep(1)
	check.eq("and it stays silent", self.shots, last)
	w:ClearTarget()
	self:Sleep(2)
	check.eq("nor does it with its target cleared, though it fires at will", self.shots, last)
	local heir, why = self:Become("ARMLLT")
	check.ok("and it cannot become another unit to be rid of it", not heir and why == "the unit is paralysed", why)
	check.done()
end
