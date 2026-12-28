local script = Game.UnitScript{}
local a, b, c, d = Game.Pieces("a", "b", "c", "d")
local list = Game.PieceList("p%d", 3)
function script:Create()
	self:Turn(a, "y", 90, { time = 0.5 })
	self:Move(b, "x", 12, { time = 1, ease = "inout" })
	self:Turn(c, "x", -40, { time = 2, ease = function(t) return t * t end })
	self:Turn(d, "z", 350, { time = 1 })            -- the short way: back by 10
	self:Start(self.Waiter)
	self:Spin(list[1], "y", 60)
	self:Spin(list[2], "y", -60, 6)
	self:Turn(list[3], "y", 30)
	self.angle = self:PieceAngle(list[3], "y")
	self:Move(list[3], "z", -2.4)
	self.offset = self:PieceOffset(list[3], "z")
end
function script:Waiter()
	self:WaitTurn(a)
	self.aDone = Game.time
	self:WaitMove(b, "x")
	self.bDone = Game.time
	local ok = self:WaitUntil(function() return not self:IsTurning(c) end, 10)
	self.cDone = Game.time
	self.untilSaid = ok
	self.timedOut = self:WaitUntil(function() return false end, 0.5)
	self.stopped = true
	self:StopSpin(list[1], "y")
	self:StopSpin(list[2], "y", 6)
end
function script:Activate()
	print("timed", self.aDone, self.bDone, self.cDone, self.untilSaid, self.timedOut, math.floor(self.angle + 0.5), self:IsTurning(list[2]), tostring(a), self.offset, self:PieceOffset(list[3], "x"))
end
