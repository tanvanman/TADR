-- carrier: ARMFAV
-- room: room
-- reach: 500
-- set: MaxVelocity=1.5 Acceleration=0.5 BrakeRate=0.5 TurnRate=600
-- seconds: 40
-- refused: self:SetSpeedLimit self:SetTurnLimit self:SetAltitude
-- see free: fast -> self:GoTo
-- see half: half -> self:SetSpeedLimit
-- see held: stands
-- see again: fast
-- see turnfree: sharp
-- see turnheld: wide -> self:SetTurnLimit
-- see done: yes
-- The limits of a unit on the ground. The engine of the other machine moves the copy too, so each
-- machine measures its own, at every tick.
local probe = Game.Include("scripts/znprobe.lua")
local script = Game.UnitScript{}
local orders = {}

function orders.speed(self, key)
	local v, moving = probe.step(self, probe.speed, 1.5)
	v = v / self.info.speed
	probe.note(self, key, moving < 0.1 and "stands" or v > 0.9 and v < 1.1 and "fast" or v > 0.4 and v < 0.6 and "half" or ("%.2f of the time %.2f"):format(moving, v))
end
function orders.turn(self, key)
	local last = self.heading
	local v, turning, mean = probe.step(self, function(self)
		local now = self.heading
		local by = math.abs((now - last + 180) % 360 - 180)
		last = now
		return by
	end, 1.5)
	local sharpest = 600 * 360 / 65536
	v, mean = v / sharpest, mean / sharpest
	probe.note(self, key, v > 0.9 and v < 1.1 and "sharp" or mean > 0.15 and mean < 0.35 and "wide" or ("%.2f of the time %.2f, %.2f on average"):format(turning, v, mean))
end
probe.on(script, {}, {
	["self:SetSpeedLimit"] = function(self) return self:SetSpeedLimit(1) end,
	["self:SetTurnLimit"] = function(self) return self:SetTurnLimit(1) end,
	["self:SetAltitude"] = function(self) return self:SetAltitude(10) end }, orders)

local function measured(self, what, key) probe.both(self, what, key) self:Sleep(2.2) end

function script:Became()
	self:Sleep(1)
	if not self.mine then return end
	local x, z = self.x, self.z
	self:Send(self, "look", "refused")
	self:GoTo(x + 250, z)
	self:Sleep(1)
	measured(self, "speed", "free")
	self:SetSpeedLimit(0.5)
	self:Sleep(0.7)
	measured(self, "speed", "half")
	self:SetSpeedLimit(0)
	self:Sleep(0.7)
	measured(self, "speed", "held")
	self:SetSpeedLimit()
	self:GoTo(x, z)
	self:Sleep(3)
	measured(self, "speed", "again")
	self:WaitUntil(function() return self:DistanceTo(x, z) < 20 end, 6)
	self:Sleep(1)
	self:SetSpeedLimit(0.2)
	self:GoTo(x + 200, z)
	self:Sleep(0.3)
	measured(self, "turn", "turnfree")
	self:SetTurnLimit(0.25)
	self:GoTo(x - 200, z)
	self:Sleep(0.7)
	measured(self, "turn", "turnheld")
	probe.done(self)
end
return script
