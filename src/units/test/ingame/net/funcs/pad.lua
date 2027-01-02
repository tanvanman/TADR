-- carrier: ARMASP
-- whole: no
-- beside: mine ARMFIG 112 0 health=20
-- seconds: 45
-- see asked: own yes | copy - -> script:CanCallIn
-- see landed: landpad aircraft carried -> script:UnitArrived
-- see mended: true
-- see left: yes -> script:UnitLeft
-- see nano: own yes | copy - -> script:NanoFrom
-- see done: yes
-- A pad for aircraft: it calls a hurt one in, mends it and lets it go.
local probe = Game.Include("scripts/znprobe.lua")
local script = Game.UnitScript{}
local nano1 = Game.Pieces("nano1")
script.hardpoints = { landpad = { holds = "aircraft" } }
local looks = {}
local function once(self, key, ...) if not self["_" .. key] then self["_" .. key] = true probe.note(self, key, ...) end end

function script:NanoFrom() once(self, "nano") return nano1 end
function script:CanCallIn(aircraft)
	if not aircraft.x or self:DistanceTo(aircraft) > 160 then return false end
	once(self, "asked")
	return true
end
function script:UnitArrived(unit, hardpoint) self.landed = unit once(self, "landed", hardpoint, unit.role, unit.layer) end
function script:UnitLeft() self.left = true once(self, "left") end
function looks.mended(self, unit) return unit.health > unit.maxHealth * 0.7 end
probe.on(script, looks)

function script:Create()
	self:Sleep(2)
	if not self.mine then return end
	self:WaitUntil(function() return self.left end, 35)
	self:Sleep(1)
	probe.look(self, "mended", self.landed)
	probe.done(self)
end
return script
