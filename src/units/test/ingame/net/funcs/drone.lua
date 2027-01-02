-- carrier: ARMTHOVR
-- set: Builder=1 WorkerTime=3000 canguard=1 StandingFireOrder=2
-- builds: @BIRD@
-- part: BIRD ARMBRAWL - BuildTime=3000 BuildCostEnergy=100
-- beside: other STURDY 160 -96
-- reach: 900
-- seconds: 140
-- refused: unit:GoTo unit:Attack unit:Guard unit:Patrol unit:Halt unit:Dock unit:Repair unit:Reclaim
-- see docked: drone carried turret1 true
-- see out: 200 air -> unit:GoTo unit:DistanceTo unit:AngleTo
-- see idle: own yes | copy - -> script:UnitIdle
-- see halted: true -> unit:Halt
-- see patrols: true true -> unit:Patrol
-- see attacks: own true | copy *
-- see strikes: same 60 -> unit:Attack
-- see guards: true -> unit:Guard
-- see hurt: own true | copy *
-- see arrived: yes -> script:UnitArrived
-- see home: carried turret2 -> unit:Dock
-- see mended: own yes | copy - -> script:UnitRepaired
-- see whole: true -> unit:Repair hardpoint.repairs
-- see gone: nil 0 -> unit:Reclaim
-- see done: yes
-- A drone and every order it takes: the other machine has it where hers has it.
local probe = Game.Include("scripts/znprobe.lua")
local script = Game.UnitScript{}
script.hardpoints = {
	turret1 = { holds = "drone", takes = { "@BIRD@" }, range = 420 },
	turret2 = { holds = "drone", takes = { "@BIRD@" }, range = 420, repairs = true },
}
local looks, orders = {}, {}
local function once(self, key) if not self["_" .. key] then self["_" .. key] = true probe.note(self, key) end end

function script:UnitFinished(drone) self.drone = drone end
function script:UnitIdle(drone) self.idle = (self.idle or 0) + 1 once(self, "idle") end
function script:UnitArrived(drone) once(self, "arrived") end
function script:UnitRepaired(drone) self.repaired = true once(self, "mended") end

function looks.docked(self, drone) return drone.role, drone.layer, drone.hardpoint, drone.host == self end
function looks.out(self, drone) local d = drone:DistanceTo(self) return math.abs(d - 200) < 25 and math.abs(drone:AngleTo(self) + 90) < 12 and 200 or d, drone.layer end
function looks.home(self, drone) return drone.layer, drone.hardpoint end
function looks.whole(self, drone) return drone.health == drone.maxHealth end
function looks.hurt(self, drone) return drone.health < drone.maxHealth end
function looks.gone(self, drone) return drone.health, #Game.Units{ host = self } end
function orders.halted(self, drone)
	local x, z = drone.x, drone.z
	self:Sleep(1.5)
	probe.note(self, "halted", drone:DistanceTo(x, z) < 20)
end
function orders.patrols(self, drone)
	local one = self:WaitUntil(function() return drone.x < self.x - 90 end, 9)
	probe.note(self, "patrols", one, self:WaitUntil(function() return drone.x > self.x + 90 end, 9))
end
function looks.strikes(self, drone) return drone.x, drone.z end
function orders.guards(self, drone) probe.note(self, "guards", self:WaitUntil(function() return drone:DistanceTo(self) < 260 end, 12)) end
function orders.attacks(self, drone, foe)
	local was = foe.health
	probe.note(self, "attacks", self:WaitUntil(function() return foe.health and was and foe.health < was end, 12))
end
probe.on(script, looks, {
	["unit:GoTo"] = function(self, drone) return drone:GoTo(self.x, self.z) end,
	["unit:Attack"] = function(self, drone) return drone:Attack(self.x + 100, self.z) end,
	["unit:Guard"] = function(self, drone) return drone:Guard(self) end,
	["unit:Patrol"] = function(self, drone) return drone:Patrol({ { self.x, self.z } }) end,
	["unit:Halt"] = function(self, drone) return drone:Halt() end,
	["unit:Dock"] = function(self, drone) return drone:Dock("turret2") end,
	["unit:Repair"] = function(self, drone) return drone:Repair() end,
	["unit:Reclaim"] = function(self, drone) return drone:Reclaim() end }, orders)

function script:Became()
	self:Sleep(1)
	if not self.mine then return end
	local foe = Game.Units{ owner = "enemy", near = self, within = 300 }[1]
	local drone = self:Build("@BIRD@", "turret1")
	self:WaitUntil(function() return self.drone end, 10)
	self:Sleep(1)
	probe.look(self, "docked", drone)
	self:Send(self, "look", "refused", drone)
	drone:GoTo(self.x + 200, self.z)
	self:WaitUntil(function() return self.idle end, 12)
	self:Sleep(1)
	probe.look(self, "out", drone)
	drone:GoTo(self.x - 200, self.z)
	self:Sleep(1)
	drone:Halt()
	self:Sleep(2)
	probe.both(self, "halted", drone)
	self:Sleep(2.5)
	drone:Patrol({ { self.x - 130, self.z + 60 }, { self.x + 130, self.z + 60 } })
	probe.both(self, "patrols", drone)
	self:Sleep(19)
	probe.both(self, "attacks", drone, foe)
	drone:Attack(foe)
	self:Sleep(13)
	probe.look(self, "strikes", drone)
	drone:Guard(self)
	probe.both(self, "guards", drone)
	self:Sleep(13)
	drone:Dock("turret1")
	self:WaitUntil(function() return drone.layer == "carried" end, 12)
	self:Sleep(1)
	drone:Reclaim()
	self:WaitUntil(function() return not drone.health or drone.health < drone.maxHealth * 0.7 end, 8)
	drone:Reclaim(false)
	probe.look(self, "hurt", drone)
	drone:Repair()
	self:WaitUntil(function() return self.repaired end, 15)
	probe.look(self, "home", drone)
	self:Sleep(12)                          -- its health on the other machine comes with its turn in the stream
	probe.look(self, "whole", drone)
	drone:Reclaim()
	self:WaitUntil(function() return not drone.health end, 15)
	self:Sleep(1)
	probe.look(self, "gone", drone)
	probe.done(self)
end
return script
