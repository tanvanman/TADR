-- What a script knows and sets of how its unit moves (host_test.c, Mover). The test starts its
-- steps under names the engine has: Activate, Deactivate, StartMoving, StopMoving.
local script = Game.UnitScript{}

function script:Create() print("layer", self.layer) end

function script:Activate()
	print("layer", self.layer)
	if self.layer ~= "carried" then return end
	print("limits", self:SetSpeedLimit(0.5), self:SetTurnLimit(0.25), self:SetAltitude(40))
	print("lifted", self:SetSpeedLimit())
	print("bar", self:SetHealthBar(false), self:SetHealthBar(true))
	print("bar of what", pcall(self.SetHealthBar, self))
	self:SetSpeedLimit(0.5)
	self:SetSpeedLimit(nil)
	print("over", pcall(self.SetSpeedLimit, self, 1.5))
	print("under", pcall(self.SetTurnLimit, self, -0.1))
	print("text", pcall(self.SetAltitude, self, "low"))
	print("goto", self:GoTo(700, 900))
	print("halt", self:Halt())
	print("nowhere", pcall(self.GoTo, self, -5, 0 / 0))
	print("land", self:Land())
	print("takeoff", self:TakeOff())
end

-- Each call answers another way, in this order.
function script:Steer(goal)
	self.asked = (self.asked or 0) + 1
	print("steer", self.asked, goal.x, goal.z, goal.last, goal.heading, goal.speed)
	if self.asked == 1 then return 45, 30 end
	if self.asked == 2 then return nil, 0 end
	if self.asked == 3 then return end
	if self.asked == 4 then return "north", {} end
	error("no way")
end

function script:OrderChanged(order)
	if order then print("order", order.kind, order.unit, order.x, order.z) else print("order none") end
end

function script:Deactivate()
	print("copy", self:Become("boat"))
	print("copylimit", self:SetSpeedLimit(0.5))
	print("copygoto", self:GoTo(1, 2))
end

-- A speed limit eased: each call the next of these, the last none.
local eased = { 0.5, 0.6 }
function script:StopMoving()
	self.eased = (self.eased or 0) + 1
	self:SetSpeedLimit(eased[self.eased])
	if self.eased == 4 then self:SetTurnLimit(1) end      -- the whole of the unit file's: no limit
end

function script:StartMoving()
	print("unknown", self:Become("plane"))
	print("toomany", pcall(self.Become, self, "boat", 1, 2, 3, 4, 5, 6, 7, 8, 9))
	print("became", self:Become("boat", 7, "deck", true))
end

return script
