-- carrier: ARMTHOVR
-- stimulus: sky
-- set: Builder=1 WorkerTime=30000
-- part: LOW ARMATLAS none Objectname=ARMTHOVR FootprintX=4 FootprintZ=4 cruisealt=30 Builder=1 WorkerTime=30000 Amphibious=1
-- part: HIGH ARMATLAS none Objectname=ARMTHOVR FootprintX=4 FootprintZ=4 cruisealt=110 Builder=1 WorkerTime=30000 Amphibious=1
-- part: SIEGE ARMTHOVR none canmove=0
-- seconds: 40
-- A unit's limits while it changes form: a limit on its speed is lifted in a form that can not move, and one on its
-- height holds in the next form as it was given, not as low as the form flew that it was given in.
-- net/funcs/reform.lua is the second between two machines.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
script.forms = { sea = { unit = "@SELF@" }, low = { unit = "@LOW@" }, high = { unit = "@HIGH@" }, siege = { unit = "@SIEGE@" } }

local function height(self) return self.y - math.max(Game.GroundHeight(self.x, self.z), Game.waterLevel) end
local function top(self, seconds)
	local most = 0
	for _ = 1, seconds * 30 do
		most = math.max(most, height(self))
		self:Sleep(1 / 30)
	end
	return most
end
local function become(self, form)
	check.eq(form, self:Become(form), self)
	self:Sleep(0.2)                         -- it changes at the end of its turn
end

function script:Create()
	self:Sleep(0.1)
	check.eq("held still", self:SetSpeedLimit(0), true)
	become(self, "siege")
	local done, why = self:SetSpeedLimit(0.5)
	check.ok("what can not move takes no limit on its speed", done == false and tostring(why):find("does not move", 1, true), why)
	done, why = self:SetSpeedLimit()
	check.ok("but the one it had is lifted", done, why)
	become(self, "sea")
	local x = self.x
	check.eq("GoTo", self:GoTo(x + 120, self.z), true)
	self:Sleep(5)
	check.ok("it goes", self.x - x > 20, self.x - x)
	become(self, "low")
	check.eq("a height over what it flies at", self:SetAltitude(80), true)
	check.eq("GoTo in the air", self:GoTo(x + 200, self.z), true)
	check.near("it flies no higher than its unit file says", top(self, 7), 30, 12)
	become(self, "high")
	check.eq("GoTo higher", self:GoTo(x, self.z), true)
	check.near("it flies at the height it was given", top(self, 8), 80, 14)
	check.done()
end
return script
