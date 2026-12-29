-- carrier: ARMSH
-- sea: yes
-- stimulus: room
-- seconds: 46
-- set: FootprintX=3 FootprintZ=3 Objectname=ARMSH MaxVelocity=2 Acceleration=0.05 BrakeRate=0.05 TurnRate=500
-- part: BOAT CORPT none Objectname=ARMSH FootprintX=3 FootprintZ=3 WaterLine=2 MaxVelocity=1.5 Acceleration=0.05 BrakeRate=0.05 TurnRate=400 MaxDamage=2000
-- part: SUBM ARMSUB none Objectname=ARMSH FootprintX=4 FootprintZ=4 WaterLine=28 MaxVelocity=1 Acceleration=0.05 BrakeRate=0.05 TurnRate=300
-- part: AIRC ARMATLAS none Objectname=ARMSH FootprintX=3 FootprintZ=3 Amphibious=1 Floater=1 WaterLine=2 MaxWaterDepth=255 MaxSlope=255 cruisealt=80 MaxVelocity=5 Acceleration=0.1
-- script.forms: one unit hovers, sails, dives and flies in turn while it goes on with one patrol. At
-- no tick does its height, its speed or its heading jump. The other forms' units have no script file.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
script.forms = {
	hover = { unit = "@SELF@", seconds = 2 },
	sea = { unit = "@BOAT@", seconds = 1 },
	deep = { unit = "@SUBM@", seconds = 2 },
	air = { unit = "@AIRC@" },
}
local UNITS = { hover = "@SELF@", sea = "@BOAT@", deep = "@SUBM@", air = "@AIRC@" }
local TICK = 1 / 30

local function speed(self) return math.sqrt(self.vx ^ 2 + self.vz ^ 2) end

-- the largest step of a tick, of its height, its speed and its heading, until `seconds` are over
local function steps(self, seconds)
	local y, v, h, dy, dv, dh = self.y, speed(self), self.heading, 0, 0, 0
	for _ = 1, seconds * 30 do
		self:Sleep(TICK)
		local ny, nv, nh = self.y, speed(self), self.heading
		dy, dv = math.max(dy, math.abs(ny - y)), math.max(dv, math.abs(nv - v))
		dh = math.max(dh, math.abs((nh - h + 180) % 360 - 180))
		y, v, h = ny, nv, nh
	end
	return dy, dv, dh
end

local function change(self, form, seconds, low, high)
	local from, id = self.name, self.id
	local got, why = self:Become(form)
	check.ok("becomes " .. form, got == self, why)
	check.eq("it is what it was until its turn is over", self.name, from)
	local dy, dv, dh = steps(self, seconds)
	check.eq("is the unit of " .. form, self.name, UNITS[form])
	check.ok("the same unit", self.id == id and self.mark == "kept", self.id)
	check.ok("no jump on the way to " .. form, dy <= 5 and dv <= 9 and dh <= 6, ("height %.1f speed %.1f heading %.1f"):format(dy, dv, dh))
	check.ok("the height of " .. form, self.y - Game.waterLevel >= low and self.y - Game.waterLevel <= high, self.y - Game.waterLevel)
	check.eq("the patrol goes on", self.order and self.order.kind, "Patrolling")
	check.ok("it moves", speed(self) > 5, speed(self))
end

function script:Create()
	self:Sleep(1)
	self.mark = "kept"
	local x, z = self.x, self.z
	self:Patrol({ { x + 700, z }, { x, z } })
	self:Sleep(3)
	local most, health = self.maxHealth, self.health
	change(self, "sea", 4, -6, 6)
	check.near("its health in proportion", self.health / self.maxHealth, health / most, 0.01)
	check.ok("of the new unit's", self.maxHealth ~= most, self.maxHealth)
	change(self, "deep", 5, -60, -12)
	change(self, "sea", 5, -6, 6)
	change(self, "air", 6, 40, 200)
	check.eq("in the air", self.layer, "air")
	change(self, "sea", 5, -6, 6)
	check.eq("and not any more", self.layer, "ground")
	change(self, "air", 4, 30, 200)
	change(self, "hover", 5, -4, 14)
	check.eq("the form it has: nothing changes", self:Become("hover"), self)
	-- two in one turn: the last counts
	self:Become("deep")
	self:Become("sea")
	self:Sleep(0.1)
	check.eq("the last asked for", self.name, "@BOAT@")
	self:Become("deep")
	self:Become("sea")
	self:Sleep(0.1)
	check.eq("and back to what it is: no change", self.name, "@BOAT@")
	check.done()
end
return script
