-- carrier: ARMTHOVR
-- set: Builder=1 WorkerTime=30000
-- part: AIRC ARMATLAS none Objectname=ARMTHOVR FootprintX=4 FootprintZ=4 cruisealt=90 Builder=1 WorkerTime=30000 Amphibious=1
-- room: sky
-- seconds: 50
-- see low: low
-- see walks: ground true
-- see high: high
-- see done: yes
-- An aircraft held low becomes a hovercraft and lifts its limit then: when it flies again, its copy flies as
-- high as it does. The word that the limit is lifted reaches a copy that flies no more.
local probe = Game.Include("scripts/znprobe.lua")
local script = Game.UnitScript{}
script.forms = { sea = { unit = "@SELF@" }, air = { unit = "@AIRC@" } }
local looks = {}
-- Its highest and lowest in two seconds: a copy held at another height rises or sinks by its own engine
-- between the owner's messages, which bring it back.
local function height(self)
	local top, lowest = -1e9, 1e9
	for _ = 1, 60 do
		local h = self.y - math.max(Game.GroundHeight(self.x, self.z), Game.waterLevel)
		top, lowest = math.max(top, h), math.min(lowest, h)
		self:Sleep(1 / 30)
	end
	return lowest > 15 and top < 50 and "low" or lowest > 80 and "high" or ("%.0f to %.0f"):format(lowest, top)
end
looks.low, looks.high = height, height
function looks.walks(self) return self.layer, self.name == "@SELF@" end
probe.on(script, looks)

function script:Became(old)
	if old == self or self.begun then return end
	self.begun = true
	self:Sleep(1)
	if not self.mine then return end
	self:Become("air")
	self:Sleep(0.2)                         -- it changes at the end of its turn
	self:SetAltitude(30)
	local x, z = self.x, self.z
	self:Patrol({ { x + 200, z }, { x, z } })       -- its height is steered while it moves, and the patrol goes on in each form
	self:Sleep(5)
	self:SetAltitude(31)
	self:Sleep(1)
	probe.look(self, "low")
	self:Sleep(2.5)
	self:Become("sea")
	self:Sleep(7)
	probe.look(self, "walks")
	self:SetAltitude()
	self:Sleep(5)                           -- the word goes out four times in some three seconds
	self:Become("air")
	self:Sleep(6)
	probe.look(self, "high")
	self:Sleep(2.5)
	probe.done(self)
end
return script
