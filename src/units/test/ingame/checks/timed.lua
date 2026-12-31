-- seconds: 12
-- Timed moves: a piece is on its target after so many seconds of play, whatever the way there.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
local base, flare, turret, barrel = Game.Pieces("base", "flare", "turret", "barrel")
local MAP = 2.5             -- a Move's unit of length, COB's [1], is 2.5 of the map's

function script:Create()
	local t0 = Game.time
	self:Turn(turret, "y", 90, { time = 1 })
	check.ok("a timed turn is under way", self:IsTurning(turret, "y"))
	self:Sleep(0.5)
	check.turned("half way at half its time", self:PieceAngle(turret, "y"), 45, 4)
	self:WaitTurn(turret, "y")
	check.near("it takes its time", Game.time - t0, 1, 0.07)
	check.turned("and ends on its target exactly", self:PieceAngle(turret, "y"), 90, 0.01)

	self:Turn(turret, "y", 0)
	self:Turn(turret, "y", 350, { time = 1 })
	self:Sleep(0.5)
	check.turned("a timed turn goes the short way", self:PieceAngle(turret, "y"), -5, 2)
	self:WaitTurn(turret, "y")

	local function half(ease)
		self:Move(barrel, "y", 0)
		self:Sleep(0)
		local _, from = self:PiecePosition(barrel)
		self:Move(barrel, "y", 8, { time = 1, ease = ease })
		self:Sleep(0.5)
		local _, at = self:PiecePosition(barrel)
		self:WaitMove(barrel, "y")
		self:Sleep(0)
		local _, to = self:PiecePosition(barrel)
		return (at - from) / MAP, (to - from) / MAP
	end
	local at, to = half(nil)
	check.near("a timed move is half way at half its time", at, 4, 0.5)
	check.near("and ends on its target", to, 8, 0.05)
	at, to = half("in")
	check.ok("ease in is behind at half time", at > 0.5 and at < 3.2, at)
	check.near("and ends on its target", to, 8, 0.05)
	at = half("out")
	check.ok("ease out is ahead at half time", at > 4.8 and at < 7.5, at)
	at = half("inout")
	check.near("ease inout is half way at half time", at, 4, 0.6)
	at, to = half(function(t) return t < 0.25 and 0 or 1 end)
	check.near("a function of your own decides the way", at, 8, 0.05)
	check.near("and the move still ends on its target", to, 8, 0.05)
	check.fails("an ease is one of four names or a function", nil, self.Move, self, barrel, "y", 1, { time = 1, ease = "bounce" })
	check.fails("a timed move needs its time", nil, self.Move, self, barrel, "y", 1, {})

	self:Turn(turret, "y", 0)
	self:Turn(turret, "y", 60, { time = 0 })
	check.turned("a time of 0 is at once", self:PieceAngle(turret, "y"), 60, 0.01)

	self:Turn(turret, "y", 0)
	self:Turn(turret, "y", 120, { time = 2 })
	self:Sleep(0.5)
	self:Turn(turret, "y", 0, 360)
	self:WaitTurn(turret, "y")
	self:Sleep(2)
	check.turned("a new turn takes the piece from a timed one", self:PieceAngle(turret, "y"), 0, 0.01)

	self:Turn(turret, "y", 0)
	self:Turn(turret, "y", 90, { time = 1, ease = function() return "no" end })
	self:WaitTurn(turret, "y")
	check.turned("an ease function that gives no number: the move goes on evenly to its target", self:PieceAngle(turret, "y"), 90, 0.01)
	check.done()
end
-- expect: an ease function must give a number
