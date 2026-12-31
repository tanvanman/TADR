-- The ship that checks/carrier.lua's aircraft becomes: the same model, on the water.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
local arm5 = Game.Pieces("arm5")
script.hardpoints = { arm5 = { holds = "build" } }
local STEP = 20 / Game.UnitInfo("CORPT").buildTime

function script:UnitFinished() self.built = true end

function script:Became(old, aircraft, boats)
	check.eq("the ship: a unit of the water", self.layer, "ground")
	check.eq("which does not fly", (self.layer == "air"), false)
	check.eq("it carries the boats the aircraft built", #Game.Units{ host = self }, boats)
	local x, z = self.x, self.z
	check.eq("GoTo", self:GoTo(x + 100, z), true)
	local boat, why = self:Build("CORPT", arm5)
	check.ok("it begins a fifth boat", boat, why)
	self:Sleep(2)
	local vx, vz = self.vx, self.vz
	check.ok("it sails", math.sqrt(vx * vx + vz * vz) > 10, vx .. " " .. vz)
	check.near("and builds as it sails", boat and boat.progress, 60 * STEP, 2 * STEP)
	local nx = self.x
	check.ok("it has come some way", nx - x > 15, nx - x)
	self:Halt()
	self:Sleep(0.3)
	check.ok("the fifth boat is not finished yet", boat and boat.progress < 1 and not self.built, boat and boat.progress)
	local up, no = self:Become(aircraft, "up", boats, boat and boat.progress)
	check.ok("and it becomes the aircraft again, with a build under way", up and up.name == aircraft, no)
end

return script
