-- see turned: 30.00 -> self:Turn self:PieceAngle
-- see turning: true false 90.00 -> self:IsTurning self:WaitTurn
-- see moved: -2.00 -> self:Move self:PieceOffset
-- see moving: true false 3.00 -> self:IsMoving self:WaitMove
-- see spun: same 8 -> self:Spin
-- see stopped: true -> self:StopSpin
-- see place: same 1.5 -> self:PiecePosition
-- see done: yes
-- The owner says when, and both machines' copies move their pieces.
local probe = Game.Include("scripts/znprobe.lua")
local script = Game.UnitScript{}
local base, flare, turret, barrel = Game.Pieces("base", "flare", "turret", "barrel")
local orders = {}
local function two(v) return ("%.2f"):format(v) end

function orders.show(self)
	self:Turn(turret, "y", 30)
	probe.note(self, "turned", two(self:PieceAngle(turret, "y")))
	self:Turn(turret, "y", 90, 90)
	local was = self:IsTurning(turret, "y")
	self:WaitTurn(turret, "y")
	probe.note(self, "turning", was, self:IsTurning(turret, "y"), two(self:PieceAngle(turret, "y")))
	self:Move(barrel, "z", -2)
	probe.note(self, "moved", two(self:PieceOffset(barrel, "z")))
	self:Move(barrel, "z", 3, 10)
	was = self:IsMoving(barrel, "z")
	self:WaitMove(barrel, "z")
	probe.note(self, "moving", was, self:IsMoving(barrel, "z"), two(self:PieceOffset(barrel, "z")))
	self:Turn(turret, "y", 0)
	self:Spin(turret, "y", 90)
	self:Sleep(1)
	probe.note(self, "spun", self:PieceAngle(turret, "y"))
	self:StopSpin(turret, "y")
	self:Sleep(0.1)
	local at = self:PieceAngle(turret, "y")
	self:Sleep(0.3)
	probe.note(self, "stopped", at == self:PieceAngle(turret, "y"))
	self:Turn(turret, "y", 0)
	self:Sleep(0.1)
	probe.note(self, "place", self:PiecePosition(barrel))
end
probe.on(script, {}, {}, orders)

function script:Became()
	self:Sleep(1)
	if not self.mine then return end
	probe.both(self, "show")
	self:Sleep(5)
	probe.done(self)
end
return script
