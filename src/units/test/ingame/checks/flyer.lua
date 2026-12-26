-- carrier: ARMATLAS
-- stimulus: sky
-- seconds: 28
-- set: cruisealt=60 MaxVelocity=1 Acceleration=0.2 BrakeRate=0.5
-- An aircraft: its layer, taking off and landing by the script's word, the altitude it cruises
-- at and its limits, measured on the unit.
local check = TA.Include("scripts/zchecklib.lua")
local script = TA.UnitScript{}
local TICK = 1 / 30
local CRUISE = 60

local function speed(self)
	local x, _, z = self:Velocity()
	return math.sqrt(x * x + z * z)
end

local function mean(self, ticks)
	local sum = 0
	for _ = 1, ticks do
		TA.Sleep(TICK)
		sum = sum + speed(self)
	end
	return sum / ticks
end

local function height(self)
	local x, y, z = self:Position()
	return y - math.max(TA.GroundHeight(x, z), TA.WaterLevel())
end

local function sharpest(self, seconds)
	local most, last = 0, self:Heading()
	for _ = 1, seconds * 30 do
		TA.Sleep(TICK)
		local now = self:Heading()
		most = math.max(most, math.abs((now - last + 180) % 360 - 180))
		last = now
	end
	return most
end

local function away(self, x, z)
	local mx, _, mz = self:Position()
	return TA.Distance(mx - x, mz - z)
end

-- waits for the layer, up to `seconds`
local function layer(self, want, seconds)
	for _ = 1, seconds * 30 do
		if self:Layer() == want then return true end
		TA.Sleep(TICK)
	end
	return false
end

function script:Create()
	TA.Sleep(1)
	local x0, _, z0 = self:Position()
	if self:Flying() then
		self:Land()
		layer(self, "ground", 8)
	end
	check.eq("an aircraft that has landed: its layer", self:Layer(), "ground")
	check.eq("it does not fly", self:Flying(), false)
	local ok, why = self:Land()
	check.ok("it cannot land twice", ok == false and why == "the unit has landed", why)
	check.eq("an altitude is set on the ground as well", self:SetAltitude(60), true)
	check.eq("and lifted", self:SetAltitude(), true)
	check.eq("the game takes the word to hide the health bar", self:SetHealthBar(false), true)
	check.eq("and to show it again", self:SetHealthBar(true), true)

	check.eq("TakeOff answers true", self:TakeOff(), true)
	check.ok("it takes off", layer(self, "air", 6), self:Layer())
	check.eq("it flies", self:Flying(), true)
	ok, why = self:TakeOff()
	check.ok("it cannot take off twice", ok == false and why == "the unit is in the air", why)

	-- Out to a point, at the unit file's altitude over the land, which is level here.
	local bx, bz = x0 + 160, z0 - 100
	check.eq("GoTo refuses a point past the map's edge", self:GoTo(32000, bz), false)
	check.eq("GoTo answers true", self:GoTo(bx, bz), true)
	while away(self, bx, bz) > 120 do TA.Sleep(TICK) end
	check.near("it cruises at the unit file's altitude", height(self), CRUISE, 1)
	check.eq("level", select(2, self:Velocity()), 0)
	self:SetSpeedLimit(0.5)
	TA.Sleep(1)
	check.near("half the unit file's top speed", mean(self, 10), self.info.speed / 2, 1)
	self:SetSpeedLimit()
	TA.Sleep(1)
	check.ok("no limit: faster again", speed(self) > self.info.speed / 2 + 2, speed(self))
	while away(self, bx, bz) > 40 do TA.Sleep(TICK) end

	-- back, lower
	self:SetAltitude(25)
	self:GoTo(x0, z0)
	local turn = sharpest(self, 2)
	check.ok("it turns", turn > 0.5, turn)
	check.near("the script's altitude", height(self), 25, 1)
	while away(self, x0, z0) > 50 do TA.Sleep(TICK) end
	check.near("up to its goal", height(self), 25, 1)

	-- out again with a quarter of its turn rate, and no higher than the unit file says
	self:SetAltitude(500)
	check.eq("SetTurnLimit answers true", self:SetTurnLimit(0.25), true)
	self:GoTo(bx, bz)
	check.near("a quarter of its turn rate", sharpest(self, 3), turn / 4, turn / 12)
	self:SetTurnLimit()
	check.near("no higher than the unit file's altitude", height(self), CRUISE, 1)
	self:SetAltitude()

	-- home, and down
	self:GoTo(x0, z0)
	for _ = 1, 300 do
		if away(self, x0, z0) < 50 then break end
		TA.Sleep(TICK)
	end
	check.eq("Land answers true", self:Land(), true)
	check.ok("it lands", layer(self, "ground", 10), self:Layer())
	check.near("on the ground", height(self), 0, 4)
	check.eq("it flies no more", self:Flying(), false)
	check.done()
end

return script
