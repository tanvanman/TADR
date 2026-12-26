-- carrier: ARMCK
-- stimulus: repair
-- seconds: 16
-- expect: ^note 
-- A builder: told where its work is, it says when it stands ready, and only then is it asked where the spray comes from.
local check = TA.Include("scripts/zchecklib.lua")
local script = TA.UnitScript{}
local turret, nozzle = TA.Pieces("turret", "nozzle")

function script:StartBuilding(heading, pitch)
	if self.told then return end
	self.told = true
	check.ok("StartBuilding gets the heading to the work, in degrees", type(heading) == "number" and heading >= -180 and heading <= 360, heading)
	check.ok("and the pitch", type(pitch) == "number" and pitch >= -180 and pitch <= 360, pitch)
	TA.Log(("note the work is at +x of a unit that faces 0: heading %s, pitch %s"):format(heading, pitch))
	check.eq("the unit is not in its build stance yet", self:BuildStance(), false)
	self:Turn(turret, "y", heading, 160)
	self:WaitTurn(turret, "y")
	TA.Sleep(1)
	check.eq("and is not asked for the spray's piece before it says so", self.sprays, nil)
	self:SetBuildStance(true)
	self.ready = TA.GameTime()
	check.eq("SetBuildStance(true) is read back", self:BuildStance(), true)
end

function script:NanoFrom()
	self.sprays = (self.sprays or 0) + 1
	return nozzle
end

function script:StopBuilding()
	if self.stopped then return end
	self.stopped = true
	check.ok("StopBuilding comes once the work is done", self.ready ~= nil and TA.GameTime() > self.ready, self.ready)
	check.ok("and the game asked NanoFrom while it worked", (self.sprays or 0) > 10, self.sprays)
	self:SetBuildStance(false)
	check.done()
end
