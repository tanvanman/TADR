-- seconds: 5
-- expect: ^note 
-- COB's values under their names: set and read back; the standing orders; the map under the unit.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
local base, flare, turret, barrel = Game.Pieces("base", "flare", "turret", "barrel")

function script:Activate() self.activated = (self.activated or 0) + 1 end
function script:Deactivate() self.deactivated = (self.deactivated or 0) + 1 end

function script:Create()
	for name, field in pairs{ Armored = "armored", Busy = "busy", BuildStance = "buildStance", BuggerOff = "buggerOff" } do
		local set = self["Set" .. name]
		check.eq(field .. " is false at first", self[field], false)
		set(self, true)
		check.eq("Set" .. name .. "(true) is read back", self[field], true)
		set(self, false)
		check.eq("Set" .. name .. "(false) too", self[field], false)
		check.fails(field .. " is not written", "self:Set" .. name, function() self[field] = true end)
	end

	local was = self.on
	self:SetOn(true)
	check.eq("SetOn(true) is read back at once", self.on, true)
	self:Sleep(0.2)
	check.eq("and the game starts Activate, once", self.activated, was and nil or 1)
	self:SetOn(false)
	self:Sleep(0.2)
	check.eq("SetOn(false) starts Deactivate", self.deactivated, 1)
	check.eq("and self.on reads false", self.on, false)

	check.eq("the number 20 is Armored", self:Get(20), 0)
	self:Set(20, 1)
	check.eq("what Set writes by number, the field reads", self.armored, true)
	self:SetArmored(false)
	check.eq("and the other way round", self:Get(20), 0)
	check.eq("health by number is COB's percent", self:Get(4), 100)
	check.eq("the standing move order", self.moveState, "hold")
	check.eq("the standing fire order", self.fireState, "hold")
	check.fails("Get without a number", nil, self.Get, self)
	check.fails("Get of a fraction", nil, self.Get, self, 1.5)
	check.fails("Get of a number past 32 bits", nil, self.Get, self, 2 ^ 40)
	check.fails("Set without a value", nil, self.Set, self, 20)
	check.fails("SetBusy without a value", nil, self.SetBusy, self)

	local x, y, z = self:PiecePosition(base)
	check.near("the ground under the unit is where it stands", Game.GroundHeight(x, z), y, 3)
	check.fails("a point off the map is an error", "a point of the map is expected", Game.GroundHeight, -500, 100)
	local mx, mz = self.x, self.z
	check.near("DistanceTo a point", self:DistanceTo(mx + 3, mz + 4), 5, 1e-6)
	check.near("a far one", self:DistanceTo(mx + 30000, mz + 40000), 50000, 1e-3)
	check.eq("and the unit itself", self:DistanceTo(Game.Unit(self.id)), 0)
	-- COB's ATAN: 0 looks down the map (z grows), and the angle grows towards x.
	check.turned("AngleTo towards +z", self:AngleTo(mx, mz + 1), 0, 0.01)
	check.turned("AngleTo towards +x", self:AngleTo(mx + 1, mz), 90, 0.01)
	check.turned("AngleTo towards -z", self:AngleTo(mx, mz - 1), 180, 0.01)
	check.turned("AngleTo towards -x", self:AngleTo(mx - 1, mz), -90, 0.01)
	check.turned("AngleTo between the two", self:AngleTo(mx + 300, mz + 300), 45, 0.01)
	check.turned("AngleTo of a tiny step", self:AngleTo(mx + 0.001, mz + 0.001), 45, 0.01)
	check.eq("AngleTo of no step", self:AngleTo(mx, mz), 0)
	Game.Log("note on at first " .. tostring(was))
	check.done()
end
