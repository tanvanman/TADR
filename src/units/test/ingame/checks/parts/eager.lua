-- A turret that shoots at the ground beside it from its first moment: the game must keep it
-- silent as a frame, and while it is carried.
local script = Game.UnitScript{}
local flare, turret = Game.Pieces("flare", "turret")

function script:Create()
	while true do
		local x, z = self.x, self.z
		if self.weapons[1]:SetTarget(x + 100, z) then self:SetShared(self.name .. " set", true) end
		self:Sleep(0.5)
	end
end

function script:Aim(weapon, heading)
	self:Restart(weapon)
	self:Turn(turret, "y", heading, 600)
	self:WaitTurn(turret, "y")
	return true
end

function script:Fire() self:SetShared(self.name .. " shots", (self.owner.shared[self.name .. " shots"] or 0) + 1) end
function script:FireFrom() return flare end
function script:AimFrom() return turret end
