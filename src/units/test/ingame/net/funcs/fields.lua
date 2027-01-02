-- set: MaxDamage=5000 FireStandOrders=1 MobileStandOrders=1
-- beside: other TOWER 160 -96 shoots @SELF@
-- seconds: 60
-- see whole: same 0 -> .health .maxHealth
-- see place: same 2 -> .x .y .z
-- see heading: same 2 -> .heading
-- see layer: ground -> .layer
-- see progress: 1 -> .progress
-- see still: 0 0 0 -> .vx .vy .vz
-- see states: hold hold -> .fireState .moveState
-- see reload: same 0 -> .longestReload
-- see order: own Standby nil | copy nil nil -> .order
-- see weapons: same -> .weapons weapon.index weapon.name weapon.info
-- see makes: own 0 0 0.60 0 | copy 0 0 0 0 -> .metalMake .metalUse .energyMake .energyUse
-- see running: true
-- see ran: same 8
-- see hurt: true true
-- see late: same 200
-- see done: yes
-- A unit's fields: of a unit that stands, runs and is shot at.
-- It is shot at to the end, so two machines may be a few hits apart when they look.
local probe = Game.Include("scripts/znprobe.lua")
local script = Game.UnitScript{}
local looks = {}

function looks.whole(self) return self.health, self.maxHealth end
function looks.place(self) return self.x, self.y, self.z end
function looks.heading(self) return self.heading end
function looks.layer(self) return self.layer end
function looks.progress(self) return self.progress end
function looks.still(self) return self.vx, self.vy, self.vz end
function looks.states(self) return self.fireState, self.moveState end
function looks.reload(self) return self.longestReload end
function looks.order(self) local o = self.order return o and o.kind, o and o.unit end
function looks.weapons(self)
	local w = self.weapons[1]
	return #self.weapons, w.index, w.name, w.info.range, w.reloadLeft
end
function looks.makes(self) return self.metalMake, self.metalUse, self.energyMake, self.energyUse end
-- over two seconds: a copy takes two steps in one tick and none in the next
function looks.running(self)
	local sum = 0
	for _ = 1, 60 do sum = sum + probe.speed(self) self:Sleep(1 / 30) end
	return sum / 60 > 28 and sum / 60 < 50
end
function looks.hurt(self) return self.health < self.maxHealth, self.health > 0 end
looks.ran, looks.late = looks.place, looks.whole
probe.on(script, looks)

function script:Became()
	self:Sleep(1)
	if not self.mine then return end
	for _, key in ipairs{ "whole", "place", "heading", "layer", "progress", "still", "states", "reload", "order", "weapons", "makes" } do probe.look(self, key) end
	probe.note(self, "ready")
	self:WaitUntil(function() return self.health < self.maxHealth end, 8)
	probe.look(self, "hurt")
	self:GoTo(self.x - 200, self.z)
	self:Sleep(1)
	probe.look(self, "running")
	self:Sleep(10)
	probe.look(self, "ran")
	-- a unit's health goes round with the owner's units, each at its turn: a tick for each unit a player may have (UNIT_LIMIT)
	self:Sleep(12)
	probe.look(self, "late")
	probe.done(self)
end
return script
