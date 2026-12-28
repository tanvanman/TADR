-- seconds: 6
-- Pieces: turned, moved and spun, at once and at a speed, and read back.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
local base, flare, turret, barrel = Game.Pieces("base", "flare", "turret", "barrel")
local again = Game.Pieces("turret")
local missing, why = pcall(Game.Pieces, "nosuchpiece")
local MAP = 2.5             -- a Move's unit of length, COB's [1], is 2.5 of the map's

function script:Create()
	check.ok("a piece the model lacks is an error when the file loads", not missing and tostring(why):find("nosuchpiece", 1, true), why)
	check.eq("a piece says its name", tostring(turret), "turret")
	check.eq("Game.Pieces gives the same piece each time", again, turret)

	self:Turn(turret, "y", 30)
	check.turned("a turn with no speed is there at once", self:PieceAngle(turret, "y"), 30, 0.01)
	check.ok("and is not under way", not self:IsTurning(turret, "y"))
	self:Turn(turret, "y", -170)
	check.turned("angles come back from -180 to 180", self:PieceAngle(turret, "y"), -170, 0.01)
	self:Turn(turret, "y", 0)

	local t0 = Game.time
	self:Turn(turret, "y", 90, 90)
	check.ok("a turn at a speed is under way", self:IsTurning(turret, "y") and self:IsTurning(turret))
	check.ok("on its own axis only", not self:IsTurning(turret, "x"))
	self:WaitTurn(turret, "y")
	check.near("90 degrees at 90 a second take a second", Game.time - t0, 1, 0.07)
	check.turned("and end on 90", self:PieceAngle(turret, "y"), 90, 0.01)

	local x0, y0, z0 = self:PiecePosition(barrel)
	check.ok("a piece has a place on the map", type(x0) == "number" and type(y0) == "number" and type(z0) == "number")
	t0 = Game.time
	self:Move(barrel, "y", 6, 12)
	check.ok("a move at a speed is under way", self:IsMoving(barrel, "y") and not self:IsMoving(barrel, "x"))
	self:WaitMove(barrel, "y")
	check.near("6 units at 12 a second take half a second", Game.time - t0, 0.5, 0.07)
	self:Sleep(0)
	local x1, y1, z1 = self:PiecePosition(barrel)
	check.near("and the piece is 6 of a script's units higher, which is 15 on the map", y1 - y0, 6 * MAP, 0.05)
	check.near("PieceOffset gives the 6 back, in what Move takes", self:PieceOffset(barrel, "y"), 6, 0.001)
	check.near("on its own axis only", self:PieceOffset(barrel, "z"), 0, 0.001)
	self:Move(barrel, "y", 0)
	check.near("and a move with no speed shows in it at once", self:PieceOffset(barrel, "y"), 0, 0.001)
	self:Sleep(0)
	local _, y2 = self:PiecePosition(barrel)
	check.near("a move with no speed is there at once", y2 - y0, 0, 0.05)
	self:Move(barrel, "z", -2.4, 4.8)
	self:Sleep(0.25)
	check.near("half way through a move, PieceOffset is half way", self:PieceOffset(barrel, "z"), -1.2, 0.2)
	self:Move(barrel, "z", 0)

	self:Turn(turret, "y", 0)
	self:Spin(turret, "y", 90)
	self:Sleep(1)
	check.turned("a spin at 90 a second is a quarter round in a second", self:PieceAngle(turret, "y"), 90, 4)
	check.ok("a spinning piece is turning", self:IsTurning(turret, "y"))
	self:StopSpin(turret, "y")
	self:Sleep(0)
	local stopped = self:PieceAngle(turret, "y")
	self:Sleep(0.2)
	check.turned("a stopped spin stays where it stopped", self:PieceAngle(turret, "y"), stopped, 0.01)
	-- COB's acceleration, number for number: the speed gains it at every game tick. 120 at 6 is at
	-- full speed after 20 ticks, having turned 42 degrees, and turns 40 more in the 10 that follow.
	self:Spin(turret, "y", 120, 6)
	self:Sleep(1)
	check.turned("a spin gains its acceleration at each game tick, as in COB", self:PieceAngle(turret, "y") - stopped, 82, 5)
	self:StopSpin(turret, "y", 120)
	self:Sleep(1)
	check.ok("a spin that slows down does stop", not self:IsTurning(turret, "y"))

	for _, call in ipairs{ "Hide", "Show", "DontCache", "Cache", "DontShade", "Shade" } do self[call](self, flare) end
	check.ok("the six switches of a piece all work", true)
	check.fails("a text is not a piece", nil, self.Turn, self, "turret", "y", 10)
	check.fails("an axis is x, y or z", nil, self.Turn, self, turret, "w", 10)
	check.fails("a speed is a number", nil, self.Turn, self, turret, "y", 10, "fast")
	check.done()
end
