-- carrier: ARMFAV
-- room: room
-- set: MaxVelocity=1.5 Acceleration=0.5 BrakeRate=0.5 TurnRate=600
-- seconds: 25
-- see asked: true true
-- see slow: 15 -> script:Steer
-- see at: same 8
-- see done: yes
-- script:Steer is asked on both machines: the copy is steered as its unit is.
local probe = Game.Include("scripts/znprobe.lua")
local script = Game.UnitScript{}
local looks, orders = {}, {}

function script:Steer(goal)
	self.asked, self.last = (self.asked or 0) + 1, type(goal.last) == "boolean" and goal.speed ~= nil
	return nil, 15
end
function looks.asked(self) return (self.asked or 0) > 10, self.last end
function orders.slow(self)
	probe.note(self, "slow", math.floor(probe.step(self, probe.speed, 1.5) + 0.5))
end
function looks.at(self) return self.x, self.z end
probe.on(script, looks, {}, orders)

function script:Became()
	self:Sleep(1)
	if not self.mine then return end
	self:GoTo(self.x + 200, self.z)
	self:Sleep(2)
	probe.look(self, "asked")
	probe.both(self, "slow")
	self:Sleep(2.5)
	self:Halt()
	self:Sleep(1)
	probe.look(self, "at")
	probe.done(self)
end
return script
