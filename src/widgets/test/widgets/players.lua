-- TA.Players, TA.Player and TA.Me, on the players of host_test.c. TA.Me works while the file is read.
local atLoad = TA.Me()
local widget = TA.Widget{ name = "Players", enabled = true }

local function Same(a, b)
	for k, v in pairs(a) do
		if type(v) == "table" then Same(v, b[k]) else assert(b[k] == v, k) end
	end
end

function widget:Start()
	local all = TA.Players()
	assert(#all == 3, "three players")
	local me, ally, enemy = all[1], all[2], all[3]
	assert(me.relation == "me" and ally.relation == "ally" and enemy.relation == "enemy", "relations")
	assert(me.id == 1 and ally.id == 3 and enemy.id == 4, "ids")
	assert(me.name == "Player" and enemy.name == "", "a name is always there")
	assert(me.side == "ARM" and me.prefix == "ARM" and ally.side == "CORE" and ally.prefix == "COR", "sides")
	assert(me.color == 0x1747E7 and me.alive == true and me.ai == false and enemy.alive == false and enemy.ai == true)
	assert(me.kills == 12 and enemy.kills == 14 and enemy.losses == 5, "the scoreboard's")
	assert(me.metal.stored == 620 and me.energy.storage == 1000 and me.metal.income == 14.5 and me.energy.use == 22)
	assert(ally.metal.stored == 620 and ally.metal.income == nil and ally.energy.use == nil, "rates not known yet")
	assert(enemy.metal == nil and enemy.energy == nil, "an enemy's economy")
	local known = { id = 1, name = 1, relation = 1, color = 1, side = 1, prefix = 1, ai = 1, alive = 1, kills = 1, losses = 1 }
	for k in pairs(enemy) do assert(known[k], "an enemy's " .. k) end
	Same(me, TA.Me())
	Same(me, atLoad)
	for _, p in ipairs(all) do Same(p, TA.Player(p.id)) end
	for _, id in ipairs{ 0, 2, 5, 1.5, -1 } do assert(select("#", TA.Player(id)) == 0, "nobody there") end
	local watcher = TA.Player(7)
	assert(watcher.name == "Watcher" and watcher.relation == nil, "who watches a replay is not in the list")
	assert(not pcall(TA.Player) and not pcall(TA.Player, {}), "a wrong kind of argument")
	assert(TA.Player(TA.UnitUnderMouse().player).relation == "me", "a unit's player")
	assert(TA.SelectedUnits()[1].player == 1)
	self.good = true
end

function widget:Draw() assert(self.good, "Start") end
