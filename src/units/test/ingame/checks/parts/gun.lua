-- A turret for the hardpoint checks: a tank's model on a Lua script, built on a hull's hardpoint.
-- It tells its host what it is told and what it does, and answers the host's questions. Its
-- Killed writes a line: a turret that Remove takes off must not get there.
local script = Game.UnitScript{}
local base, flare, turret, barrel = Game.Pieces("base", "flare", "turret", "barrel")

function script:Create()
	self.shots = 0
end

function script:Mounted(host, hardpoint)
	if self.mine then self:Send(host, "mounted", hardpoint, self.host == host, self.hardpoint, self.heading) end
end

function script:Loaded()
	local host = self.host
	if host and self.mine then self:Send(host, "loaded", self.hardpoint) end
end

function script:Aim(weapon, heading, pitch)
	self:Restart(weapon)
	self:Turn(turret, "y", heading, 400)
	self:WaitTurn(turret, "y")
	return true
end

function script:Fire(weapon)
	self.shots = self.shots + 1
	local host = self.host
	if host and self.mine then self:Send(host, "fired", self.shots) end
end

function script:FireFrom() return flare end
function script:AimFrom() return turret end

function script:Message(from, name)
	if name == "heading" then
		self:Send(from, "heading", self.heading)
	end
end

function script:Killed(severity)
	Game.Log("the turret's script was told it is killed")      -- a line no check expects but the one whose hull dies
	return 1
end

return script
