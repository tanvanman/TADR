-- The network step's unit with a hardpoint (network.py): a tank that builds a scout on its turret
-- as an extension, becomes a unit of a second type with the scout on it, and that one takes the
-- scout off again. The machine that owns it decides: there Build
-- and Remove work, and on the other machine's copy they say why not. What is built on
-- the hardpoint, and what goes from it, is told on both machines.
local script = Game.UnitScript{ hardpoints = { turret = { holds = "extension", takes = { "ARMFAV" } } } }

local function said(...)                -- what a call gave back, as one text
	local words = {}
	for i = 1, select("#", ...) do words[i] = tostring((select(i, ...))) end
	return table.concat(words, " ")
end
local function log(self, what, more) Game.Log(("%s at %d, mine %s%s"):format(what, self.id, tostring(self.mine), more and ": " .. more or "")) end

function script:Create()
	if self.name == "ZN84" then return end          -- the second type, made with the turret on its way
	self:Send(self, "made", self.id)                      -- before the game has told the other machine of the unit
	self:Sleep(3)
	log(self, "builds", said(self:Build("ARMFAV", "turret") and true))
end

function script:Message(from, name, id) if name ~= "made" then return end log(self, "told", ("%s %d by %d"):format(name, id, from.id)) end

function script:UnitFinished(unit, hardpoint)
	log(self, "built", ("%s unit %d %s %s, carried %d"):format(hardpoint, unit.id, unit.name, unit.role, #Game.Units{ host = self }))
	if self.mine and self.name ~= "ZN84" then
		self:Sleep(2)
		self:Become("ZN84")
	end
end

function script:Became(old)
	local unit = self:UnitOn("turret")
	local me = Game.Unit(self.id)
	log(self, "became", ("old %d, turret unit %s, carried %d, whole %s"):format(old.id, unit and unit.id or "none", #Game.Units{ host = self }, tostring(me.health == me.maxHealth)))
	self:Sleep(2)
	log(self, "remove", said(self:Remove(unit)))     -- on the copy it may be gone by now
end

function script:UnitLost(unit, hardpoint)
	log(self, "lost", ("%s %s, carried %d"):format(hardpoint, unit.name, #Game.Units{ host = self }))
end

return script
