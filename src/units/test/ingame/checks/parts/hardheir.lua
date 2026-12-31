-- What takes the place of checks/hardbecome.lua's hull: a type with the same hardpoint.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
script.hardpoints = { turret2 = { holds = "extension", takes = { "@GUN@" } } }

local built, lost, heard = {}, {}, {}
function script:UnitFinished(unit, hardpoint) built[#built + 1] = { hardpoint = hardpoint, unit = unit } end
function script:UnitLost(unit, hardpoint) lost[#lost + 1] = hardpoint end
function script:Message(from, name, ...) heard[#heard + 1] = { name = name, from = from, ... } end

function script:Became(old, turret, health)
	self:Sleep(1)
	local mine = self:UnitOn("turret2")
	check.ok("the turret is on the new unit's hardpoint of the same name", mine == turret and mine and mine.role == "extension" and mine.progress == 1, mine and mine.role)
	check.ok("UnitFinished tells the new unit's script of it, once", #built == 1 and built[1].hardpoint == "turret2" and built[1].unit == turret, #built)
	local told = heard[1]
	check.ok("and Mounted tells the turret's script its new host", #heard == 1 and told.name == "mounted" and told.from == turret and told[1] == "turret2" and told[2] == true, #heard)
	check.eq("the old unit is gone", Game.Unit(old.id), nil)
	local now = Game.Unit(turret.id)
	check.ok("and the turret lives on, unhurt", now ~= nil and now.health == health, now and now.health)
	check.ok("its weapons are the new unit's to ask", type(mine.weapons) == "table" and mine.weapons[1] ~= nil)
	local ok, why = self:Remove(self:UnitOn("turret2"))
	self:Sleep(0.5)
	check.ok("and the new unit takes it off", ok == true and self:UnitOn("turret2") == nil and #lost == 1, why)
	check.done()
end

return script
