-- stimulus: move
-- seconds: 12
-- expect: ^note 
-- What a script reads of its unit, of the map and of the unit types, against what the game itself
-- says another way: the unit's place against its base piece's, its heading and its velocity against
-- the way it goes, its order against where it was sent.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
local base = Game.Pieces("base")

local function length(x, z) return math.sqrt(x * x + z * z) end
local function heading(x, z) return math.deg(math.atan2(x, z)) end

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
	local p = self.owner
	check.ok("self.owner is its owner", p and p.id >= 1 and p.id <= 10 and #p.name > 0 and p.alive == true, p and p.name)
	check.ok("whose economy the script is told, for it is this machine's", p and p.metal and p.metal.storage > 0 and p.energy.stored >= 0)
	note("player", p.id, p.name, p.relation, p.side, p.ai)

	local x, y, z = self.x, self.y, self.z
	local px, py, pz = self:PiecePosition(base)
	check.near("the unit is where its base piece is: x", x, px, 2)
	check.near("z", z, pz, 2)
	check.near("it stands on the ground", y, math.max(Game.GroundHeight(x, z), Game.waterLevel), 3)
	check.ok("Game.waterLevel is a height", type(Game.waterLevel) == "number" and Game.waterLevel >= 0, Game.waterLevel)
	local vx, vy, vz = self.vx, self.vy, self.vz
	check.near("standing, it has no velocity", math.abs(vx) + math.abs(vy) + math.abs(vz), 0, 0.01)

	local me = Game.Unit(self.id)
	check.ok("Game.Unit(self.id) is this unit", me and me.id == self.id and me.name == self.name and me.mine == true, tostring(me))
	check.ok("with its health", me and me.health and me.health > 0 and me.health <= me.maxHealth and me.maxHealth == self.info.health)
	local ox, oy, oz = me.x, me.y, me.z
	check.ok("and its place", ox == x and oy == y and oz == z)
	check.ok("there is no unit 30000", Game.Unit(30000) == nil)
	check.ok("Game.Unit of what is no number is an error", not pcall(Game.Unit, "one"))

	local com = Game.UnitInfo("armcom")
	check.ok("Game.UnitInfo by name, whatever the case", com and com.name == "ARMCOM" and com.builds == true and com.health > 1000, com and com.name)
	check.ok("none for a name there is not", Game.UnitInfo("nosuchunit") == nil)
	local fliers = Game.UnitInfo({ flies = true, side = "ARM" }, "-speed")
	check.ok("a filter gives the types that fit, sorted", #fliers > 3 and fliers[1].speed >= fliers[#fliers].speed and fliers[1].flies, #fliers)

	-- the scenario orders the unit along +x a tick or so after it is made
	local moving = self:WaitUntil(function() local a = self.vx return math.abs(a) > 1 end, 6)
	check.ok("ordered to move, it gets a velocity", moving)
	self:Sleep(1)
	local x0, z0 = self.x, self.z
	self:Sleep(1)
	local x1, z1 = self.x, self.z
	vx, vy, vz = self.vx, self.vy, self.vz
	local way = heading(x1 - x0, z1 - z0)
	local o = self.order
	note("moving", vx, vy, vz, "heading", self.heading, "way", way, "order", o and o.kind, o and o.x, o and o.z)
	check.turned("its velocity points the way its place changes", heading(vx, vz), way, 3)
	check.ok("and is no slower than the second before, while it gathers speed", length(vx, vz) >= length(x1 - x0, z1 - z0) - 0.5,
		length(vx, vz) .. " " .. length(x1 - x0, z1 - z0))
	check.near("at no more than the type's speed", math.min(length(vx, vz), self.info.speed + 1), length(vx, vz), 0.01)
	check.turned("self.heading is where it goes, as AngleTo counts", self.heading, way, 12)
	check.ok("self.order is the order it has", o and type(o.kind) == "string" and #o.kind > 0, o and o.kind)
	check.ok("and its point is where it was sent: 160 along x and 64 along z", o and math.abs(o.x - (x + 160)) < 24 and math.abs(o.z - (z + 64)) < 24,
		o and (o.x - x) .. " " .. (o.z - z))
	check.done()
end
