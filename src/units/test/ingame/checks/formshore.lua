-- carrier: CORPT
-- sea: yes
-- stimulus: shore
-- seconds: 90
-- set: MaxVelocity=2 Acceleration=0.1 BrakeRate=0.1
-- part: LAND ARMCROC none Objectname=CORPT MaxVelocity=1.5 Acceleration=0.1 BrakeRate=0.1
-- part: DEEP ARMSUB none Objectname=CORPT MaxVelocity=1.5
-- script.forms over a shore, the example of docs/lua-unit-scripts.md: a boat ordered inland stops in the
-- shallows, puts its legs out and walks; ordered back to sea it walks in, floats and sails. Then it dives.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
local base = Game.Pieces("base")
script.forms = {
	sea  = { unit = "@SELF@", seconds = 1.5 },
	deep = { unit = "@DEEP@", seconds = 3 },
	land = { unit = "@LAND@", seconds = 2 },
}

local function depth(x, z) return Game.waterLevel - Game.GroundHeight(x, z) end
local function underway(self) return self.order and self.order.x ~= nil end
local function speed(self) return math.sqrt(self.vx ^ 2 + self.vz ^ 2) end

-- An order that ends at the shore is over: the script remembers where the unit was to go.
function script:OrderChanged(order)
	if order and order.x then self.goal = { x = order.x, z = order.z } end
end

function script:Change(form)
	self:SetSpeedLimit(0)
	self:WaitUntil(function() return speed(self) < 1 end, 5)
	self.stood = speed(self)
	self:Sleep(1)                               -- here the legs come out or go in
	local done, why = self:Become(form)
	self:SetSpeedLimit(1)
	if done then
		self.form = form
		if not underway(self) then self:GoTo(self.goal.x, self.goal.z) end
	end
	return done, why
end

function script:Shores()
	while true do
		self:Sleep(0.2)
		local goal, here = self.goal, depth(self.x, self.z)
		if goal and self.form == "sea" and depth(goal.x, goal.z) < 0 and (here < 16 or not underway(self)) then
			self.said = select(2, self:Change("land"))
		elseif goal and self.form == "land" and depth(goal.x, goal.z) > 12 and here > 12 then
			self.said = select(2, self:Change("sea"))
		end
	end
end

local function near(self, x, z, by) return (self.x - x) ^ 2 + (self.z - z) ^ 2 < by ^ 2 end

function script:Create()
	self.form = "sea"
	self:Sleep(0.5)
	self:Start(self.Shores)
	local x, z, id = self.x, self.z, self.id
	local tx, tz
	local least = 1000
	for _, way in ipairs{ { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } } do     -- the shore the unit was put beside: the gentlest way to dry land
		local ax, az = x + way[1] * 352, z + way[2] * 352
		if ax > 100 and az > 100 and depth(ax, az) < 0 then
			local steepest = 0
			for at = 0, 336, 16 do
				for side = -32, 32, 16 do
					local px, pz = x + way[1] * at + way[2] * side, z + way[2] * at + way[1] * side
					steepest = math.max(steepest, math.abs(depth(px, pz) - depth(px + way[1] * 16, pz + way[2] * 16)))
				end
			end
			if steepest < least then least, tx, tz = steepest, ax, az end
		end
	end
	check.ok("there is land beside it", tx)
	if not tx then return check.done() end
	self:GoTo(tx, tz)
	local walked
	local came = self:WaitUntil(function()
		if self.form == "land" and not walked then walked = depth(self.x, self.z) end
		return near(self, tx, tz, 60) and depth(self.x, self.z) < 0
	end, 35)
	check.ok("it is inland", came, ("%s %.0f,%.0f for %.0f,%.0f depth %.0f said %s"):format(self.name, self.x, self.z, tx, tz, depth(self.x, self.z), tostring(self.said)))
	check.eq("on its legs", self.name, "@LAND@")
	check.ok("which came out in the water, as it stood", walked and walked > 0 and self.stood < 1, tostring(walked) .. " " .. tostring(self.stood))
	check.ok("on the ground, not above or under it", math.abs(self.y - Game.GroundHeight(self.x, self.z)) < 6, self.y - Game.GroundHeight(self.x, self.z))
	self:GoTo(x, z)
	check.ok("and back at sea", self:WaitUntil(function() return near(self, x, z, 60) end, 35),
		("%s %.0f,%.0f for %.0f,%.0f depth %.0f said %s"):format(self.name, self.x, self.z, x, z, depth(self.x, self.z), tostring(self.said)))
	check.eq("afloat", self.name, "@SELF@")
	check.ok("at the water's level", math.abs(self.y - Game.waterLevel) < 8, self.y - Game.waterLevel)
	check.eq("dives", self:Become("deep"), self)
	self:Sleep(4)
	check.ok("under it", self.y < Game.waterLevel - 10, self.y - Game.waterLevel)
	check.eq("the same unit all the way", self.id, id)
	check.done()
end
return script
