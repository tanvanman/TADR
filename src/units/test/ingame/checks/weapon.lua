-- stimulus: attack
-- seconds: 14
-- A weapon: the game asks to aim, the script says when it is on target, and only then is there a shot.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
local base, flare, turret, barrel = Game.Pieces("base", "flare", "turret", "barrel")

function script:Aim(weapon, heading, pitch)
	self:Restart("aim")
	self.aims = (self.aims or 0) + 1
	if self.aims == 1 then
		check.ok("Aim gets the weapon: the unit's own entry for it, with its number", weapon == self.weapons[1] and weapon.index == 1, weapon.index)
		check.ok("the heading is in degrees from -180 to 180", type(heading) == "number" and heading >= -180 and heading <= 180, heading)
		check.ok("the pitch too", type(pitch) == "number" and pitch >= -180 and pitch <= 180, pitch)
	end
	if self.aims == 1 then
		self:Sleep(2)             -- not ready yet: the game waits for the answer
		self.waited = Game.time
	end
	self:Turn(turret, "y", heading, 180)
	self:Turn(barrel, "x", -pitch, 90)
	self:WaitTurn(turret, "y")
	self:WaitTurn(barrel, "x")
	self.aimed = true
	return true
end

function script:Fire(weapon)
	self.shots = (self.shots or 0) + 1
	if self.shots == 1 then
		check.ok("no shot before Aim has answered", self.aimed and self.waited and Game.time >= self.waited)
		check.eq("Fire gets the same weapon", weapon, self.weapons[1])
		check.ok("the shot comes with the turret on its heading", not self:IsTurning(turret, "y"))
	end
end

function script:FireFrom(weapon) self.asked = weapon.index return flare end
function script:AimFrom(weapon) return turret end

function script:Create()
	self:Hide(flare)
	self:Sleep(12)
	check.ok("the unit fired, more than once", (self.shots or 0) >= 2, self.shots)
	check.ok("Aim was asked again after each shot", (self.aims or 0) > (self.shots or 0), self.aims)
	check.eq("FireFrom was asked for the weapon", self.asked, 1)
	check.done()
end
