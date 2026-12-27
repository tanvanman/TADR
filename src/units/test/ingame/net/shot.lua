-- The network step's hull under fire (network.py): a turret on its hardpoint, and the other machine's
-- laser tower beside it, told to shoot the turret. At first the hardpoint is not targetable and the
-- hull takes the shots; then the script makes it so, and the turret takes them. Whose shot hurts what
-- is decided on the tower's machine, which knows of the change by the hull's message alone. Both
-- copies log what both have left.
local script = TA.UnitScript{ hardpoints = { turret1 = "ARMSTUMP" } }

function script:ExtensionBuilt()
	if not self.mine or self.name ~= "ZN86" then return end
	TA.Log(("built at %d"):format(self.id))
	TA.Sleep(10)
	self:Tell("left", "part")
	TA.Sleep(1)
	TA.Log(("set at %d: %s"):format(self.id, tostring(self:SetExtension("turret1", { targetable = true }))))
	TA.Sleep(1)
	self:Tell("left", "set")
	TA.Sleep(6)
	self:Tell("left", "targetable")
end

-- A unit a scenario makes is a frame on the other machine for up to a minute, on which nothing can
-- stand; one that took another's place is not.
function script:Create()
	TA.Sleep(1)
	if self.mine and self.name ~= "ZN86" then self:Become("ZN86") end
end

function script:Became()
	TA.Sleep(1)
	if self.mine then self:BuildExtension("ARMSTUMP", "turret1") end        -- done in less time than the machines take to talk
end

function script:ExtensionLost(hardpoint, name) TA.Log(("lost at %d, mine %s: %s"):format(self.id, tostring(self.mine), name)) end

function script:Message(name, _, when)
	if name ~= "left" then return end
	TA.Sleep(0.5)                           -- the other machine's word on what it hit
	local gun, me = self:Extension("turret1"), TA.Unit(self.id)
	TA.Log(("%s at %d, mine %s: turret %d of %d, hull %d of %d"):format(when, self.id, tostring(self.mine),
		gun and gun.health or 0, gun and gun.maxHealth or 0, me.health, me.maxHealth))
	if when == "part" and not self.mine then
		TA.Log(("copy at %d: %s"):format(self.id, tostring(select(2, self:SetExtension("turret1", { targetable = false })))))
	end
end

return script
