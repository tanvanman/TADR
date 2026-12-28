-- Game.Players, Game.Player and Game.me, on the players of host_test.c. Game.me is there while the file is read.
local atLoad = Game.me
local widget = Game.Widget{ name = "Players", enabled = true }

local function Same(a, b) assert(a == b and a.id == b.id and a.name == b.name, "the same player") end

function widget:Activate()
	local all = Game.Players()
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
	assert(me ~= ally and enemy.shared == nil and ally.shared == nil and me.shared.alarm == true and me.shared.none == nil, "what a player's units share")
	assert(not pcall(function() me.kills = 5 end) and not pcall(function() me.shared.alarm = false end) and not pcall(function() Game.me = nil end), "the game's")
	Same(me, Game.me)
	Same(me, atLoad)
	for _, p in ipairs(all) do Same(p, Game.Player(p.id)) end
	for _, id in ipairs{ 0, 2, 5, 1.5, -1 } do assert(select("#", Game.Player(id)) == 0, "nobody there") end
	local watcher = Game.Player(7)
	assert(watcher.name == "Watcher" and watcher.relation == nil, "who watches a replay is not in the list")
	assert(not pcall(Game.Player) and not pcall(Game.Player, {}), "a wrong kind of argument")
	assert(Game.mouse.unit.owner.relation == "me" and Game.mouse.unit.owner == me, "a unit's player")
	assert(Game.Units{ selected = true }[1].owner.id == 1)
	self.good = true
end

function widget:Draw() assert(self.good, "Activate") end
