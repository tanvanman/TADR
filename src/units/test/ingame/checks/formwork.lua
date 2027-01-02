-- carrier: ARMCK
-- stimulus: repair
-- seconds: 24
-- set: WorkerTime=30
-- part: AIRC ARMCA none Objectname=ARMCK WorkerTime=60
-- script.forms of a builder at work: it takes off, and finishes from the air what it had begun on the ground.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
script.forms = { walk = { unit = "@SELF@" }, air = { unit = "@AIRC@" } }
local nozzle = Game.Pieces("nozzle")

function script:StartBuilding() self:SetBuildStance(true) end
function script:StopBuilding() self:SetBuildStance(false) end
function script:NanoFrom() self.sprayed = true return nozzle end

function script:Create()
	check.ok("it works", self:WaitUntil(function() return self.sprayed end, 8))
	local frame = self.order and self.order.unit
	check.ok("on a frame", frame and frame.progress < 1, frame and frame.progress)
	check.eq("air", self:Become("air"), self)
	self:Sleep(0.1)
	check.eq("it flies", self.layer, "air")
	check.ok("with the same work", self.order and self.order.unit == frame, self.order and self.order.kind)
	check.ok("which was not done yet", frame.progress < 1, frame.progress)
	check.ok("and which it finishes", self:WaitUntil(function() return frame.progress == 1 end, 13), frame.progress)
	check.done()
end
return script
