-- A unit that builds on its pieces as a script meets it (host_test.c, Yard). The test starts its
-- steps under names the engine has: Activate, Deactivate, StartMoving, StopMoving, EndTransport.
local script = TA.UnitScript{}
local base, pad1, pad2, nano, link = TA.Pieces("base", "pad1", "pad2", "nano", "link")

function script:Create()
	local q = self:Queue()
	print("free", self:PieceFree(pad1), self:PieceFree(pad2))
	print("queue", #q, q[1].name, q[1].count, q[2].name, q[2].count)
	local job, why = self:Build("tank", pad1)
	print("build", job.unit, job.name, job.piece == pad1, job:Progress(), why)
	print("same", self:Jobs()[1] == job, #self:Jobs())
	print("taken", self:Build("tank", pad1))
	print("unknown", self:Build("boat", pad2))
	print("after", self:PieceFree(pad1), self:PieceFree(pad2))
	print("speed", job:Speed(0.5), pcall(job.Speed, job, 2))
	print("pause", job:Pause(), job:Pause(false))
	print("stranger", pcall(job.Progress, {}))
	print("lookalike", pcall(job.Progress, setmetatable({ unit = job.unit }, {})))
	self.first = job
end

-- Each call answers another way, in this order.
function script:ChooseBay(name)
	self.asked = (self.asked or 0) + 1
	print("choosebay", self.asked, name)
	if self.asked == 1 then return pad2 end
	if self.asked == 2 then return nil end
	if self.asked == 3 then return 5 end
	if self.asked == 4 then error("no bay") end
	return false
end

function script:BuildStarted(job)
	print("started", job.unit, job.name, job.piece == pad1 and "pad1" or job.piece == pad2 and "pad2", job == self.first, job:Progress())
end

function script:BuildDone(job)
	print("done", job.unit, job:Progress(), job:Pause(), #self:Jobs(), select(2, job:Cancel()))
	TA.Sleep(0.1)
	print("release", self:Release(job.unit), self:Release(job.unit))
end

function script:BuildStopped(job)
	print("stopped", job.unit, job:Progress(), job:Speed(1))
end

function script:Activate() print("progress", self.first:Progress(), #self:Jobs()) end

function script:Deactivate()
	self.second = self:Build("plane", pad2)
	print("second", self.second.unit, self.second.name)
end

function script:StartMoving()
	print("point", self:Release(self.second.unit, 700, 900))
	print("half", pcall(self.Release, self, self.second.unit, 700))
end

function script:StopMoving()
	print("cancel", self.second:Cancel(), self.second:Cancel())
	local built = self:Units{ builtBy = self }
	print("built", #built, built[1], built[2])
	print("builtby", pcall(self.Units, self, { builtBy = built[1] }))
end

function script:EndTransport()
	print("copy", self:Build("tank", pad2))
	print("copyjob", self:Jobs()[1]:Pause())
	print("copyrelease", self:Release(self:Jobs()[1].unit))
end

function script:RockUnit()
	if self.third then self.third:Cancel() self.third = nil return end
	local one = self:Build("tank", pad1)
	one:Cancel()
	self.third = self:Build("tank", pad2)
	print("reused", one.unit == self.third.unit, self.third.piece == pad2 and "pad2", select(1, one:Cancel()), select(2, one:Cancel()))
end
