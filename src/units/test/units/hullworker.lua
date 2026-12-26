-- A unit with hardpoints as a script meets them (host_test.c, Hull). The test starts its steps
-- under names the engine has: Activate, Deactivate, StartMoving.
local script = TA.UnitScript{}
local base, pad1, pad2, nano, link = TA.Pieces("base", "pad1", "pad2", "nano", "link")
script.hardpoints = { pad2 = "tank", [link] = { "tank", "plane" }, pad1 = "plane" }

function script:Create()
	print("none", next(self:Extensions()), self:Extension("pad1"))
	print("bad", pcall(self.Extension, self, "nano"))
	print("badpiece", pcall(self.Extension, self, base))
	print("refused", self:BuildExtension("tank", "pad1"))
	local job, why = self:BuildExtension("tank", "Pad2")
	print("job", job.unit, job.hardpoint, job.piece == pad2, why)
	print("under", self:Extension("pad2"), self:Extension(pad2) == job.unit, job.unit.role, job.unit.weapons)
	print("taken", self:BuildExtension("tank", pad2))
	self.first = job.unit
end

function script:ExtensionBuilt(hardpoint, unit)
	print("built", hardpoint, unit, unit.role, self:Extensions()[hardpoint] == unit)
	print("release", self:Release(unit))
	print("detach", self:Detach(unit))
	local weapons = unit.weapons
	print("weapons", weapons and weapons[1].name, weapons and weapons[1]:SetTarget(TA.Unit(9)))
end

function script:ExtensionLost(hardpoint, name) print("lost", hardpoint, name) end
function script:Message(name, from, ...) print("heard", name, from, ...) end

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
	print("remove", self:RemoveExtension("pad2"))
	print("again", self:RemoveExtension(pad2))
end

function script:Deactivate()
	print("copy", self:BuildExtension("tank", "pad2"))
	print("copyremove", self:RemoveExtension("link"))
end

return script
