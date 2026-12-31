-- The network step's armed unit with no .cob (network.py): an enemy building stands in its reach.
-- The game aims on the machine that owns the unit, and tells the other machine to start the script
-- by its number in the .cob, which this type has not: the copy there must aim all the same.
local script = Game.UnitScript{}
local base, flare, turret, barrel = Game.Pieces("base", "flare", "turret", "barrel")
local lib = Game.Include("scripts/zninclude.lua")     -- from the archive, as every Lua file of a network game

local function said(...)                -- what a call gave back, as one text
	local words = {}
	for i = 1, select("#", ...) do words[i] = tostring((select(i, ...))) end
	return table.concat(words, " ")
end

function script:AimFrom(weapon) return turret end
function script:FireFrom(weapon) return flare end

function script:Aim(weapon, heading, pitch)
	self:Restart("aim")
	if not self.aimed then
		self.aimed = true
		Game.Log(("aims at %d, weapon %d, mine %s, with %s"):format(self.id, weapon.index, tostring(self.mine), lib.mark))
	end
	self:Turn(turret, "y", heading, 180)
	self:WaitTurn(turret, "y")
	return true
end

function script:Fire(weapon)
	if not self.fired then
		self.fired = true
		Game.Log(("fires at %d, mine %s"):format(self.id, tostring(self.mine)))
		-- A weapon is steered on its owner's machine alone: there the script's target is taken,
		-- and on the other machine's copy the call says why not.
		local target = weapon.target or Game.Unit(self.id)
		Game.Log(("steers at %d, mine %s: %s"):format(self.id, tostring(self.mine), said(weapon:SetTarget(target))))
		Game.Log(("clears at %d, mine %s: %s"):format(self.id, tostring(self.mine), said(weapon:ClearTarget())))
	end
end

-- The two questions about a weapon are asked where the game decides for the unit, and nowhere else.
function script:ChooseTarget(weapon, targets)
	if not self.chose then
		self.chose = true
		Game.Log(("chooses at %d, weapon %d of %d targets, mine %s"):format(self.id, weapon.index, #targets, tostring(self.mine)))
	end
	return targets[1]
end

function script:CanFire(weapon)
	if not self.asked then
		self.asked = true
		Game.Log(("may fire at %d, weapon %d, mine %s"):format(self.id, weapon.index, tostring(self.mine)))
	end
	return true
end
