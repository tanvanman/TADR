-- carrier: ARMTHOVR
-- set: Builder=1 WorkerTime=30000 MaxDamage=20000
-- builds: @GUN@
-- part: GUN ARMSTUMP gun.lua MaxDamage=20000
-- beside: other TOWER 160 -96 shoots @GUN@
-- seconds: 70
-- see part: own hull | copy * -> .health
-- see set: own turret | copy * -> unit:SetTargetable
-- see unset: own hull | copy *
-- see who: same 1200
-- see done: yes
-- A turret under the other machine's fire. Whose shots hurt what is decided on the tower's machine,
-- which knows by the hull's message alone that the turret is a target of its own: so what the owner
-- sees hurt tells what the other machine was told. The other machine sets its own healths right at
-- each unit's turn in the game's stream, which may come while it watches.
local probe = Game.Include("scripts/znprobe.lua")
local script = Game.UnitScript{}
script.hardpoints = { turret1 = { holds = "extension", takes = { "@GUN@" } } }
local looks, orders = {}, {}

-- what is hurt in the seconds that follow
function orders.watch(self, key)
	local gun = self:UnitOn("turret1")
	local hull, turret = self.health, gun.health
	self:Sleep(3)
	local a, b = hull - self.health, turret - gun.health
	probe.note(self, key, a > 0 and b > 0 and "both" or a > 0 and "hull" or b > 0 and "turret" or "none")
end
function looks.who(self) return self.health, self:UnitOn("turret1").health end
probe.on(script, looks, {}, orders)

function script:UnitFinished(unit) self.gun = unit end
function script:Became()
	self:Sleep(1)
	if not self.mine then return end
	self:Build("@GUN@", "turret1")
	self:WaitUntil(function() return self.health < self.maxHealth end, 15)
	self:Sleep(1)
	probe.both(self, "watch", "part")
	self:Sleep(4)
	self.gun:SetTargetable(true)
	self:Sleep(2)
	probe.both(self, "watch", "set")
	self:Sleep(4)
	self.gun:SetTargetable(false)
	self:Sleep(2)
	probe.both(self, "watch", "unset")
	self:Sleep(4)
	self:Sleep(12)                                  -- a fresh unit's health is 0 on the other machine until its turn in the game's stream
	probe.look(self, "who")
	probe.done(self)
end
return script
