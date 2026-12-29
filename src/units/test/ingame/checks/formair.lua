-- carrier: ARMATLAS
-- stimulus: room
-- seconds: 34
-- set: Objectname=ARMATLAS canload=0 cruisealt=110 MaxVelocity=8 Acceleration=0.2 BrakeRate=1 TurnRate=700 BankScale=1
-- part: LOWC ARMATLAS none Objectname=ARMATLAS canload=0 cruisealt=30 MaxVelocity=2.5 Acceleration=0.1 BrakeRate=0.5 BankScale=0
-- script.forms between two aircraft, one fast and high, one slow and low: it goes on in the air, without
-- a jump, to where it was going. The slow one does not bank: in the middle of a turn it rolls level smoothly.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
script.forms = { high = { unit = "@SELF@", seconds = 1 }, low = { unit = "@LOWC@", seconds = 1 } }
local TICK = 1 / 30

local function speed(self) return math.sqrt(self.vx ^ 2 + self.vz ^ 2) end

local left, right = Game.Pieces("arm1", "arm2")       -- put out to its two sides, to see its roll by

local function roll(self)
	local ax, ay, az = self:PiecePosition(left)
	local bx, by, bz = self:PiecePosition(right)
	return math.deg(math.atan2(ay - by, math.sqrt((ax - bx) ^ 2 + (az - bz) ^ 2)))
end

local function change(self, form, seconds)
	local x, z = self.order and self.order.x, self.order and self.order.z
	check.ok("becomes " .. form, self:Become(form))
	local y, v, r, dy, dv, dr, down = self.y, speed(self), roll(self), 0, 0, 0, false
	for _ = 1, seconds * 30 do
		self:Sleep(TICK)
		dy, dv = math.max(dy, math.abs(self.y - y)), math.max(dv, math.abs(speed(self) - v))
		dr = math.max(dr, math.abs(roll(self) - r))
		y, v, r, down = self.y, speed(self), roll(self), down or self.layer ~= "air"
	end
	check.ok("no jump on the way to " .. form, dy <= 3 and dv <= 30, ("height %.1f speed %.1f"):format(dy, dv))
	check.ok("nor in its roll", dr <= 4, dr)
	check.eq("it stays in the air", down, false)
	check.ok("its order goes on", self.order and self.order.x and math.abs(self.order.x - x) < 2 and math.abs(self.order.z - z) < 2,
		self.order and ("%s to %s, %s for %d, %d"):format(self.order.kind, tostring(self.order.x), tostring(self.order.z), x, z))
end

function script:Create()
	self:Sleep(1)
	self:Move(left, "x", 40)
	self:Move(right, "x", -40)
	self:Sleep(TICK)
	local x, z = self.x, self.z
	self:GoTo(x + 600, z)
	check.ok("banks in its turn", self:WaitUntil(function() return math.abs(roll(self)) > 8 end, 4) ~= false, roll(self))
	change(self, "low", 3)
	-- over the highest ground near it, as an aircraft flies
	local function high()
		local ground = 0
		for dx = -128, 128, 32 do for dz = -128, 128, 32 do ground = math.max(ground, Game.GroundHeight(self.x + dx, self.z + dz) or 0) end end
		return self.y - ground
	end
	check.ok("low", self:WaitUntil(function() return high() < 60 end, 4) ~= false and self.y > Game.GroundHeight(self.x, self.z) + 5,
		("%.0f, at %.0f %.0f %.0f over %.0f"):format(high(), self.x, self.y, self.z, Game.GroundHeight(self.x, self.z)))
	check.ok("slow", speed(self) < 80, speed(self))
	change(self, "high", 2)
	check.ok("comes to where it was going", self:WaitUntil(function() return math.abs(self.x - x - 600) < 60 end, 12) ~= false, self.x - x)
	check.done()
end
return script
