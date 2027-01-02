-- What net/funcs/fights.lua mounts: a turret that says when it fires, by the last letter of its type's name.
local probe = Game.Include("scripts/znprobe.lua")
local script = Game.UnitScript{}
local flare, turret = Game.Pieces("flare", "turret")
script.FireFrom, script.AimFrom = flare, turret
function script:Aim(weapon, heading) self:Turn(turret, "y", heading, 300) self:WaitTurn(turret, "y") return true end
function script:Fire()
	if self.fired or not self.host then return end
	self.fired = true
	probe.note(self, "fired" .. self.name:sub(-1))
end
return script
