-- What a script reads of its unit, of others, of the map and of the unit types (host_test.c, Reader).
local script = Game.UnitScript{}

local function order(self)
	local o = self.order
	if not o then return print("order none") end
	print("order", o.kind, o.unit, o.x, o.y, o.z)
end

function script:Create()
	print("self", self.id, self.name, self.mine, self.info.title, self.info.health, self.info.flies)
	print("health", self.health, self.maxHealth, self.progress, self.title, self.host, self.role, self.building)
	local p = self.owner
	print("player", p.id, p.name, p.relation, p.side, p.color, p.alive, p.metal.stored, p.metal.storage, p.metal.income, p.metal.use)
	print("place", self.x, self.y, self.z, self.heading, self.vx, self.vy, self.vz)
	order(self)
	local other = Game.Unit(9)
	print(other, other.id, other.name, other.title, other.owner.name, other.owner.id, other.health, other.maxHealth, other.mine, other.kills, other.x, other.y, other.z)
	print("hidden", other.on, other.order, other.queue, other.menu, other.longestReload, other.weapons, other.nosuch)
	print("unseen", Game.Unit(10) == nil)
	print("got", self:Get(7, other), self:Get(7, 5), self:Get(7), pcall(self.Get, self, 7, {}))
	print("water", Game.waterLevel, Game.paused, Game.time > 0)
	print("far", self:DistanceTo(other), other:DistanceTo(self), other:DistanceTo(900, 960), self:AngleTo(other))
	local all = Game.Players()
	print("players", #all, all[2] == p, Game.Player(3).name, Game.Player(3).relation, Game.Player(3).metal, Game.Player(9), all[3] == other.owner, all[2] == all[3])
	print("written", pcall(function() self.health = 5 end))
	print("setter", pcall(function() self.on = true end))
	print("theirs", pcall(function() p.name = "me" end))
	print("clock", pcall(function() Game.time = 0 end))
	local plane = Game.UnitInfo("plane")
	print("info", plane.name, plane.title, plane.health, plane.flies, Game.UnitInfo("nosuch") == nil, other.info == plane)
	local fliers = Game.UnitInfo({ flies = true })
	print("fliers", #fliers, fliers[1].name)
	local all = Game.UnitInfo({ mobile = true }, "-speed")
	print("sorted", all[1].name, all[2].name)
	print("nomenus", plane.makes ~= nil or pcall(Game.UnitInfo, { canBuild = "plane" }))
end

function script:Activate()
	order(self)
	print("mine", self.mine)
end

function script:UnitArrived(unit, hardpoint)
	print("landed", unit, hardpoint, unit.role, unit.hardpoint, #Game.Units{ host = self, role = { "aircraft", "passenger" } }, #Game.Units{ host = self, flies = true })
end

function script:UnitLeft(unit, hardpoint) print("tookoff", unit, hardpoint) end
function script:UnitLost(unit, hardpoint) print("gone", unit, hardpoint, unit.name) end

function script:CanCallIn(aircraft)
	print("callin", aircraft)
	if aircraft.id == 13 then error("no room") end
	return aircraft.id == 9
end

-- Filters: what is no filter is an error.
function script:Deactivate()
	for what, filter in pairs{ owner = { owner = "foe" }, owners = { owner = {} }, near = { near = 100 }, within = { within = 5 }, role = { role = "tank" },
			host = { host = 5 }, builder = { builder = "me" }, selected = { selected = true }, unknown = { colour = "red" }, category = { category = {} }, name = { name = 5 }, listed = { "tank" } } do
		print("filter " .. what, pcall(Game.Units, filter))
	end
end
