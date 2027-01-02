-- carrier: ARMTHOVR
-- stimulus: room
-- set: Builder=1 WorkerTime=1500
-- menus: ARMVP
-- builds: @GUN@
-- part: GUN ARMSTUMP eager.lua
-- seconds: 18
-- What this hull builds on a piece, no extension of it, has a script that sets a target all the
-- time. A frame does not shoot, nor does a finished unit that is carried; set down, it does.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
script.hardpoints = { link = { holds = "build" } }
local link = Game.Pieces("link")

function script:UnitFinished() self.built = true end

function script:Create()
	local gun, why = self:Build("@GUN@", link)
	check.ok("the hull builds it", gun, why)
	if not gun then return check.done() end
	self:WaitUntil(function() return self.built end, 10)
	check.ok("the build took a while, and its script set a target", self.built and self.owner.shared["@GUN@ set"], self.owner.shared["@GUN@ set"])
	check.eq("a frame does not shoot at it", self.owner.shared["@GUN@ shots"], nil)
	self:Sleep(3)
	check.eq("nor does the finished unit while it is carried", self.owner.shared["@GUN@ shots"], nil)
	local x, z = self.x, self.z
	local set, whyNot
	for _, to in ipairs{ { 90, 0 }, { 0, 90 }, { -90, 0 }, { 0, -90 }, { 90, 90 } } do
		set, whyNot = self:Detach(gun, x + to[1], z + to[2])
		if set then break end
	end
	check.ok("it is set down", set, whyNot)
	self:Sleep(3)
	check.ok("and shoots", (self.owner.shared["@GUN@ shots"] or 0) > 0, self.owner.shared["@GUN@ shots"])
	check.done()
end
