-- A unit its script stops on a long move (network.py): SetSpeedLimit(0) on the owner's machine must
-- hold the copy on the other machine too, whose engine moves it between what the owner's sends.
-- Each machine writes twice a second where it has the unit.
local script = Game.UnitScript{}

local function tick() return math.floor(Game.time * 30 + 0.5) end

function script:Create()
	Game.Log(("held %d made"):format(self.id))
	self:Start(function(self)
		while Game.time < 30 do
			Game.Log(("held %d mine %s t%d x%.0f z%.0f"):format(self.id, tostring(self.mine), tick(), self.x, self.z))
			self:Sleep(0.5)
		end
	end)
	if not self.mine then return end
	self:Sleep(2)
	self:GoTo(self.x + 600, self.z)
	self:Sleep(3)
	Game.Log(("held %d stops t%d: %s"):format(self.id, tick(), tostring(self:SetSpeedLimit(0))))
	self:Sleep(6)
	Game.Log(("held %d goes t%d: %s"):format(self.id, tick(), tostring(self:SetSpeedLimit())))
end
return script
