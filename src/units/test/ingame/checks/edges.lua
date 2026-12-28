-- seconds: 12
-- expect: a unit can have 64 threads
-- The numbers no script should give, given to every function: what TADR's COB interpreter is tried
-- with offline (src/DDraw/test/cobvm_test.cpp, its Edges and Transport files) a Lua script tries
-- in the game. Each call either works or is refused with an error the script can catch; none ends
-- the game, the unit or the unit's other threads.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
local base, flare, turret, barrel = Game.Pieces("base", "flare", "turret", "barrel")

local MOST, LEAST, HUGE, NAN = 2147483647, -2147483648, math.huge, 0 / 0
local NUMBERS = { MOST, LEAST, HUGE, -HUGE, NAN, 1e300, -1e300, 65536, -1, 0, 0.5 }
local WORDS = { MOST, LEAST, 9999, -5, 65535, 0x7FFF0003, 0 }

function script:Create()
	local worked, refused = 0, 0
	local function try(fn, ...)
		if pcall(fn, ...) then worked = worked + 1 else refused = refused + 1 end
	end
	local alive = self:Start(function(unit)
		while true do
			unit.beats = (unit.beats or 0) + 1
			self:Sleep(0.1)
		end
	end)

	-- the pieces: any angle, distance and speed (the interpreter's XAn, XWait and XFlags)
	for _, v in ipairs(NUMBERS) do
		for _, axis in ipairs{ "x", "y", "z", "w", 3 } do
			try(self.Turn, self, turret, axis, v)
			try(self.Turn, self, turret, axis, v, v)
			try(self.Move, self, barrel, axis, v)
			try(self.Move, self, barrel, axis, v, v)
			try(self.Spin, self, turret, axis, v, v)
			try(self.StopSpin, self, turret, axis, v)
		end
	end
	self:Sleep(0.2)
	for _, axis in ipairs{ "x", "y", "z" } do
		self:StopSpin(turret, axis)
		self:Turn(turret, axis, 0)
		self:Move(barrel, axis, 0)
	end
	for _, piece in ipairs{ base, flare, turret, barrel, 0, -1, 9999, "base", {}, self } do
		for _, fn in ipairs{ self.Show, self.Hide, self.Cache, self.DontCache, self.Shade, self.DontShade, self.WaitTurn, self.WaitMove,
		                     self.PiecePosition, self.PieceAngle, self.PieceOffset, self.IsTurning, self.IsMoving } do
			try(fn, self, piece)
		end
	end
	self:Show(base) self:Show(turret) self:Show(barrel)
	check.ok("the pieces took every number or refused it", worked > 0 and refused > 0, worked .. " worked, " .. refused .. " refused")
	check.near("and the turret is back where it was told", self:PieceAngle(turret, "y") or -1, 0, 0.01)

	-- smoke and wreckage (XSfx)
	worked, refused = 0, 0
	for _, kind in ipairs{ "vtol", "thrust", "wake", "smoke", "blacksmoke", "bubbles", "nosuch", "", 4095, -1, MOST, {}, true } do
		try(self.Emit, self, flare, kind)
	end
	for _, how in ipairs{ {}, { "shatter", "explode", "fall", "smoke", "fire", "bitmap" }, { "fall", bitmap = 99 }, { bitmap = -1 },
	                      { bitmap = NAN }, { "nosuch" }, { MOST }, MOST, -1, "fall" } do
		try(self.Explode, self, barrel, how)
	end
	check.ok("smoke and wreckage of every kind, and none", worked >= 6 and refused >= 4, worked .. " worked, " .. refused .. " refused")

	-- COB's values, by any number and with any words (XGet and XSet)
	worked, refused = 0, 0
	for id = -2, 24 do
		for _, word in ipairs(WORDS) do try(self.Get, self, id, word, word, word, word) end
		try(self.Get, self, id)
	end
	for _, id in ipairs{ 999, 65535, MOST, LEAST } do try(self.Get, self, id, 1, 2, 3, 4) end
	for _, id in ipairs{ 0, 2, 3, 5, 6, 18, 19, 20, 999, 65535, LEAST } do
		for _, value in ipairs{ MOST, -1, 99, 0 } do try(self.Set, self, id, value) end
	end
	try(self.Get, self, 9, self)
	try(self.Get, self, 9, {})
	try(self.Get, self, NAN)
	try(self.Set, self, 1, HUGE)
	check.ok("every value by every number", worked > 150, worked .. " worked, " .. refused .. " refused")
	check.eq("an unknown value is 0", self:Get(999, 1, 2, 3, 4), 0)
	check.eq("and a unit that is not there is nowhere", self:Get(9, 65535), 0)
	check.eq("the unit is not left busy", self:Get(6), 0)
	self:SetYardOpen(true)                                  -- the engine reads the type's yard map for it, and a tank has none
	check.eq("a unit with no yard has none to open", self.yardOpen, false)

	-- other units: numbers that are none (the transport file's XAttach and XCargo)
	worked, refused = 0, 0
	for _, n in ipairs{ MOST, LEAST, -1, 0, 65535, 0x10000, 0.5, NAN, HUGE, "7", {} } do
		try(Game.Unit, n)
		try(self.Attach, self, n, base)
		try(self.Detach, self, n)
	end
	local me = Game.Unit(self.id)
	try(self.Attach, self, me, base)
	try(self.Detach, self, me)
	check.eq("no unit for a number that is none", Game.Unit(65535), nil)
	check.ok("a unit does not carry itself, or a number", #Game.Units{ host = self } == 0, #Game.Units{ host = self })

	-- waiting (XSl2)
	check.fails("a sleep of less than nothing", nil, self.Sleep, self, -1)
	check.fails("of forever", nil, self.Sleep, self, HUGE)
	check.fails("of no number", nil, self.Sleep, self, NAN)
	self:Sleep(0)
	self:Sleep(1e-300)

	-- threads: more than a unit has room for, a call that calls itself, a function that does (XBomb, XRec, the deep files)
	local held = {}
	for _ = 1, 70 do held[#held + 1] = self:Start(function() self:Sleep(1) end) end
	check.ok("a unit has room for 64 threads, and Start says so past them", #held >= 50 and #held < 64, #held)
	check.fails("a thread takes only so many words", "arguments at most", self.Start, self, function() end,
	            1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33)
	self:Sleep(1.2)
	local deepest = 0
	local function again(unit, n)
		deepest = math.max(deepest, n)
		if n < 100 then unit:Call(again, n + 1) end
	end
	self:Call(again, 1)
	check.ok("a call that calls itself goes as deep as the unit has threads, and comes back", deepest >= 50 and deepest < 64, deepest)
	local function forever(n) return 1 + forever(n + 1) end
	check.fails("a function that calls itself for ever is an error", nil, forever, 1)
	for _, tag in ipairs{ MOST, LEAST, NAN, HUGE, 0, "", {}, true } do
		try(self.Listen, self, tag)
		try(self.Signal, self, tag)
	end
	try(self.Unlisten, self)
	try(self.Stop, self, 5)
	try(self.IsRunning, self, {})
	try(self.Stop, self, coroutine.create(function() end))

	self:Sleep(0.5)
	check.ok("the unit's other thread ran through all of it", self:IsRunning(alive) and (self.beats or 0) > 20, self.beats)
	check.eq("and the unit is whole", self.health, self.maxHealth)
	check.done()
end
