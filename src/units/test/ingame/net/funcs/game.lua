-- carrier: ARMTHOVR
-- see pieces: turret1 2 true -> Game.UnitScript Game.Pieces Game.PieceList Game.Include
-- see time: same 1 -> Game.time
-- see map: same 0.5 -> Game.waterLevel Game.GroundHeight
-- see paused: false -> Game.paused
-- see random: true -> Game.Random Game.Log
-- see unit: same 1 -> Game.Unit .id .name .title .info
-- see units: same -> Game.Units
-- see info: same -> Game.UnitInfo
-- see weaponinfo: same -> Game.WeaponInfo
-- see players: same -> Game.Players Game.Player player.name player.side player.color player.prefix player.alive player.ai
-- see ids: 3 true -> player.id
-- see relation: me true -> player.relation .owner
-- see foes: enemy nil -> player.metal player.energy
-- see score: same -> player.kills player.losses
-- see stores: same 20000
-- see mine: own true | copy false -> .mine
-- see done: yes
-- What a script reads of the game, the map, the players and the unit types.
local probe = Game.Include("scripts/znprobe.lua")
local script = Game.UnitScript{}
local turret = Game.Pieces("turret1")
local list = Game.PieceList("turret%d", 2)
local looks = {}

function looks.pieces(self) return turret, #list, probe.note ~= nil end
function looks.time() return Game.time end
function looks.map(self) return Game.waterLevel, Game.GroundHeight(self.x, self.z), Game.GroundHeight(self.x + 200, self.z + 100) end
function looks.paused() return Game.paused end
function looks.random()
	local good = true
	for _ = 1, 20 do local n = Game.Random(3, 7) good = good and n >= 3 and n <= 7 end
	return good
end
function looks.unit(self)
	local me = Game.Unit(self.id)
	return me.id, me.name, (me.title:gsub(" ", "_")), me.info.name, me.info.health, me.x, me.z
end
function looks.units(self)
	local found = Game.Units{ name = self.name }
	return #found, found[1], #Game.Units{ near = self, within = 20 }
end
function looks.info()
	local fast = Game.UnitInfo({ flies = true, side = "ARM" }, "-speed")
	return Game.UnitInfo("armcom").health, #fast, fast[1].name
end
function looks.weaponinfo(self)
	local w = Game.WeaponInfo("CORE_LIGHTLASER")
	return w.name, w.range, w.damage, w.reload
end
local function sorted()
	local all = {}
	for _, p in ipairs(Game.Players()) do all[#all + 1] = p end
	table.sort(all, function(a, b) return a.name < b.name end)
	return all
end
function looks.players()
	local words = {}
	for _, p in ipairs(sorted()) do
		local same = Game.Player(p.id)
		words[#words + 1] = table.concat({ p.name, p.side, ("%06X"):format(p.color), p.prefix, tostring(p.alive), tostring(p.ai), tostring(same == p) }, "/")
	end
	return (table.concat(words, " "))
end
-- a player's number is this machine's own: each machine counts its own player first
function looks.ids(self) local a = sorted() return a[1].id + a[2].id, (self.owner.id == 1) == self.mine end
function looks.score(self)               -- once it has stood still: a kill reaches the other machine a moment later
	local p, kills, losses = self.owner
	repeat
		kills, losses = p.kills, p.losses
		self:Sleep(2)
	until kills == p.kills and losses == p.losses
	return kills, losses
end
function looks.relation(self) return self.owner.relation, self.owner == Game.Player(self.owner.id) end
function looks.foes(self)
	for _, p in ipairs(Game.Players()) do if p ~= self.owner then return p.relation, p.metal end end
end
function looks.stores(self)
	local p = self.owner
	return p.metal.stored, p.metal.storage, p.energy.stored, p.energy.storage
end
function looks.mine(self) return self.mine end
probe.on(script, looks)

function script:Became()
	self:Sleep(1)
	if not self.mine then return end
	for _, key in ipairs{ "pieces", "time", "map", "paused", "random", "unit", "units", "info", "weaponinfo", "players", "ids", "relation", "foes", "stores", "mine", "score" } do
		self:Send(self, "look", key)
		self:Sleep(0.2)
	end
	self:Sleep(8)
	probe.done(self)
end
return script
