-- The ship that checks/carrier.lua's aircraft becomes: the same model, on the water.
local check = TA.Include("scripts/zchecklib.lua")
local script = TA.UnitScript{}
local arm5 = TA.Pieces("arm5")
local STEP = 20 / TA.UnitInfo("CORPT").buildTime

function script:BuildDone() self.built = true end

function script:Became(old, aircraft, boats)
	check.eq("the ship: a unit of the water", self:Layer(), "ground")
	check.eq("which does not fly", self:Flying(), false)
	check.eq("it carries the boats the aircraft built", #self:Carried(), boats)
	local x, _, z = self:Position()
	check.eq("GoTo", self:GoTo(x + 100, z), true)
	local job, why = self:Build("CORPT", arm5)
	check.ok("it begins a fifth boat", job ~= nil, why)
	TA.Sleep(2)
	local vx, _, vz = self:Velocity()
	check.ok("it sails", math.sqrt(vx * vx + vz * vz) > 10, vx .. " " .. vz)
	check.near("and builds as it sails", job and job:Progress(), 60 * STEP, 2 * STEP)
	local nx = self:Position()
	check.ok("it has come some way", nx - x > 15, nx - x)
	self:Halt()
	TA.Sleep(0.3)
	check.ok("the fifth boat is not finished yet", job and job:Progress() < 1 and not self.built, job and job:Progress())
	local up, no = self:Become(aircraft, "up", boats, job and job:Progress())
	check.ok("and it becomes the aircraft again, with a build under way", up ~= nil and up.name == aircraft, no)
end

return script
