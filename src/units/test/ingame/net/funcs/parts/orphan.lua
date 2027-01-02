-- What net/funcs/orphans.lua sends out: a drone that says what becomes of it when its mothership is gone.
local probe = Game.Include("scripts/znprobe.lua")
local script = Game.UnitScript{}
function script:Create()
	if not self:WaitUntil(function() return self.host end, 20) then return end
	if not self:WaitUntil(function() return not self.host or not self.host.health end, 60) then return end
	self:Sleep(3)
	probe.note(self, "lives" .. self.name:sub(-1), self.host)
end
function script:Killed() probe.note(self, "died" .. self.name:sub(-1)) end
return script
