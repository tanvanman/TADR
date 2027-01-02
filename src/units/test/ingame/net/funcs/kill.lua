-- carrier: ARMLLT
-- reach: 300
-- beside: other WEAK 160 -96
-- set: MaxDamage=1000
-- seconds: 30
-- see before: 0
-- see after: 1 -> .kills
-- see dead: nil
-- see done: yes
-- A unit that kills: its kills are counted on both machines.
local probe = Game.Include("scripts/znprobe.lua")
local script = Game.UnitScript{}
local flare, turret = Game.Pieces("flare", "turret")
local looks = {}
script.FireFrom, script.AimFrom = flare, turret
function script:Aim(weapon, heading) self:Turn(turret, "y", heading, 300) self:WaitTurn(turret, "y") return true end
function looks.before(self) return self.kills end
looks.after = looks.before
function looks.dead(self, foe) return foe.health end
probe.on(script, looks)

function script:Became()
	self:Sleep(1)
	if not self.mine then return end
	local foe = Game.Units{ owner = "enemy", near = self, within = 250 }[1]
	probe.look(self, "before")
	self.weapons[1]:SetTarget(foe)
	self:WaitUntil(function() return self.kills > 0 end, 15)
	self:Sleep(1)
	probe.look(self, "after")
	probe.look(self, "dead", foe)
	probe.done(self)
end
return script
