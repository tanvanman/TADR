-- The network step's unit with a hardpoint (network.py): a tank that builds a scout on its turret
-- as an extension, becomes a unit of a second type with the scout on it, and that one takes the
-- scout off again. The machine that owns it decides: there BuildExtension
-- and RemoveExtension work, and on the other machine's copy they say why not. What is built on
-- the hardpoint, and what goes from it, is told on both machines.
local script = TA.UnitScript{ hardpoints = { turret = "ARMFAV" } }

local function said(...)                -- what a call gave back, as one text
	local words = {}
	for i = 1, select("#", ...) do words[i] = tostring((select(i, ...))) end
	return table.concat(words, " ")
end
local function log(self, what, more) TA.Log(("%s at %d, mine %s%s"):format(what, self.id, tostring(self.mine), more and ": " .. more or "")) end

function script:Create()
	if self.name == "ZN84" then return end          -- the second type, made with the turret on its way
	self:Tell("made", self.id)                      -- before the game has told the other machine of the unit
	TA.Sleep(3)
	log(self, "builds", said(self:BuildExtension("ARMFAV", "turret") ~= nil))
end

function script:Message(name, from, id) if name ~= "made" then return end log(self, "told", ("%s %d by %d"):format(name, id, from.id)) end

function script:ExtensionBuilt(hardpoint, unit)
	log(self, "built", ("%s unit %d %s %s, carried %d"):format(hardpoint, unit.id, unit.name, unit.role, #self:Carried()))
	if self.mine and self.name ~= "ZN84" then
		TA.Sleep(2)
		self:Become("ZN84")
	end
end

function script:Became(old)
	local unit = self:Extension("turret")
	local me = TA.Unit(self.id)
	log(self, "became", ("old %d, turret unit %s, carried %d, whole %s"):format(old.id, unit and unit.id or "none", #self:Carried(), tostring(me.health == me.maxHealth)))
	TA.Sleep(2)
	log(self, "remove", said(self:RemoveExtension("turret")))
end

function script:ExtensionLost(hardpoint, name)
	log(self, "lost", ("%s %s, carried %d"):format(hardpoint, name, #self:Carried()))
end

return script
