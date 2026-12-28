-- carrier: ARMTHOVR
-- stimulus: foe:@JAMMED@
-- set: Builder=1 WorkerTime=30000 MaxDamage=9000
-- builds: @SHIELD@
-- part: SHIELD ARMSTUMP cob:shield BuildTime=3000
-- part: JAMMED CORLLT cob:jammed
-- then: shoot @SELF@
-- seconds: 32
-- Messages to units with a COB script: Msg_NAME starts in each with the message's numbers. One of
-- the player's own puts up its armour; the enemy's tower, which has this unit under fire, holds its
-- fire while it is jammed.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
script.hardpoints = { link = { holds = "build", takes = { "@SHIELD@" } } }

function script:UnitFinished() end          -- it stays on its piece

function script:Create()
	local unit, why = self:Build("@SHIELD@")
	check.ok("a unit with a COB script is built", unit, why)
	if not unit then return check.done() end
	self:WaitUntil(function() return unit.progress == 1 end, 5)
	check.eq("its armour is down", unit.armored, false)
	check.eq("a message to it", self:Send(unit, "shield", true, 3.9), true)
	self:Sleep(0.1)
	check.eq("starts its Msg_shield: the armour is up", unit.armored, true)
	check.eq("the second value came as a whole number", unit.busy, true)
	check.eq("a message to every unit of the type nearby", self:Send({ name = "@SHIELD@", near = self, within = 200 }, "shield", false, 0), true)
	self:Sleep(0.1)
	check.ok("puts it down again", unit.armored == false and unit.busy == false)
	check.eq("one it has no function for", self:Send(unit, "nosuch"), true)

	-- who is there
	local foes = Game.Units{ owner = "enemy", near = self, within = 300 }
	check.ok("the enemy's tower is near", #foes == 1 and foes[1].name == "@JAMMED@" and foes[1].owner.relation == "enemy", #foes)
	check.eq("no filter gives it among this player's own", #Game.Units{ name = "@JAMMED@" }, 0)
	local all = Game.Units{ owner = { "me", "enemy" }, near = self, within = 300, name = { "@JAMMED@", "@SHIELD@" } }
	check.ok("a list of owners gives both, the nearest first", #all == 2 and all[1] == unit and all[2] == foes[1], #all)
	check.eq("there is no ally", #Game.Units{ owner = "ally" }, 0)

	check.ok("the tower hurts this unit", self:WaitUntil(function() return self.health < self.maxHealth end, 16), self.health)
	check.eq("a message to the enemy's units nearby", self:Send({ owner = "enemy", near = self, within = 300 }, "jam", true), true)
	self:Sleep(1)
	local left = self.health
	self:Sleep(4)
	check.eq("jams the tower", self.health, left)
	self:Send({ owner = "enemy", near = self, within = 300 }, "jam", false)
	check.ok("until it is told again", self:WaitUntil(function() return self.health < left end, 5), self.health)
	self:Send({ owner = "enemy", near = self, within = 300 }, "jam", true)      -- both are to be in the saved game
	check.done()
end
return script
