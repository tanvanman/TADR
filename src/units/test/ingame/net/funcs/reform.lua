-- carrier: ARMTHOVR
-- set: Builder=1 WorkerTime=30000
-- part: LOW ARMATLAS none Objectname=ARMTHOVR FootprintX=4 FootprintZ=4 cruisealt=30 Builder=1 WorkerTime=30000 Amphibious=1
-- part: HIGH ARMATLAS none Objectname=ARMTHOVR FootprintX=4 FootprintZ=4 cruisealt=110 Builder=1 WorkerTime=30000 Amphibious=1
-- room: sky
-- seconds: 60
-- see low: true low
-- see high: true middle
-- see done: yes
-- An aircraft is given a height over what its form flies at, and becomes one that flies higher: it flies at that
-- height then, and so does its copy, which had the word of it in the old form too.
local probe = Game.Include("scripts/znprobe.lua")
local script = Game.UnitScript{}
script.forms = { sea = { unit = "@SELF@" }, low = { unit = "@LOW@" }, high = { unit = "@HIGH@" } }
local looks = {}
local function height(self)
	local top, lowest = -1e9, 1e9
	for _ = 1, 60 do
		local h = self.y - math.max(Game.GroundHeight(self.x, self.z), Game.waterLevel)
		top, lowest = math.max(top, h), math.min(lowest, h)
		self:Sleep(1 / 30)
	end
	return lowest > 15 and top < 48 and "low" or lowest > 62 and top < 98 and "middle" or ("%.0f to %.0f"):format(lowest, top)
end
function looks.low(self) return self.name == "@LOW@", height(self) end
function looks.high(self) return self.name == "@HIGH@", height(self) end
probe.on(script, looks)

function script:Became(old)
	if old == self or self.begun then return end
	self.begun = true
	self:Sleep(1)
	if not self.mine then return end
	self:Become("low")
	self:Sleep(0.2)                         -- it changes at the end of its turn
	local x, z = self.x, self.z
	self:Patrol({ { x + 200, z }, { x, z } })
	self:Sleep(13)                          -- the other machine has the new form within ten seconds
	probe.look(self, "low")
	self:Sleep(2.5)
	self:Halt()
	self:Sleep(3)
	self:SetAltitude(80)
	self:Sleep(0.5)
	self:Become("high")
	self:Sleep(1)
	self:Patrol({ { x + 200, z }, { x, z } })
	self:Sleep(13)
	probe.look(self, "high")
	self:Sleep(2.5)
	probe.done(self)
end
return script
