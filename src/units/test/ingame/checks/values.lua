-- seconds: 5
-- expect: ^note 
-- COB's values under their names: set and read back; the standing orders; the map under the unit.
local check = TA.Include("scripts/zchecklib.lua")
local script = TA.UnitScript{}
local base, flare, turret, barrel = TA.Pieces("base", "flare", "turret", "barrel")

function script:Activate() self.activated = (self.activated or 0) + 1 end
function script:Deactivate() self.deactivated = (self.deactivated or 0) + 1 end

function script:Create()
	for _, name in ipairs{ "Armored", "Busy", "BuildStance", "BuggerOff" } do
		local get, set = self[name], self["Set" .. name]
		check.eq(name .. " is false at first", get(self), false)
		set(self, true)
		check.eq("Set" .. name .. "(true) is read back", get(self), true)
		set(self, false)
		check.eq("Set" .. name .. "(false) too", get(self), false)
	end

	local was = self:On()
	self:SetOn(true)
	check.eq("SetOn(true) is read back at once", self:On(), true)
	TA.Sleep(0.2)
	check.eq("and the game starts Activate, once", self.activated, was and nil or 1)
	self:SetOn(false)
	TA.Sleep(0.2)
	check.eq("SetOn(false) starts Deactivate", self.deactivated, 1)
	check.eq("and On reads false", self:On(), false)

	check.eq("the number 20 is Armored", self:Get(20), 0)
	self:Set(20, 1)
	check.eq("what Set writes by number, the named function reads", self:Armored(), true)
	self:SetArmored(false)
	check.eq("and the other way round", self:Get(20), 0)
	check.eq("health by number is COB's percent", self:Get(4), 100)
	check.eq("the standing move order", self:MoveState(), "hold")
	check.eq("the standing fire order", self:FireState(), "hold")
	check.fails("Get without a number", nil, self.Get, self)
	check.fails("Get of a fraction", nil, self.Get, self, 1.5)
	check.fails("Get of a number past 32 bits", nil, self.Get, self, 2 ^ 40)
	check.fails("Set without a value", nil, self.Set, self, 20)
	check.fails("SetBusy without a value", nil, self.SetBusy, self)

	local x, y, z = self:PiecePosition(base)
	check.near("the ground under the unit is where it stands", TA.GroundHeight(x, z), y, 3)
	check.fails("a point off the map is an error", "a point of the map is expected", TA.GroundHeight, -500, 100)
	check.near("TA.Distance(3, 4)", TA.Distance(3, 4), 5, 1e-9)
	check.near("TA.Distance of a long step", TA.Distance(30000, 40000), 50000, 1e-6)
	-- COB's ATAN: 0 looks down the map (z grows), and the angle grows towards x.
	check.turned("TA.Angle towards +z", TA.Angle(0, 1), 0, 0.01)
	check.turned("TA.Angle towards +x", TA.Angle(1, 0), 90, 0.01)
	check.turned("TA.Angle towards -z", TA.Angle(0, -1), 180, 0.01)
	check.turned("TA.Angle towards -x", TA.Angle(-1, 0), -90, 0.01)
	check.turned("TA.Angle between the two", TA.Angle(300, 300), 45, 0.01)
	check.turned("TA.Angle of a tiny step", TA.Angle(0.001, 0.001), 45, 0.01)
	check.eq("TA.Angle of no step", TA.Angle(0, 0), 0)
	TA.Log(("note angles +z %s +x %s -z %s -x %s; on at first %s"):format(TA.Angle(0, 1), TA.Angle(1, 0), TA.Angle(0, -1), TA.Angle(-1, 0), tostring(was)))
	check.done()
end
