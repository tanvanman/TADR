-- carrier: ARMVP
-- set: WorkerTime=600
-- builds: ARMFAV ARMFLASH
-- then: queue ARMFAV
-- seconds: 14
-- loaded: 13 a build that was paused, the queue and what the unit built are put back, and go on
-- A plant with three bays, for the saved game. In the game as it starts it finishes a scout, begins
-- a tank that it slows and pauses, and leaves the scout the player clicks in its menu waiting in
-- the queue; abtest.py's `saved` step saves the game, loads it in a game started afresh, and must
-- read these checks a second time, where Loaded makes the ones on what came back.
local check = TA.Include("scripts/zchecklib.lua")
local script = TA.UnitScript{}
local pad, beam1, beam2 = TA.Pieces("pad", "beam1", "beam2")
local TANK = TA.UnitInfo("ARMFLASH")
local STEP = 20 / TANK.buildTime            -- of a tank, a tick: WorkerTime 600 is 20 a tick
local started = 0

function script:BuildStarted(job) started = started + 1 end
function script:BuildDone(job) self.finished = job.unit.id end      -- with BuildDone, what is built stays on its piece

function script:ChooseBay(name)
	if not self.open then return nil end        -- the player's scout waits until the loaded game
	return pad
end

function script:Create()
	local made = TA.GameTime()
	TA.Sleep(0.1)
	if self.wasLoaded then return end           -- the game from the save: Loaded makes the checks
	local scout = self:Build("ARMFAV", beam2)    -- at the plant's middle, where abtest.py clicks to select the plant: the click finds the plant
	while scout and not self.finished do TA.Sleep(0.1) end
	local tank = self:Build("ARMFLASH", beam1)
	check.ok("a scout is built and a tank begun", scout and tank)
	if not (scout and tank) then return check.done() end
	tank:Speed(0.5)
	TA.Sleep(1)
	tank:Pause(true)
	TA.Sleep(0.1)
	self.frame, self.progress = tank.unit.id, tank:Progress()
	check.near("the tank is paused a second of half speed in", self.progress, 15 * STEP, STEP)
	while #self:Queue() == 0 and TA.GameTime() - made < 13 do TA.Sleep(0.1) end      -- the click comes 10 seconds after the unit is made
	local queue = self:Queue()
	check.ok("the scout clicked in the menu waits in the queue", #queue == 1 and queue[1].name == "ARMFAV" and queue[1].count == 1, #queue)
	self.built = #self:Units{ builtBy = self }
	check.eq("the unit has built two", self.built, 2)
	check.done()
end

function script:Loaded()
	self.wasLoaded = true
	self:Start(function(self)
		TA.Sleep(0.1)
		local jobs, queue = self:Jobs(), self:Queue()
		local tank = jobs[1]
		check.eq("the build under way is one of self:Jobs() again", #jobs, 1)
		if not tank then return check.done() end
		check.ok("of the same unit, on the same piece", tank.unit.id == self.frame and tank.name == "ARMFLASH" and tank.piece == beam1, tank.unit.id)
		check.eq("as far along as it was", tank:Progress(), self.progress)
		check.eq("BuildStarted came for it again", started, 1)
		check.ok("the queue has the scout", #queue == 1 and queue[1].name == "ARMFAV" and queue[1].count == 1, #queue)
		check.eq("self:Units{ builtBy = self } has what it had built", #self:Units{ builtBy = self }, self.built)
		check.eq("both are on their pieces", #self:Carried(), 2)
		TA.Sleep(2)
		check.eq("the build is paused still, and whole", tank:Progress(), self.progress)
		tank:Pause(false)
		TA.Sleep(1)
		check.near("and goes on at the speed that was set", tank:Progress() - self.progress, 15 * STEP, STEP / 2)
		local x, _, z = self:Position()
		check.eq("the finished scout is set down", self:Release(TA.Unit(self.finished), x, z + 90), true)
		self.open = true
		local scout, waited = nil, 0
		while not scout and waited < 3 do
			TA.Sleep(0.1) waited = waited + 0.1
			for _, job in ipairs(self:Jobs()) do if job.piece == pad then scout = job end end
		end
		check.ok("and the queued scout is begun once ChooseBay gives it a piece", scout and scout.name == "ARMFAV", waited)
		check.eq("which empties the queue", #self:Queue(), 0)
		check.eq("BuildStarted came for it", started, 2)
		check.done()
	end)
end
