-- seconds: 6
-- loaded: 22 the unit's table and its player's shared values are put back after Create has started, then Loaded runs
-- A saved game keeps a unit's table. In the game as it starts the unit fills its table and checks
-- nothing more; abtest.py's `saved` step saves the game, loads it in a game started afresh, and must
-- read these checks a second time, where Loaded makes the ones on what came back.
--
-- After a load Create runs first, on an empty table, then the table is put back over what Create has
-- set, then Loaded runs, at the unit's first tick, before the threads Create left go on.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{ weapons = { {} } }
local base, turret, barrel = Game.Pieces("base", "turret", "barrel")

function script:Create()
	check.ok("self is empty at Create", self.count == nil and self.list == nil, self.count)
	self.byCreate = "Create's"
	self.phase = "Create"
	self:Sleep(1)
	if self.wasLoaded then                      -- the game from the save: Loaded has made its checks
		check.eq("Create goes on after Loaded, with the table that came back", self.count, 7)
		check.done()
		return
	end
	local shared = { 1, 2, 3 }
	self.count = 7
	self.half = 0.5
	self.text = "kept\0whole"
	self.yes, self.no = true, false
	self.list = { "x", "y", "z" }
	self.deep = { a = { b = { c = "bottom" } } }
	self.one, self.two = shared, shared
	self.me = self
	self.piece = barrel
	self.byPiece = { [turret] = "turret", [base] = "base" }
	self.fn = function() end
	self.weapons[1].mark = "first"
	self.byCreate = nil
	self.savedAt = Game.time
	self:SetShared("level", 5)                  -- the player's shared values go into the save too
	self:SetShared("word", "kept")
	self:SetShared("id", true)
	check.ok("the table is filled for the save", true)
	check.done()
end

function script:Loaded()
	self.wasLoaded = true
	check.eq("Loaded runs after Create has started, and before it goes on", self.phase, "Create")
	check.eq("a number came back", self.count, 7)
	check.eq("and one with a fraction", self.half, 0.5)
	check.eq("a text, whole", self.text, "kept\0whole")
	check.ok("true and false", self.yes == true and self.no == false)
	check.eq("a list", self.list and table.concat(self.list), "xyz")
	check.eq("tables in tables", self.deep and self.deep.a.b.c, "bottom")
	check.ok("a table held twice is one table still", self.one ~= nil and self.one == self.two)
	check.ok("the unit's own table is itself", self.me == self)
	check.ok("a piece is the piece", self.piece == barrel)
	check.ok("pieces as keys", self.byPiece and self.byPiece[turret] == "turret" and self.byPiece[base] == "base")
	check.ok("a function is not kept", self.fn == nil)
	check.eq("a weapon's table keeps what the script put there", self.weapons[1].mark, "first")
	check.eq("and is the weapon the game means", self.weapons[1].index, 1)
	check.eq("what only the new Create set stays", self.byCreate, "Create's")
	check.ok("the game's clock went on from the save", self.savedAt and Game.time >= self.savedAt, self.savedAt)
	check.eq("the player's shared values came back: a number", self.owner.shared.level, 5)
	check.eq("a text", self.owner.shared.word, "kept")
	check.eq("and a name that is one of a unit's own fields", self.owner.shared.id, true)
	self:Turn(self.piece, "x", 20)
	check.turned("the piece that came back turns", self:PieceAngle(barrel, "x"), 20, 0.01)
end
