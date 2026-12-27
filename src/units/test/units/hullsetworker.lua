-- The settings of a unit's hardpoints (host_test.c, HullSet): what script.hardpoints says, and what
-- self:SetExtension changes. The test starts its steps under names the engine has.
local script = TA.UnitScript{}
script.hardpoints = {
	pad1 = { "tank", targetable = true, healthBar = false },
	pad2 = { "tank", healthBar = true },
	link = "tank",
}

function script:Activate()
	print("on", self:SetExtension("link", { targetable = true, healthBar = false }))
	print("off", self:SetExtension("pad1", { targetable = false }))
	print("nothing", self:SetExtension("pad2", {}))
end

function script:Deactivate()
	print("copy", self:SetExtension("pad2", { targetable = true }))
end

function script:StartMoving()
	print("name", pcall(self.SetExtension, self, "pad1", { armoured = true }))
	print("value", pcall(self.SetExtension, self, "pad1", { targetable = 1 }))
	print("list", pcall(self.SetExtension, self, "pad1", { "tank" }))
	print("table", pcall(self.SetExtension, self, "pad1", true))
	print("where", pcall(self.SetExtension, self, "nano", {}))
	for _ = 1, 9 do self:SetExtension("pad2", { targetable = true }) end
	print("often", self:SetExtension("pad2", { targetable = true }))
	print("often", self:SetExtension("pad2", { targetable = true }))
end

return script
