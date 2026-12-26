-- The network step's unit that builds on a piece (network.py): a tank that builds a scout on its
-- turret and sets it down beside itself. The machine that owns it decides: there Build, the job's
-- functions and Release work, and on the other machine's copy they say why not. What is built is
-- told on both machines.
local script = TA.UnitScript{}
local turret = TA.Pieces("turret")

local function said(...)                -- what a call gave back, as one text
	local words = {}
	for i = 1, select("#", ...) do words[i] = tostring((select(i, ...))) end
	return table.concat(words, " ")
end
local function log(self, what, more) TA.Log(("%s at %d, mine %s%s"):format(what, self.id, tostring(self.mine), more and ": " .. more or "")) end

function script:Create()
	TA.Sleep(3)
	log(self, "builds", said(self:Build("ARMFAV", turret) ~= nil))
end

function script:StartBuilding() log(self, "starts building") end
function script:StopBuilding() log(self, "stops building") end

function script:BuildStarted(job)
	log(self, "started", ("unit %d %s"):format(job.unit.id, job.name))
	if not self.mine then
		log(self, "copy", said(self:Build("ARMFAV", turret)) .. " | " .. said(job:Pause(true)) .. " | " .. said(job:Cancel()))
	end
end

function script:BuildDone(job)
	log(self, "done", ("unit %d, built %d"):format(job.unit.id, #self:Units{ builtBy = self }))
	TA.Sleep(1)
	local x, _, z = self:Position()
	log(self, "release", said(self:Release(job.unit, x + 64, z)))
	TA.Sleep(4)
	local fx, _, fz = job.unit:Position()
	log(self, "released", ("unit %d is %d from the tank, carried %d"):format(job.unit.id, math.floor(math.sqrt((fx - x) ^ 2 + (fz - z) ^ 2) + 0.5), #self:Carried()))
end
