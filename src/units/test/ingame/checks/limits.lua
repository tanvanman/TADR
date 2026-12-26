-- carrier: ARMFAV
-- stimulus: room
-- seconds: 24
-- set: MaxVelocity=1.5 Acceleration=0.5 BrakeRate=0.5 TurnRate=600
-- The limits a script sets on how its unit moves, measured on the unit; GoTo and Halt.
local check = TA.Include("scripts/zchecklib.lua")
local script = TA.UnitScript{}
local TICK = 1 / 30

local function speed(self)
	local x, _, z = self:Velocity()
	return math.sqrt(x * x + z * z)
end

-- the mean speed over `ticks`
local function mean(self, ticks)
	local sum = 0
	for _ = 1, ticks do
		TA.Sleep(TICK)
		sum = sum + speed(self)
	end
	return sum / ticks
end

-- the largest turn of one tick, in degrees, over `seconds`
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

function script:OrderChanged(order)
	self.orders = (self.orders or 0) + 1
	self.last = order
end

function script:Create()
	local x0, _, z0 = self:Position()
	local top = self.info.speed
	check.near("the unit file's top speed", top, 45, 0.01)

	local ok, why = self:SetAltitude(50)
	check.ok("a unit of the ground has no altitude", ok == false and tostring(why):find("is no aircraft", 1, true), why)
	ok, why = self:Land()
	check.ok("nor does it land", ok == false and tostring(why):find("is no aircraft", 1, true), why)
	ok, why = self:TakeOff()
	check.ok("or take off", ok == false and tostring(why):find("is no aircraft", 1, true), why)
	check.fails("a limit is a part of the whole", "0 to 1", self.SetSpeedLimit, self, 1.5)

	-- no limit, half, the whole, none again
	check.eq("GoTo answers true", self:GoTo(x0 + 225, z0), true)
	TA.Sleep(1)
	local free = mean(self, 10)
	check.near("with no limit it runs at its top speed", free, top, 1.5)
	check.ok("the order is the script's", self.last ~= nil and math.abs(self.last.x - (x0 + 225)) < 1 and math.abs(self.last.z - z0) < 1,
		self.last and self.last.kind .. " " .. self.last.x .. " " .. self.last.z)
	check.eq("SetSpeedLimit answers true", self:SetSpeedLimit(0.5), true)
	TA.Sleep(0.5)
	check.near("half its top speed", mean(self, 10), top / 2, 1.5)
	self:SetSpeedLimit(1)
	TA.Sleep(0.5)
	check.near("a limit of 1 is no limit", mean(self, 10), free, 0.01)
	self:SetSpeedLimit(0)
	TA.Sleep(0.5)
	check.near("a limit of 0 holds it", mean(self, 5), 0, 0.01)
	check.ok("its order waits", self:Order() ~= nil and self:Order().kind == self.last.kind, self:Order() and self:Order().kind)
	check.eq("no value lifts the limit", self:SetSpeedLimit(), true)
	TA.Sleep(0.6)
	check.near("and it runs again", mean(self, 5), top, 1.5)

	-- Halt: the order the script gave ends, the unit stops
	local seen = self.orders
	check.eq("Halt answers true", self:Halt(), true)
	TA.Sleep(1)
	check.near("it stops", speed(self), 0, 0.01)
	check.ok("OrderChanged told of it", self.orders > seen, self.orders)
	check.eq("Halt with no order of the script's is true as well", self:Halt(), true)

	-- back to where it began, then about again with a quarter of its turn rate
	self:GoTo(x0, z0)
	local turn = sharpest(self, 2)
	check.near("it turns at the unit file's rate", turn, 600 * 360 / 65536, 0.2)
	for _ = 1, 150 do
		if away(self, x0, z0) < 12 then break end
		TA.Sleep(TICK)
	end
	check.ok("GoTo brings it there", away(self, x0, z0) < 12, away(self, x0, z0))
	TA.Sleep(1.5)
	check.eq("SetTurnLimit answers true", self:SetTurnLimit(0.25), true)
	self:GoTo(x0 + 150, z0 - 60)
	check.near("a quarter of its turn rate", sharpest(self, 3), turn / 4, 0.1)
	self:SetTurnLimit()
	self:Halt()
	check.done()
end

return script
