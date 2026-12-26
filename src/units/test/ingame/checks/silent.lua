-- carrier: ARMTHOVR
-- stimulus: room
-- set: Builder=1 WorkerTime=1500
-- menus: ARMVP
-- builds: @GUN@
-- part: GUN ARMSTUMP eager.lua
-- seconds: 18
-- What this hull builds on a piece, no hardpoint of it, has a script that sets a target all the
-- time. A frame does not shoot, nor does a finished unit that is carried; set down, it does.
local check = TA.Include("scripts/zchecklib.lua")
local script = TA.UnitScript{}
local link = TA.Pieces("link")

function script:BuildDone() self.built = true end

function script:Create()
	local job, why = self:Build("@GUN@", link)
	check.ok("the hull builds it", job, why)
	if not job then return check.done() end
	TA.WaitUntil(function() return self.built end, 10)
	check.ok("the build took a while, and its script set a target", self.built and self:Shared("@GUN@ set"), self:Shared("@GUN@ set"))
	check.eq("a frame does not shoot at it", self:Shared("@GUN@ shots"), nil)
	TA.Sleep(3)
	check.eq("nor does the finished unit while it is carried", self:Shared("@GUN@ shots"), nil)
	local x, _, z = self:Position()
	local set, whyNot
	for _, to in ipairs{ { 90, 0 }, { 0, 90 }, { -90, 0 }, { 0, -90 }, { 90, 90 } } do
		set, whyNot = self:Release(job.unit, x + to[1], z + to[2])
		if set then break end
	end
	check.ok("it is set down", set, whyNot)
	TA.Sleep(3)
	check.ok("and shoots", (self:Shared("@GUN@ shots") or 0) > 0, self:Shared("@GUN@ shots"))
	check.done()
end
