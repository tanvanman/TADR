-- What is built on a hardpoint, with a Lua script of its own.
local script = TA.UnitScript{}
function script:Create() print("turret host", self:Host()) end
function script:Mounted(host, hardpoint)
	print("mounted", host, hardpoint, self:Host())
	self:Send(host, "hello", hardpoint)
end
return script
