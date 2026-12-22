-- A turret tank: what phase 1 is for.
local script = TA.UnitScript{
	weapons = {
		{ turret = nil, flares = nil },     -- filled below, once the pieces are known
	},
}

local base, turret, barrel, flare1, flare2 = TA.Pieces("base", "turret", "barrel", "flare1", "FLARE2")
script.weapons[1].turret = turret
script.weapons[1].barrel = barrel
script.weapons[1].flares = { flare1, flare2 }

local helper = TA.Include("scripts/common/helper.lua")

function script:Create()
	self:Hide(flare1)
	self:Hide(flare2)
	self.shots = 0
	self.created = (self.created or 0) + 1
	self.idle = self:Start(self.Idle, 7)
end

function script:Idle(seven)
	self.seven = seven
	while true do
		TA.Sleep(1)
		self.idles = (self.idles or 0) + 1
	end
end

function script:Aim(weapon, heading, pitch)
	self:Restart(weapon)
	self.lastHeading, self.lastPitch = heading, pitch
	self:Turn(weapon.turret, "y", heading, 90)
	self:Turn(weapon.barrel, "x", -pitch, 45)
	self:WaitTurn(weapon.turret, "y")
	self:WaitTurn(weapon.barrel, "x")
	return true
end

function script:Fire(weapon)
	self.shots = self.shots + 1
	self:Show(flare1)
	self:Move(barrel, "z", -2.4, 500)
	TA.Sleep(0.15)
	self:Hide(flare1)
	self:WaitMove(barrel, "z")
	self:Move(barrel, "z", 0, 3)
end

function script:TargetCleared(weapon)
	self.cleared = weapon.index
end

function script:Rock(direction, x, z) self.rocked = direction; self.tilt = x * 1000 + z end
function script:HitByWeapon(direction, x, z) self.hit = direction; self.tilt = self.tilt + x * 1000 + z end
function script:SetMaxReloadTime(seconds) self.reload = seconds end

function script:SweetSpot() return base end

function script:Killed(severity)
	self:Explode(barrel, { "fall", "smoke", "fire", bitmap = 1 })
	self:Explode(base, "bitmap")
	if severity <= 25 then return 1 end
	if severity <= 50 then return 2 end
	if severity <= 99 then return 3 end
	return "none"
end

-- for the test to look inside a unit
function script:Activate() helper.report(self) end
