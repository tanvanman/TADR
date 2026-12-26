-- stimulus: move
-- seconds: 12
-- expect: ^note 
-- What a script reads of its unit, of the map and of the unit types, against what the game itself
-- says another way: the unit's place against its base piece's, its heading and its velocity against
-- the way it goes, its order against where it was sent.
local check = TA.Include("scripts/zchecklib.lua")
local script = TA.UnitScript{}
local base = TA.Pieces("base")

local function note(...)
	local t = { ... }
	for i = 1, #t do t[i] = type(t[i]) == "number" and string.format("%.2f", t[i]) or tostring(t[i]) end
	print("note " .. table.concat(t, " "))
end

function script:Create()
	check.eq("self.name is the type's name", self.name, self.info.name)
	check.ok("self.id is the unit's number", type(self.id) == "number" and self.id > 0, self.id)
	check.eq("self.mine: its owner plays on this machine", self.mine, true)
	check.ok("self.info has the type's facts", self.info.health > 0 and self.info.mobile == true and self.info.flies == false and self.info.speed > 0,
		self.info.health)
	local p = self:Player()
	check.ok("self:Player() is its owner", p and p.id >= 1 and p.id <= 10 and #p.name > 0 and p.alive == true, p and p.name)
	check.ok("whose economy the script is told, for it is this machine's", p and p.metal and p.metal.storage > 0 and p.energy.stored >= 0)
	note("player", p.id, p.name, p.relation, p.side, p.ai)

	local x, y, z = self:Position()
	local px, py, pz = self:PiecePosition(base)
	check.near("the unit is where its base piece is: x", x, px, 2)
	check.near("z", z, pz, 2)
	check.near("it stands on the ground", y, math.max(TA.GroundHeight(x, z), TA.WaterLevel()), 3)
	check.ok("TA.WaterLevel is a height", type(TA.WaterLevel()) == "number" and TA.WaterLevel() >= 0, TA.WaterLevel())
	local vx, vy, vz = self:Velocity()
	check.near("standing, it has no velocity", math.abs(vx) + math.abs(vy) + math.abs(vz), 0, 0.01)

	local me = TA.Unit(self.id)
	check.ok("TA.Unit(self.id) is this unit", me and me.id == self.id and me.name == self.name and me.mine == true, tostring(me))
	check.ok("with its health", me and me.health and me.health > 0 and me.health <= me.maxHealth and me.maxHealth == self.info.health)
	local ox, oy, oz = me:Position()
	check.ok("and its place", ox == x and oy == y and oz == z)
	check.ok("there is no unit 30000", TA.Unit(30000) == nil)
	check.ok("TA.Unit of what is no number is an error", not pcall(TA.Unit, "one"))

	local com = TA.UnitInfo("armcom")
	check.ok("TA.UnitInfo by name, whatever the case", com and com.name == "ARMCOM" and com.builds == true and com.health > 1000, com and com.name)
	check.ok("none for a name there is not", TA.UnitInfo("nosuchunit") == nil)
	local fliers = TA.UnitInfo({ flies = true, side = "ARM" }, "-speed")
	check.ok("a filter gives the types that fit, sorted", #fliers > 3 and fliers[1].speed >= fliers[#fliers].speed and fliers[1].flies, #fliers)

	-- the scenario orders the unit along +x a tick or so after it is made
	local moving = TA.WaitUntil(function() local a = self:Velocity() return math.abs(a) > 1 end, 6)
	check.ok("ordered to move, it gets a velocity", moving)
	TA.Sleep(1)
	local x0, _, z0 = self:Position()
	TA.Sleep(1)
	local x1, _, z1 = self:Position()
	vx, vy, vz = self:Velocity()
	local way = TA.Angle(x1 - x0, z1 - z0)
	local o = self:Order()
	note("moving", vx, vy, vz, "heading", self:Heading(), "way", way, "order", o and o.kind, o and o.x, o and o.z)
	check.turned("its velocity points the way its place changes", TA.Angle(vx, vz), way, 3)
	check.ok("and is no slower than the second before, while it gathers speed", TA.Distance(vx, vz) >= TA.Distance(x1 - x0, z1 - z0) - 0.5,
		TA.Distance(vx, vz) .. " " .. TA.Distance(x1 - x0, z1 - z0))
	check.near("at no more than the type's speed", math.min(TA.Distance(vx, vz), self.info.speed + 1), TA.Distance(vx, vz), 0.01)
	check.turned("self:Heading() is where it goes, as TA.Angle counts", self:Heading(), way, 12)
	check.ok("self:Order() is the order it has", o and type(o.kind) == "string" and #o.kind > 0, o and o.kind)
	check.ok("and its point is where it was sent: 160 along x and 64 along z", o and math.abs(o.x - (x + 160)) < 24 and math.abs(o.z - (z + 64)) < 24,
		o and (o.x - x) .. " " .. (o.z - z))
	check.done()
end
