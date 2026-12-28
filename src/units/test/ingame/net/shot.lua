-- The network step's hull under fire (network.py): a turret on its hardpoint, and the other machine's
-- laser tower beside it, told to shoot the turret. At first the turret is not targetable and the
-- hull takes the shots; then the script makes it so, and the turret takes them. Whose shot hurts what
-- is decided on the tower's machine, which knows of the change by the hull's message alone. Both
-- copies log what both have left.
local script = Game.UnitScript{ hardpoints = { turret1 = { holds = "extension", takes = { "ARMSTUMP" } } } }

function script:UnitFinished()
	if not self.mine or self.name ~= "ZN86" then return end
	Game.Log(("built at %d"):format(self.id))
	self:Sleep(10)
	self:Send(self, "left", "part")
	self:Sleep(1)
	Game.Log(("set at %d: %s"):format(self.id, tostring(self:UnitOn("turret1"):SetTargetable(true))))
	self:Sleep(1)
	self:Send(self, "left", "set")
	self:Sleep(6)
	self:Send(self, "left", "targetable")
end

-- A unit a scenario makes is a frame on the other machine for up to a minute, on which nothing can
-- stand; one that took another's place is not.
function script:Create()
	self:Sleep(1)
	if self.mine and self.name ~= "ZN86" then self:Become("ZN86") end
end

function script:Became()
	self:Sleep(1)
	if self.mine then self:Build("ARMSTUMP", "turret1") end        -- done in less time than the machines take to talk
end

function script:UnitLost(unit, hardpoint) Game.Log(("lost at %d, mine %s: %s"):format(self.id, tostring(self.mine), unit.name)) end

function script:Message(from, name, when)
	if name ~= "left" then return end
	self:Sleep(0.5)                           -- the other machine's word on what it hit
	local gun, me = self:UnitOn("turret1"), Game.Unit(self.id)
	Game.Log(("%s at %d, mine %s: turret %d of %d, hull %d of %d"):format(when, self.id, tostring(self.mine),
		gun and gun.health or 0, gun and gun.maxHealth or 0, me.health, me.maxHealth))
	if gun and when == "part" and not self.mine then
		Game.Log(("copy at %d: %s"):format(self.id, tostring(select(2, gun:SetTargetable(false)))))
	end
end

return script
