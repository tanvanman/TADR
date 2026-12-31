-- What is built on a hardpoint, with a Lua script of its own.
local script = Game.UnitScript{}
function script:Create() print("turret host", self.host) end
function script:Mounted(host, hardpoint)
	print("mounted", host, hardpoint, self.host, self.hardpoint, self.role)
	self:Send(host, "hello", hardpoint)
end
return script
