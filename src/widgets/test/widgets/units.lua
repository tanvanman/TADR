-- Units as a widget holds them, on those of host_test.c: 7 is a lab of mine that builds on a piece of 8, 9 an
-- enemy's, 10 one the player does not see.
local widget = Game.Widget{ name = "Units", enabled = true }

local function Ids(filter)
	local ids = {}
	for i, u in ipairs(Game.Units(filter)) do ids[i] = u.id end
	return table.concat(ids, " ")
end
local function Is(wanted, filter)
	local got = Ids(filter)
	assert(got == wanted, ("wanted %s, got %s"):format(wanted, got))
end
local function Refuses(words, filter)
	local ok, why = pcall(Game.Units, filter)
	assert(not ok and why:find(words, 1, true), words .. " / " .. tostring(why))
end

function widget:Activate()
	local lab, mother, enemy = Game.Unit(7), Game.Unit(8), Game.Unit(9)
	assert(Game.Unit(10) == nil and Game.Unit(0) == nil and Game.Unit(-1) == nil and Game.Unit(1e9) == nil, "none it sees")
	assert(lab == Game.mouse.unit and lab ~= mother and tostring(lab) == "unit 7", "the same unit")
	assert(lab.id == 7 and lab.name == "ARMLAB" and lab.title == "Kbot Lab" and lab.mine == true and lab.health == 1830 and lab.maxHealth == 2400 and lab.kills == 3)
	assert(lab.metalUse == 5.2 and lab.building == "ARMPW" and lab.buildProgress == 0.4 and lab.progress == 1, "its work")
	assert(lab.info.metal == 600 and lab.info == Game.UnitInfo("ARMLAB"), "its type")
	assert(lab.x == 107 and lab.y == 5 and lab.z == 207 and lab.vx == 1 and lab.vz == 3 and lab.heading == 45, "its place")
	assert(lab.layer == "carried" and mother.layer == "air" and enemy.layer == "ground", "where it is")
	assert(lab.host == mother and lab.role == "drone" and lab.hardpoint == "dock1" and mother.host == nil and mother.role == nil and mother.hardpoint == nil)
	assert(lab.on == true and lab.armored == false and lab.fireState == "return" and lab.moveState == "roam", "its settings")
	assert(lab.order.kind == "Moving" and lab.order.unit == enemy and lab.order.x == 10 and lab.order.z == 30, "its order")
	assert(#lab.queue == 1 and lab.queue[1].name == "ARMPW" and lab.queue[1].count == 5, "its queue")
	assert(lab.longestReload == 2 and lab.none == nil, "its weapons' reload")
	local first, third = lab.weapons[1], lab.weapons[3]
	assert(lab.weapons[2] == nil and first.index == 1 and first.name == "LIGHTLASER" and first.info.range == 180 and first.target == enemy and first.reloadLeft == 0.5)
	assert(third.target.x == 1 and third.target.z == 3 and third.reloadLeft == math.huge, "a point, and an empty stockpile")
	assert(lab:DistanceTo(mother) == 1 and lab:DistanceTo(107, 217) == 10 and lab:AngleTo(207, 207) == 90 and lab:AngleTo(107, 300) == 0, "how far and where")

	-- of an enemy's unit, what the player sees and no more
	assert(enemy.title == "Kbot Lab" and enemy.owner.relation == "enemy" and enemy.x == 109, "an enemy's")
	for _, name in ipairs{ "kills", "metalUse", "building", "on", "fireState", "order", "weapons", "queue", "menu", "longestReload" } do assert(enemy[name] == nil, name) end

	Is("7 8")
	Is("7 8", {})
	Is("7", { selected = true })
	Is("8", { selected = false })
	Is("9", { owner = "enemy" })
	Is("7 8 9", { owner = { "me", "enemy" } })
	Is("7", { host = mother })
	Is("7", { role = "drone" })
	Is("", { role = { "extension", "passenger" } })
	Is("7", { builder = mother })
	Is("7 8", { near = lab, within = 100 })
	Is("7 8", { name = "armlab" })
	Is("", { flies = true })
	Is("7 8", { metal = { min = 100 }, category = "PLANT" })
	Is("7 8", { category = { "TANK", "PLANT" } })
	Is("", { category = "TANK" })
	Refuses("selected is true or false", { selected = 1 })
	Refuses("near = unit", { near = 7 })
	Refuses("within goes with near", { within = 5 })
	Refuses("one of its words", { role = "pilot" })
	Refuses("no \"rnage\"", { rnage = 1 })
	Refuses("\"me\", \"ally\" or \"enemy\"", { owner = "them" })

	for name, write in pairs{ health = function() lab.health = 1 end, time = function() Game.time = 0 end, w = function() Game.screen.w = 1 end, x = function() Game.mouse.x = 1 end,
		saved = function() self.saved = {} end, load = function() self.saved.x = 1 end, name = function() first.name = "" end } do
		local ok, why = pcall(write)
		assert(not ok and why:find("is the game's", 1, true), name .. ": " .. tostring(why))
	end
	Game.mine = 5
	assert(Game.mine == 5 and Game.waterLevel == 40 and Game.time > 0 and Game.paused == false, "the game's own")
	local clock = Game.screen.clock
	assert(clock.hour < 24 and clock.minute < 60 and clock.second < 62, "the time of day")
	assert(not pcall(self.Redraw) and not pcall(self.Redraw, {}), "on the widget alone")
	assert(getmetatable(lab) == false and getmetatable(self) == false and getmetatable(Game) == false, "nothing to take apart")
	self:Save("side", "left")
	assert(self.saved.side == "left" and self.saved.other == nil, "saved")
	local part = Game.Part("bottombar")
	assert(part.x == 128 and part.h == 32 and part.original.x == 128 and Game.Part("topbar") == nil, "a part of the HUD")
	self.good = true
end

function widget:Draw() assert(self.good, "Activate") end
