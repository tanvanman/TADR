-- carrier: ARMTHOVR
-- set: Builder=1 WorkerTime=30000 MaxDamage=20000
-- builds: @GUN@
-- part: GUN ARMSTUMP gun.lua MaxDamage=20000
-- beside: other TOWER 160 -96 shoots @GUN@
-- seconds: 70
-- see hurt: own turret | copy * -> hardpoint.targetable hardpoint.holds hardpoint.takes
-- bar hidden: off @GUN@ -> hardpoint.healthBar
-- see done: yes
-- A turret whose hardpoint says that it is a target and shows no bar: no message tells it, each
-- machine reads it in the table. What is hurt is decided on the tower's machine, as in target.lua.
local probe = Game.Include("scripts/znprobe.lua")
local script = Game.UnitScript{}
script.hardpoints = { turret1 = { holds = "extension", takes = { "@GUN@" }, targetable = true, healthBar = false } }
local orders = {}
orders.hurt = probe.hurt
probe.on(script, { hidden = function() return true end }, {}, orders)

function script:UnitFinished(unit) self.gun = unit end
function script:Became()
	self:Sleep(1)
	if not self.mine then return end
	self:Build("@GUN@", "turret1")
	self:WaitUntil(function() return self.gun and self.gun.health < self.gun.maxHealth end, 15)
	self:Sleep(1)
	probe.both(self, "hurt", "hurt")
	self:Sleep(16)
	probe.look(self, "hidden")
	self:Sleep(14)
	probe.done(self)
end
return script
