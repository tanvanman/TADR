-- The settings of a unit's hardpoints (host_test.c, HullSet): what script.hardpoints says, and what
-- unit:SetTargetable and unit:SetHealthBar change for the unit on one. The test starts its steps
-- under names the engine has.
local script = Game.UnitScript{}
script.hardpoints = {
	pad1 = { holds = "extension", takes = "tank", targetable = true, healthBar = false },
	pad2 = { holds = "extension", takes = "tank", healthBar = true, commands = "game", fights = true },
	link = { holds = "extension", takes = "tank" },
}

function script:Activate()
	print("on", self:UnitOn("link"):SetTargetable(true), self:UnitOn("link"):SetHealthBar(false))
	print("off", self:UnitOn("pad1"):SetTargetable(false))
end

function script:Deactivate()
	print("copy", self:UnitOn("link"):SetTargetable(true))
end

function script:StartMoving()
	local unit = self:UnitOn("link")
	print("value", pcall(unit.SetTargetable, unit, 1))
	print("whom", pcall(unit.SetHealthBar, 5, true))
	print("stranger", Game.Unit(9):SetHealthBar(true))
	for _ = 1, 9 do unit:SetTargetable(true) end
	print("often", unit:SetTargetable(true))
	print("often", unit:SetTargetable(true))
end

return script
