-- A saved game: what of a unit's table is kept, and how it comes back (host_test.c, Saved).
local script = Game.UnitScript{ weapons = { {} } }
local base, turret = Game.Pieces("base", "turret")
script.weapons[1].turret = turret

function script:Create()
	self.fresh = "set by Create"
	self.count = 1
end

function script:Pickup(unit) self.friend = unit end

function script:Activate()
	local shared = { 1, 2, 3 }
	self.count = 7
	self.text = "a\0b"
	self.yes, self.no = true, false
	self.half = 0.5
	self.list = { "x", "y", "z" }
	self.deep = { a = { b = { c = "bottom" } } }
	self.one, self.two = shared, shared
	self.me = self
	self.piece = turret
	self.byPiece = { [turret] = "turret", [base] = "base" }
	self.mixed = { [1.5] = "n", [true] = "t", [false] = "f" }
	self.fn = function() end
	self.odd = { [{}] = "a table is no key", fn = function() end }
	self.weapons[1].mark = "first"
	self.big = string.rep("x", 1000)
	self.fresh = nil
end

-- over 256 KB
function script:Deactivate()
	self.huge = {}
	for i = 1, 300 do self.huge[i] = string.rep(string.char(65 + i % 26), 1000) end
end

-- sixty tables deep
function script:StartMoving()
	local at = self
	for i = 1, 60 do
		at.down = { level = i }
		at = at.down
	end
end

local function depth(t)
	local n = 0
	while t.down do n, t = n + 1, t.down end
	return n
end

function script:StopMoving() print("depth " .. depth(self)) end

function script:Loaded()
	local s = self
	local odd = s.odd and next(s.odd) == nil
	print(table.concat({ "loaded", s.id, s.name, tostring(s.count), tostring(s.fresh), tostring(s.text and #s.text), tostring(s.yes), tostring(s.no),
		tostring(s.half), s.list and table.concat(s.list) or "-", tostring(s.deep and s.deep.a.b.c), tostring(s.one ~= nil and s.one == s.two),
		tostring(s.me == s), tostring(s.piece == turret), tostring(s.byPiece and s.byPiece[turret]), tostring(s.byPiece and s.byPiece[base]),
		tostring(s.mixed and s.mixed[1.5] .. s.mixed[true] .. s.mixed[false]), tostring(s.fn), tostring(odd),
		tostring(s.weapons[1].mark), tostring(s.weapons[1].index), tostring(s.weapons[1].turret == turret), tostring(s.big and #s.big), tostring(s.friend), tostring(s.down and depth(s)) }, " "))
	if s.piece then self:Turn(s.piece, "y", 30) end
end
