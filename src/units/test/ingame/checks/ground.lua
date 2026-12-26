-- carrier: ARMLLT
-- stimulus: foes
-- fire: at_will
-- reach: 450
-- seconds: 14
-- A weapon its script aims at a point of the map: it fires there and nowhere else while three enemy
-- buildings stand in its reach and the game offers them, until the script takes the point back.
local check = TA.Include("scripts/zchecklib.lua")
local script = TA.UnitScript{}
local flare, turret = TA.Pieces("flare", "turret")

function script:Aim(weapon, heading, pitch)
	self:Restart(weapon)
	self.aims, self.heading = self.aims + 1, heading
	self:Turn(turret, "y", heading, 300)
	self:WaitTurn(turret, "y")
	return true
end
function script:Fire(weapon) self.shots = self.shots + 1 end
function script:FireFrom(weapon) return flare end
function script:AimFrom(weapon) return turret end

function script:Create()
	self.aims, self.shots = 0, 0
	local w = self.weapons[1]
	TA.Sleep(2)
	local x, _, z = self:Position()
	local foes = self:Enemies(300)
	local function health()
		local sum = 0
		for _, foe in ipairs(foes) do sum = sum + (foe.health or 0) end
		return sum
	end
	check.eq("three enemy buildings stand in reach", #foes, 3)
	local px, pz = math.floor(x) - 150, math.floor(z) + 60
	check.eq("CanHit: a point in reach", w:CanHit(px, pz), true)
	check.eq("CanHit: none past the range", w:CanHit(x - w.info.range - 40, z), false)
	check.eq("CanHit: none off the map", w:CanHit(32000, 32000), false)
	check.eq("nor one no map has", w:CanHit(900000, 5), false)

	check.eq("SetTarget takes a point", w:SetTarget(px, pz), true)
	TA.Sleep(1.5)                               -- a shot in the air comes down
	local tx, _, tz = w:Target()
	check.ok("the weapon aims at it", tx == px and tz == pz, tostring(tx) .. " " .. tostring(tz))
	local want = math.deg(math.atan2(px - x, pz - z)) - self:Heading()
	check.turned("the game asked Aim for its heading", self.heading, want, 4)
	local before, shots = health(), self.shots
	TA.Sleep(3)
	check.ok("and fires at it, again and again", self.shots - shots >= 2, self.shots - shots)
	check.eq("the enemy buildings are not shot meanwhile", health(), before)
	check.eq("it holds the point", (w:Target()), px)
	local aims = self.aims
	check.eq("the same point set again", w:SetTarget(px, pz), true)
	TA.Sleep(0.1)
	check.ok("does not start the aim over", self.aims - aims <= 1, self.aims - aims)
	local taken, why = w:SetTarget(32000, 32000)
	check.ok("SetTarget refuses a point the weapon cannot hit, and says so", taken == false and why == "the weapon cannot hit that point now", why)
	check.eq("which leaves the point it has", (w:Target()), px)

	check.eq("a unit takes the point's place", w:SetTarget(foes[1]), true)
	check.eq("at once", w:Target(), foes[1])
	check.eq("and a point the unit's", w:SetTarget(px, pz), true)
	check.eq("ClearTarget takes the point back", w:ClearTarget(), true)
	TA.Sleep(3)
	local now = w:Target()
	check.ok("and the game picks the weapon's target again", type(now) ~= "number" and now ~= nil and health() < before, tostring(now))
	check.done()
end

return script
