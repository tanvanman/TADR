-- carrier: ARMFAV
-- stimulus: room
-- seconds: 4
-- set: MaxVelocity=1.5 Acceleration=0.5 BrakeRate=0.5 TurnRate=600
-- loaded: 5 the limits a script set are in force again, and can be lifted
-- The limits in a saved game. In the game as it starts the script halves the unit's speed and
-- quarters its turn rate, and leaves them so; abtest.py's `saved` step saves the game, loads it
-- in a game started afresh, and must read the checks Loaded makes there.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
local TICK = 1 / 30

-- the mean speed over `ticks`
local function mean(self, ticks)
	local sum = 0
	for _ = 1, ticks do
		self:Sleep(TICK)
		local x, z = self.vx, self.vz
		sum = sum + math.sqrt(x * x + z * z)
	end
	return sum / ticks
end

-- the largest turn of one tick, in degrees, over `seconds`
local function sharpest(self, seconds)
	local most, last = 0, self.heading
	for _ = 1, seconds * 30 do
		self:Sleep(TICK)
		local now = self.heading
		most = math.max(most, math.abs((now - last + 180) % 360 - 180))
		last = now
	end
	return most
end

function script:Create()
	self:Sleep(0.1)
	if self.wasLoaded then return end           -- the game from the save: Loaded makes the checks
	check.eq("SetSpeedLimit(0.5)", self:SetSpeedLimit(0.5), true)
	check.eq("SetTurnLimit(0.25)", self:SetTurnLimit(0.25), true)
	local x, z = self.x, self.z
	self:GoTo(x, z + 70)                        -- down the map, as it faces
	self:Sleep(1.5)
	check.near("it goes at half the unit file's speed", mean(self, 15), 22.5, 1)
	self:Halt()
	check.done()
end

function script:Loaded()
	self.wasLoaded = true
	self:Start(function(self)
		self:Sleep(0.5)
		local x, z = self.x, self.z
		check.eq("GoTo in the loaded game", self:GoTo(x, z + 90), true)
		self:Sleep(1.5)
		check.near("it goes at half its speed still", mean(self, 15), 22.5, 1)
		self:GoTo(x, z - 60)                    -- about
		check.near("and turns at a quarter of its rate", sharpest(self, 2), 600 * 360 / 65536 / 4, 0.1)
		check.ok("both limits are lifted", self:SetSpeedLimit() == true and self:SetTurnLimit() == true)
		self:GoTo(x, z + 140)
		local fastest = 0                       -- it turns about first, and is there within four seconds
		for _ = 1, 120 do
			self:Sleep(TICK)
			local vx, vz = self.vx, self.vz
			fastest = math.max(fastest, math.sqrt(vx * vx + vz * vz))
		end
		check.near("and it goes at the unit file's speed", fastest, 45, 1.5)
		check.done()
	end)
end

return script
