-- What a script reads of its unit, of others, of the map and of the unit types (host_test.c, Reader).
local script = TA.UnitScript{}

local function order(self)
	local o = self:Order()
	if not o then return print("order none") end
	print("order", o.kind, o.unit, o.x, o.y, o.z)
end

function script:Create()
	print("self", self.id, self.name, self.mine, self.info.title, self.info.health, self.info.flies)
	local p = self:Player()
	print("player", p.id, p.name, p.relation, p.side, p.color, p.alive, p.metal.stored, p.metal.storage, p.metal.income, p.metal.use)
	local x, y, z = self:Position()
	local vx, vy, vz = self:Velocity()
	print("place", x, y, z, self:Heading(), vx, vy, vz)
	order(self)
	local other = TA.Unit(9)
	print(other, other.id, other.name, other.title, other.owner, other.player, other.health, other.maxHealth, other.mine, other.kills, other:Position())
	print("unseen", TA.Unit(10) == nil)
	print("got", self:Get(7, other), self:Get(7, 5), self:Get(7), pcall(self.Get, self, 7, {}))
	print("water", TA.WaterLevel())
	local plane = TA.UnitInfo("plane")
	print("info", plane.name, plane.title, plane.health, plane.flies, TA.UnitInfo("nosuch") == nil)
	local fliers = TA.UnitInfo({ flies = true })
	print("fliers", #fliers, fliers[1].name)
	local all = TA.UnitInfo({ mobile = true }, "-speed")
	print("sorted", all[1].name, all[2].name)
	print("nomenus", plane.makes ~= nil or pcall(TA.UnitInfo, { canBuild = "plane" }))
end

function script:Activate()
	order(self)
	print("mine", self.mine)
end

function script:Landed(aircraft, piece)
	local roles = 0
	for _, unit in ipairs(self:Carried()) do roles = roles + ((unit.role == "aircraft" or unit.role == "passenger") and 1 or 0) end
	print("landed", aircraft, piece, aircraft.role, aircraft.piece, roles)
end

function script:TookOff(aircraft, piece) print("tookoff", aircraft, piece) end

function script:CallIn(aircraft)
	print("callin", aircraft)
	if aircraft.id == 13 then error("no room") end
	return aircraft.id == 9
end
