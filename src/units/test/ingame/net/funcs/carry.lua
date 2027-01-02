-- carrier: ARMTHOVR
-- beside: mine ARMPW 96 0
-- seconds: 30
-- refused: self:Attach
-- see arrived: seat ARMPW -> self:Attach script:UnitArrived
-- see aboard: passenger link carried true 1
-- see off: same 4 -> self:Detach
-- see left: seat ARMPW -> script:UnitLeft
-- see alone: nil 0 ground
-- see done: yes
-- A passenger, taken from beside the unit and set down on its other side.
local probe = Game.Include("scripts/znprobe.lua")
local script = Game.UnitScript{}
script.hardpoints = { link = { holds = "passenger", takes = { "ARMPW" } } }
local looks = {}

function script:UnitArrived(unit, hardpoint) probe.note(self, "arrived", hardpoint == "link" and "seat", unit.name) end
function script:UnitLeft(unit, hardpoint) probe.note(self, "left", hardpoint == "link" and "seat", unit.name) end
function looks.aboard(self, unit) return unit.role, unit.hardpoint, unit.layer, unit.host == self, #Game.Units{ host = self } end
function looks.off(self, unit) return unit.x, unit.z end
function looks.alone(self, unit) return unit.host, #Game.Units{ host = self }, unit.layer end
probe.on(script, looks, { ["self:Attach"] = function(self, unit) return self:Attach(unit, "link") end })

function script:Became()
	self:Sleep(1)
	if not self.mine then return end
	local unit = Game.Units{ near = self, within = 200, name = "ARMPW" }[1]
	self:Send(self, "look", "refused", unit)
	self:Sleep(1)
	self:Attach(unit)
	probe.look(self, "aboard", unit)
	for _, to in ipairs{ { -90, 0 }, { 0, 90 }, { 0, -90 } } do
		if self:Detach(unit, self.x + to[1], self.z + to[2]) then break end
	end
	self:Sleep(1)
	probe.look(self, "off", unit)
	probe.look(self, "alone", unit)
	probe.done(self)
end
return script
