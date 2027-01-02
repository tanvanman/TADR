-- carrier: ARMFAV
-- room: room
-- reach: 500
-- beside: other STURDY 160 -96
-- beside: mine ARMSTUMP -96 64
-- set: canguard=1
-- seconds: 70
-- refused: self:GoTo self:Attack self:Guard self:Patrol self:Halt
-- see went: arrived -> self:GoTo self:DistanceTo
-- see wentat: same 8
-- see angle: same 3 -> self:AngleTo
-- see halted: same 8 -> self:Halt
-- see stands: true
-- see guards: same 12 -> self:Guard
-- see patrols: true true -> self:Patrol
-- see attacks: same 12
-- see hits: own true | copy * -> self:Attack
-- see aims: true
-- see told: own yes | copy - -> script:OrderChanged
-- see done: yes
-- The orders a script gives its own unit: the copy goes where the unit goes.
local probe = Game.Include("scripts/znprobe.lua")
local script = Game.UnitScript{}
local looks, orders = {}, {}

function script:OrderChanged() if not self.noted then self.noted = true probe.note(self, "told") end end
function script:Aim(weapon, heading) self.aimed = true return true end
function looks.aims(self) return self.aimed == true end

local function friend(self) return Game.Units{ near = self, name = "ARMSTUMP" }[1] end
local function foe(self) return Game.Units{ owner = "enemy", near = self, name = "ZN901" }[1] end
function looks.went(self, x, z) return self:DistanceTo(x, z) < 16 and "arrived" or self:DistanceTo(x, z) end
function looks.wentat(self) return self.x, self.z end
function looks.angle(self, x, z) return self:AngleTo(x + 300, z + 200) end
function looks.stands(self) return math.abs(self.vx) + math.abs(self.vz) < 0.5 end
looks.halted, looks.guards, looks.attacks = looks.wentat, looks.wentat, looks.wentat
function looks.hits(self, unit) return unit.health and unit.health < unit.maxHealth end

-- each machine watches its own copy go to both ends of the patrol
function orders.patrols(self, x, z)
	local one = self:WaitUntil(function() return self:DistanceTo(x - 90, z) < 24 end, 8)
	local other = self:WaitUntil(function() return self:DistanceTo(x + 90, z) < 24 end, 8)
	probe.note(self, "patrols", one, other)
end
probe.on(script, looks, {
	["self:GoTo"] = function(self) return self:GoTo(self.x, self.z) end,
	["self:Attack"] = function(self, foe) return self:Attack(self.x + 50, self.z) end,
	["self:Guard"] = function(self) return self:Guard(friend(self) or Game.Unit(self.id)) end,
	["self:Patrol"] = function(self) return self:Patrol({ { self.x, self.z } }) end,
	["self:Halt"] = function(self) return self:Halt() end }, orders)

function script:Became()
	self:Sleep(1)
	if not self.mine then return end
	local x, z = self.x, self.z
	self:Send(self, "look", "refused")
	self:GoTo(x + 120, z + 40)
	self:WaitUntil(function() return self:DistanceTo(x + 120, z + 40) < 12 end, 8)
	self:Sleep(1)
	probe.look(self, "went", x + 120, z + 40)
	probe.look(self, "wentat")
	probe.look(self, "angle", x, z)
	self:GoTo(x - 300, z)
	self:Sleep(1)
	self:Halt()
	self:Sleep(1)
	probe.look(self, "halted")
	probe.look(self, "stands")
	local other = friend(self)
	other = self:Guard(other)
	self:Sleep(6)
	probe.look(self, "guards")
	self:Patrol({ { x - 90, z }, { x + 90, z } })
	probe.both(self, "patrols", x, z)
	self:Sleep(16)
	local target = foe(self)
	self:Attack(target)
	self:Sleep(7)
	probe.look(self, "attacks")
	probe.look(self, "hits", target)
	probe.look(self, "aims")
	probe.done(self)
end
return script
