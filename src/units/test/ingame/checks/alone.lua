-- cob: none
-- stimulus: attack
-- seconds: 14
-- A type with a Lua script and no .cob: the pieces are the model's, and the game calls every function by its name.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
local base, flare, turret, barrel = Game.Pieces("base", "flare", "turret", "barrel")
local missing, why = pcall(Game.Pieces, "nosuchpiece")

function script:Create()
	check.ok("Create runs with no .cob behind the script", true)
	check.ok("a piece the model lacks is an error when the file loads", not missing and tostring(why):find("nosuchpiece", 1, true), why)
	self:Turn(turret, "y", 40)
	check.turned("the model's pieces turn", self:PieceAngle(turret, "y"), 40, 0.01)
	self:Turn(turret, "y", 0)
	local x, y, z = self:PiecePosition(barrel)
	check.ok("and have a place on the map", type(x) == "number" and x > 0 and z > 0)
end

function script:AimFrom(weapon) return turret end
function script:FireFrom(weapon)
	self.asked = true
	return flare
end

function script:Aim(weapon, heading, pitch)
	self:Restart("aim")
	self:Turn(turret, "y", heading, 180)
	self:Turn(barrel, "x", -pitch, 90)
	self:WaitTurn(turret, "y")
	self:WaitTurn(barrel, "x")
	self.aimed = true
	return true
end

function script:Fire(weapon)
	if self.fired then return end
	self.fired = true
	check.ok("the game asks it to aim, and it fires once it says so", self.aimed)
	check.ok("from the piece FireFrom gave", self.asked)
	check.eq("the game switched no script of a .cob in: one weapon, asked by its number", weapon.index, 1)
	check.done()
end

function script:Killed(severity) return 2 end
