-- carrier: ARMTHOVR
-- stimulus: sky
-- set: Builder=1 WorkerTime=30000
-- part: AIRC ARMATLAS none Objectname=ARMTHOVR FootprintX=4 FootprintZ=4 cruisealt=90 Builder=1 WorkerTime=30000 Amphibious=1
-- seconds: 30
-- A limit on its height that an aircraft had is lifted after it has become a hovercraft: when it flies
-- again it flies as high as its unit file says. net/funcs/eased.lua is the same between two machines.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
script.forms = { sea = { unit = "@SELF@" }, air = { unit = "@AIRC@" } }

local function height(self) return self.y - math.max(Game.GroundHeight(self.x, self.z), Game.waterLevel) end

function script:Create()
	self:Sleep(0.1)
	check.eq("air", self:Become("air"), self)
	self:Sleep(0.2)                         -- it changes at the end of its turn
	check.eq("held low", self:SetAltitude(30), true)
	check.eq("GoTo", self:GoTo(self.x + 150, self.z), true)      -- it rises with its first move
	self:Sleep(6)
	check.near("it flies low", height(self), 30, 12)
	check.eq("sea", self:Become("sea"), self)
	self:Sleep(5)
	local done, why = self:SetAltitude(30)
	check.ok("a hovercraft takes no limit on its height", done == false and tostring(why):find("no aircraft", 1, true), why)
	done, why = self:SetAltitude()
	check.ok("but the one it had is lifted", done, why)
	check.eq("air again", self:Become("air"), self)
	self:Sleep(0.2)
	check.eq("GoTo again", self:GoTo(self.x - 150, self.z), true)
	self:Sleep(6)
	check.near("it flies high", height(self), 90, 14)
	check.done()
end
return script
