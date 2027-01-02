-- carrier: ARMATLAS
-- whole: no
-- room: sky
-- seconds: 60
-- refused: self:Land self:TakeOff
-- see ground: ground
-- see up: air -> self:TakeOff
-- see high: same 6
-- see low: low -> self:SetAltitude
-- see lowat: same 6
-- see down: ground -> self:Land
-- see done: yes
-- An aircraft: sent up, held low and brought down.
local probe = Game.Include("scripts/znprobe.lua")
local script = Game.UnitScript{}
local looks = {}
local function layer(self) return self.layer end
looks.ground, looks.up, looks.down = layer, layer, layer
local function height(self) return self.y - math.max(Game.GroundHeight(self.x, self.z), Game.waterLevel) end
looks.high, looks.lowat = height, height
-- Its highest in two seconds: a copy with no limit rises by its own engine between the owner's messages, which bring it down again.
function looks.low(self)
	local top, lowest = -1e9, 1e9
	for _ = 1, 60 do
		local h = height(self)
		top, lowest = math.max(top, h), math.min(lowest, h)
		self:Sleep(1 / 30)
	end
	return lowest > 10 and top < 45 and "low" or top
end
probe.on(script, looks, { ["self:Land"] = function(self) return self:Land() end, ["self:TakeOff"] = function(self) return self:TakeOff() end })

function script:Create()
	self:Sleep(1)
	if not self.mine then return end
	self:WaitUntil(function() return self.layer == "ground" end, 12)
	self:Sleep(1)
	probe.look(self, "ground")
	self:Send(self, "look", "refused")
	self:TakeOff()
	self:Sleep(4)
	probe.look(self, "up")
	self:GoTo(self.x + 150, self.z)
	self:Sleep(3)
	probe.look(self, "high")
	self:SetAltitude(30)
	self:GoTo(self.x - 150, self.z)
	self:Sleep(3)
	probe.look(self, "low")
	self:Sleep(3)
	probe.look(self, "lowat")
	self:Land()
	self:WaitUntil(function() return self.layer == "ground" end, 12)
	self:Sleep(1)
	probe.look(self, "down")
	probe.done(self)
end
return script
