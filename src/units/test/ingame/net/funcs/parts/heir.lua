-- What net/funcs/heir.lua becomes: its dock has the same place, takes another type, and is
-- no target by itself.
local probe = Game.Include("scripts/znprobe.lua")
local script = Game.UnitScript{}
script.hardpoints = { turret1 = { holds = "drone", takes = { "ARMFIG" }, range = 400, targetable = false } }
local looks = {}
function looks.after(self)
	local rider = self:UnitOn("turret1")
	return rider and rider.role, rider and rider.host == self, #Game.Units{ host = self, role = "drone" }, rider and rider.layer
end
looks.later = looks.after
-- Whether it takes hits itself: a shot that goes by it can hit its carrier too.
local function hurt(self, key)
	local rider = self:UnitOn("turret1")
	local had = rider.health
	self:Sleep(3)
	probe.note(self, key, rider.health < had)
end
probe.on(script, looks, {}, { hurt = hurt })

function script:Became()
	self:Sleep(1)
	if not self.mine then return end
	probe.look(self, "after")
	self:Sleep(3)
	probe.look(self, "later")
	local rider = self:UnitOn("turret1")
	self:WaitUntil(function() return rider.health < rider.maxHealth or self.health < self.maxHealth end, 15)
	self:Sleep(1)
	probe.both(self, "hurt", "hurt")
	self:Sleep(4)
	probe.done(self)
end
return script
