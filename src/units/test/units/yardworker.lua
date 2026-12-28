-- A unit that builds on its pieces as a script meets it (host_test.c, Yard). The test starts its
-- steps under names the engine has: Activate, Deactivate, StartMoving, StopMoving, EndTransport.
local script = Game.UnitScript{}
local base, pad1, pad2, nano, link = Game.Pieces("base", "pad1", "pad2", "nano", "link")
script.hardpoints = { pad1 = { holds = "build" }, pad2 = { holds = "build", takes = { "tank", "plane", "boat" } } }

function script:Create()
	local q = self.queue
	print("free", self:UnitOn(pad1) == nil, self:UnitOn("pad2") == nil)
	print("queue", #q, q[1].name, q[1].count, q[2].name, q[2].count)
	local unit, why = self:Build("tank", pad1)
	print("build", unit, unit.name, unit.hardpoint, unit.role, unit.progress, why)
	print("same", self:UnitOn(pad1) == unit, #Game.Units{ builder = self }, #Game.Units{ host = self, role = "build" })
	print("building", self.building, self.buildProgress)
	print("taken", self:Build("tank", pad1))
	print("unknown", self:Build("boat", pad2))
	print("after", self:UnitOn(pad1) == nil, self:UnitOn(pad2) == nil)
	print("speed", unit:SetBuildSpeed(0.5), pcall(unit.SetBuildSpeed, unit, 2))
	print("pause", unit:SetBuildSpeed(0))
	self.first = unit
end

function script:StopTransport() print("on", self.first:SetBuildSpeed(1)) end

-- Each call answers another way, in this order.
function script:ChooseHardpoint(name)
	self.asked = (self.asked or 0) + 1
	print("choose", self.asked, name)
	if self.asked == 1 then return pad2 end
	if self.asked == 2 then return nil end
	if self.asked == 3 then return 5 end
	if self.asked == 4 then error("no bay") end
	return false
end

function script:UnitBegun(unit, hardpoint)
	print("started", unit, unit.name, hardpoint, unit == self.first, unit.progress)
end

function script:UnitFinished(unit, hardpoint)
	print("done", unit, hardpoint, unit.progress, unit:SetBuildSpeed(1))
	self:Sleep(0.1)
	print("release", self:Detach(unit), self:Detach(unit))
end

function script:UnitCancelled(unit, hardpoint)
	print("stopped", unit, hardpoint, unit.name, unit.progress, unit.health)
end

function script:Activate() print("progress", self.first.progress) end

function script:Deactivate()
	self.second = self:Build("plane", pad2)
	print("second", self.second, self.second.name)
end

function script:StartMoving()
	print("point", self:Detach(self.second, 700, 900))
	print("half", pcall(self.Detach, self, self.second, 700))
end

function script:StopMoving()
	print("cancel", self:Remove(self.second), self:Remove(self.second))
	local built = Game.Units{ builder = self }
	print("built", #built, built[1])
end

function script:StartTransport()
	print("copy", self:Build("tank", pad2))
	print("copyspeed", self:UnitOn(pad1):SetBuildSpeed(0))
	print("copyrelease", self:Detach(self:UnitOn(pad1)))
end

function script:Rocked()
	if self.third then self:Remove(self.third) self.third = nil return end
	local one = self:Build("tank", pad1)
	self:Remove(one)
	self.third = self:Build("tank", pad2)
	print("reused", one == self.third, self.third.hardpoint)
end
