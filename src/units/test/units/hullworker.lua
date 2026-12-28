-- A unit with hardpoints as a script meets them (host_test.c, Hull). The test starts its steps
-- under names the engine has: Activate, Deactivate, StartMoving.
local script = Game.UnitScript{}
local base, pad1, pad2, nano, link = Game.Pieces("base", "pad1", "pad2", "nano", "link")
script.hardpoints = {
	pad2 = { holds = "extension", takes = "tank" },
	[link] = { holds = "extension", takes = { "tank", "plane" } },
	pad1 = { holds = "extension", takes = "plane" },
}

function script:Create()
	print("none", #Game.Units{ host = self }, self:UnitOn("pad1") == nil, self:UnitOn(nano) == nil)
	print("bad", pcall(self.Build, self, "tank", "nano"))
	print("badpiece", pcall(self.Build, self, "tank", base))
	print("badname", pcall(self.UnitOn, self, "wing"))
	print("refused", self:Build("tank", "pad1"))
	print("nowhere", self:Build("boat"))
	local unit, why = self:Build("tank")
	print("unit", unit, unit.hardpoint, unit.role, unit.progress, unit.host == self, why)
	print("under", self:UnitOn("Pad2") == unit, self:UnitOn(pad2) == unit, unit.weapons)
	print("taken", self:Build("tank", pad2))
	self.first = unit
end

function script:UnitFinished(unit, hardpoint)
	print("built", hardpoint, unit, unit.role, unit.progress, Game.Units{ host = self, role = "extension" }[1] == unit)
	print("detach", self:Detach(unit))
	print("detachat", self:Detach(unit, 100, 100))
	local weapons = unit.weapons
	print("weapons", weapons and weapons[1].name, weapons and weapons[1]:SetTarget(Game.Unit(9)))
end

function script:UnitLost(unit, hardpoint) print("lost", hardpoint, unit.name) end
function script:UnitBegun(unit, hardpoint) print("begun", hardpoint) end
function script:Message(from, name, ...) print("heard", name, from, ...) end

-- Each call answers another way, in this order.
function script:ChooseHardpoint(name)
	self.asked = (self.asked or 0) + 1
	print("choose", self.asked, name)
	if self.asked == 1 then return "link" end
	if self.asked == 2 then return link end
	if self.asked == 3 then return nil end
	if self.asked == 4 then return "pad1" end       -- takes no tank
	if self.asked == 5 then return "nano" end       -- no hardpoint
	if self.asked == 6 then error("no place") end
	return false
end

function script:Activate()
	print("remove", self:Remove(self.first))
	print("again", self:Remove(self.first))
end

function script:Deactivate()
	print("copy", self:Build("tank", "pad2"))
	print("copyremove", self:Remove(self.first))
end

return script
