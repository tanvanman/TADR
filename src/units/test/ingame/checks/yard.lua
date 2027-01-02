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
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
local pad, beam1, beam2 = Game.Pieces("pad", "beam1", "beam2")
script.hardpoints = { pad = { holds = "build" }, beam1 = { holds = "build" }, beam2 = { holds = "build" } }
local TANK = Game.UnitInfo("ARMFLASH")
local STEP = 20 / TANK.buildTime            -- of a tank, a tick: WorkerTime 600 is 20 a tick
local started = 0

function script:UnitBegun() started = started + 1 end
function script:UnitFinished(unit) self.finished = unit.id end      -- with UnitFinished, what is built stays on its piece

function script:ChooseHardpoint(name)
	if not self.open then return nil end        -- the player's scout waits until the loaded game
	return pad
end

function script:Create()
	local made = Game.time
	self:Sleep(0.1)
	if self.wasLoaded then return end           -- the game from the save: Loaded makes the checks
	local scout = self:Build("ARMFAV", beam2)    -- at the plant's middle, where abtest.py clicks to select the plant: the click finds the plant
	while scout and not self.finished do self:Sleep(0.1) end
	local tank = self:Build("ARMFLASH", beam1)
	check.ok("a scout is built and a tank begun", scout and tank)
	if not (scout and tank) then return check.done() end
	tank:SetBuildSpeed(0.5)
	self:Sleep(1)
	tank:SetBuildSpeed(0)
	self:Sleep(0.1)
	self.frame, self.done = tank.id, tank.progress
	check.near("the tank is paused a second of half speed in", self.done, 15 * STEP, STEP)
	while #self.queue == 0 and Game.time - made < 13 do self:Sleep(0.1) end      -- the click comes 10 seconds after the unit is made
	local queue = self.queue
	check.ok("the scout clicked in the menu waits in the queue", #queue == 1 and queue[1].name == "ARMFAV" and queue[1].count == 1, #queue)
	self.built = #Game.Units{ builder = self }
	check.eq("the unit has built two", self.built, 2)
	check.done()
end

function script:Loaded()
	self.wasLoaded = true
	self:Start(function(self)
		self:Sleep(0.1)
		local jobs, queue = check.builds(self), self.queue
		local tank = jobs[1]
		check.eq("the build that was under way is there again", #jobs, 1)
		if not tank then return check.done() end
		check.ok("of the same unit, on the same piece", tank.id == self.frame and tank.name == "ARMFLASH" and tank.hardpoint == "beam1", tank.id)
		check.eq("as far along as it was", tank.progress, self.done)
		check.eq("UnitBegun came for it again", started, 1)
		check.ok("the queue has the scout", #queue == 1 and queue[1].name == "ARMFAV" and queue[1].count == 1, #queue)
		check.eq("Game.Units{ builder = self } has what it had built", #Game.Units{ builder = self }, self.built)
		check.eq("both are on their pieces", #Game.Units{ host = self }, 2)
		self:Sleep(2)
		check.eq("the build is paused still, and whole", tank.progress, self.done)
		tank:SetBuildSpeed(0.5)
		self:Sleep(1)
		check.near("and goes on at the speed it is given", tank.progress - self.done, 15 * STEP, STEP / 2)
		local x, z = self.x, self.z
		check.eq("the finished scout is set down", self:Detach(Game.Unit(self.finished), x, z + 90), true)
		self.open = true
		local scout, waited = nil, 0
		while not scout and waited < 3 do
			self:Sleep(0.1) waited = waited + 0.1
			scout = self:UnitOn(pad)
		end
		check.ok("and the queued scout is begun once ChooseHardpoint gives it a piece", scout and scout.name == "ARMFAV", waited)
		check.eq("which empties the queue", #self.queue, 0)
		check.eq("UnitBegun came for it", started, 2)
		check.done()
	end)
end
