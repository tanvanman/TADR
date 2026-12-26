-- carrier: ARMTSHIP
-- sea: yes
-- stimulus: move
-- set: Builder=1 WorkerTime=600 BuildDistance=160
-- menus: ARMSY
-- builds: ARMPT ARMSH ARMFLASH ARMPEEP ARMLLT
-- then: build ARMPT
-- seconds: 26
-- expect: ^note 
-- A ship that builds on its pieces while it sails: four boats at once, each as fast as one alone;
-- a build slowed, paused and cancelled; what it built set down on the water, or not; and a boat
-- the player queued in its build menu, which ChooseBay gives a piece.
local check = TA.Include("scripts/zchecklib.lua")
local script = TA.UnitScript{}
local arm1, arm2, arm3, arm4, arm5, link, magnet, turret, door1 =
	TA.Pieces("arm1", "arm2", "arm3", "arm4", "arm5", "link", "magnet", "turret", "door1")
local BOAT = TA.UnitInfo("ARMPT")
local STEP = 20 / BOAT.buildTime            -- of a boat, a tick: WorkerTime 600 is 20 a tick
local started, done, stopped, begun, ended = {}, {}, {}, 0, 0
local function tick() return math.floor(TA.GameTime() * 30 + 0.5) end
local function carries(self, unit)
	for _, carried in ipairs(self:Carried()) do if carried == unit then return true end end
	return false
end
local function count(t) local n = 0 for _ in pairs(t) do n = n + 1 end return n end

function script:StartBuilding() begun = begun + 1 end
function script:StopBuilding() ended = ended + 1 end
function script:BuildStarted(job) started[job.unit.id] = { job = job, at = tick() } end
function script:BuildStopped(job) stopped[job.unit.id] = { job = job, at = tick() } end
function script:BuildDone(job) done[job.unit.id] = { job = job, at = tick(), carried = carries(self, job.unit) } end

-- The player's boat: no piece the first two times, so that it is seen waiting in the queue.
function script:ChooseBay(name)
	self.asked = (self.asked or 0) + 1
	if self.asked == 1 then
		check.eq("ChooseBay gets the name of the type the player queued", name, "ARMPT")
		self.askedAt = tick()
		return nil
	elseif self.asked == 2 then
		check.near("with no piece given, it is asked again a second later", tick() - self.askedAt, 30, 1)
		local queue = self:Queue()
		check.ok("and the boat waits in self:Queue()", #queue == 1 and queue[1].name == "ARMPT" and queue[1].count == 1,
			#queue .. " " .. tostring(queue[1] and queue[1].name) .. " " .. tostring(queue[1] and queue[1].count))
		return nil
	end
	return door1
end

local function fromMenu(self)
	local waited = 0
	while not self.asked and waited < 12 do TA.Sleep(0.1) waited = waited + 0.1 end
	check.ok("the click in the build menu reached ChooseBay", self.asked, "it was never asked")
	local mine
	while not mine and waited < 16 do
		TA.Sleep(0.1) waited = waited + 0.1
		for _, job in ipairs(self:Jobs()) do if job.piece == door1 then mine = job end end
	end
	check.ok("the piece it gave got the boat", mine and mine.name == "ARMPT", mine and mine.name)
	if not mine then return end
	check.eq("which left the queue", #self:Queue(), 0)
	check.eq("ChooseBay was asked three times for it", self.asked, 3)
	local at = tick()
	while not done[mine.unit.id] and tick() - at < 150 do TA.Sleep(0.1) end
	check.ok("and BuildDone came for it", done[mine.unit.id], "after " .. tick() - at .. " ticks")
end

function script:Landed(aircraft) check.ok("Landed is not called for an aircraft the ship builds", false, aircraft.name) end
function script:TookOff(aircraft) check.ok("nor TookOff", false, aircraft.name) end

function script:Create()
	self:Start(fromMenu)
	-- What the game does not build on a piece.
	local job, why = self:Build("NOSUCH", arm1)
	check.ok("Build of a name the game has not gives nothing, and why", job == nil and why == "there is no such unit type", why)
	job, why = self:Build("ARMROY", arm1)
	check.ok("of a type not in the unit's build list", job == nil and tostring(why):find("not in the unit's build list"), why)
	job, why = self:Build("ARMLLT", arm1)
	check.ok("of a building", job == nil and tostring(why):find("does not move"), why)

	-- Four boats at once, while the ship sails.
	local jobs, arms = {}, { arm1, arm2, arm3, arm4 }
	local t0 = tick()
	for i, arm in ipairs(arms) do jobs[i] = self:Build("ARMPT", arm) end
	check.ok("Build gives a job for each of four pieces", jobs[1] and jobs[2] and jobs[3] and jobs[4])
	if not (jobs[1] and jobs[2] and jobs[3] and jobs[4]) then return check.done() end
	check.eq("self:Jobs() has the four", #self:Jobs(), 4)
	check.ok("a job has its unit, its type's name and its piece", tostring(jobs[2].unit):match("^unit %d+$") and jobs[2].name == "ARMPT" and jobs[2].piece == arm2,
		tostring(jobs[2].unit) .. " " .. tostring(jobs[2].name))
	check.eq("a piece with a build on it is not free", self:PieceFree(arm1), false)
	check.eq("and another is", self:PieceFree(arm5), true)
	job, why = self:Build("ARMPT", arm1)
	check.ok("Build on a piece that is taken gives nothing, and why", job == nil and why == "the piece is taken", why)
	TA.Sleep(1)
	local same = true
	for i = 1, 4 do same = same and math.abs(jobs[i]:Progress() - 30 * STEP) <= STEP end
	check.ok("after a second each of the four is 30 ticks of the whole WorkerTime along", same, jobs[1]:Progress() .. " " .. jobs[4]:Progress() .. " for " .. 30 * STEP)
	local vx, _, vz = self:Velocity()
	check.ok("the ship sails while it builds", math.sqrt(vx * vx + vz * vz) > 1.5, vx .. " " .. vz)
	check.eq("BuildStarted came for each", count(started), 4)
	check.ok("with the job Build gave", started[jobs[3].unit.id] and started[jobs[3].unit.id].job == jobs[3])
	check.eq("StartBuilding came once, with the first", begun, 1)
	TA.Sleep(1)
	local off = 0
	for i = 1, 4 do
		local fx, fy, fz = jobs[i].unit:Position()
		local px, py, pz = self:PiecePosition(arms[i])
		off = math.max(off, math.abs(fx - px), math.abs(fy - py), math.abs(fz - pz))
	end
	check.ok("each frame is where its piece is, as the ship moves", off < 2, off)
	local useOfFour = TA.Unit(self.id).metalUse     -- the game's own figure, which it brings up to date once a second
	while count(done) < 4 and tick() - t0 < 200 do TA.Sleep(0) end
	local took = {}
	for i = 1, 4 do took[i] = done[jobs[i].unit.id] and done[jobs[i].unit.id].at - t0 or -1 end
	local whole = math.ceil(BOAT.buildTime / 20)
	check.ok("the four are done together, in the time of one: BuildTime / (WorkerTime / 30) ticks",
		math.abs(took[1] - whole) <= 2 and took[1] == took[2] and took[2] == took[3] and took[3] == took[4], table.concat(took, " ") .. " for " .. whole)
	TA.Sleep(0.1)
	check.eq("StopBuilding came once, after the last", ended, 1)
	check.eq("a finished job is at 1", jobs[1]:Progress(), 1)
	check.eq("and no longer in self:Jobs()", #self:Jobs(), 0)
	check.ok("what is finished stays on its piece: BuildDone found it carried", done[jobs[1].unit.id].carried and #self:Carried() == 4, #self:Carried())
	check.eq("so its piece is not free", self:PieceFree(arm1), false)

	-- One boat alone, then slowed, paused and cancelled.
	local one = self:Build("ARMPT", arm5)
	TA.Sleep(1)
	check.near("one boat alone is no faster than each of the four", one:Progress(), 30 * STEP, STEP)
	TA.Sleep(1.5)
	local useOfOne = TA.Unit(self.id).metalUse
	check.near("a boat alone takes its metal over its build time", useOfOne, BOAT.metal * 30 * STEP, 1)
	check.near("and the four took four times the metal a second", useOfFour / useOfOne, 4, 0.1)
	TA.Log(("note metal a second, a second into the builds: %.1f for four, %.1f for one"):format(useOfFour, useOfOne))
	check.eq("StartBuilding came again", begun, 2)
	check.fails("job:Speed takes 0 to 1", nil, one.Speed, one, 2)
	local before = one:Progress()
	check.eq("job:Speed(0.5)", one:Speed(0.5), true)
	TA.Sleep(1)
	check.near("builds at half the speed", one:Progress() - before, 15 * STEP, STEP / 2)
	one:Speed(0.25)
	before = one:Progress()
	check.eq("job:Pause(true)", one:Pause(true), true)
	TA.Sleep(2)
	check.eq("stops the work, and the frame keeps what it has", one:Progress(), before)
	check.eq("a paused build is still one of self:Jobs()", #self:Jobs(), 1)
	one:Pause(false)
	TA.Sleep(0.5)
	check.near("job:Pause(false) goes on, at the speed that was set", one:Progress() - before, 15 * STEP / 4, STEP / 4)
	local had = one:Progress()
	check.eq("job:Cancel()", one:Cancel(), true)
	TA.Sleep(0.2)
	check.ok("BuildStopped came for it", stopped[one.unit.id] and stopped[one.unit.id].job == one)
	check.eq("and StopBuilding", ended, 2)
	check.eq("its piece is free again", self:PieceFree(arm5), true)
	check.eq("the job says how far it came", one:Progress(), had)
	local again, whyNot = one:Cancel()
	check.ok("and can be cancelled no more", again == false and type(whyNot) == "string", whyNot)
	local back = 0                              -- the game's own figure of what the unit made, brought up to date once a second
	for n = 1, 12 do back = math.max(back, TA.Unit(self.id).metalMake) TA.Sleep(0.1) end
	TA.Log(("note metal back for a boat cancelled at %.2f: %.1f of its %d"):format(had, back, BOAT.metal))
	check.near("the metal the frame took came back to the player", back, had * BOAT.metal, 1)

	-- Setting down what it built. The tank, the hovercraft and the aircraft are built meanwhile.
	local tank, hover, plane = self:Build("ARMFLASH", link), self:Build("ARMSH", turret), self:Build("ARMPEEP", magnet)
	check.ok("three types build at once", tank and hover and plane and #self:Jobs() >= 3)
	if not (tank and hover and plane) then return check.done() end
	local boat1, boat2 = jobs[1].unit, jobs[2].unit
	local x, _, z = self:Position()
	local set, whyNot = self:Release(boat1)
	check.ok("a boat is not set down under its piece, where the ship is", set == false and whyNot == "ARMPT cannot stand under its piece", whyNot)
	check.ok("and stays on the ship", carries(self, boat1))
	set, whyNot = self:Release(boat1, x - 600, z)
	check.ok("nor at a point out of reach", set == false and tostring(whyNot):find("out of reach"), whyNot)
	check.eq("Release at a point beside the ship", self:Release(boat1, x - 120, z), true)
	local bx, by, bz = boat1:Position()
	check.ok("puts the boat there, on the water", math.abs(bx - (x - 120)) < 1 and math.abs(bz - z) < 1 and by == TA.WaterLevel(), bx - x .. " " .. bz - z .. " " .. by)
	check.ok("and it is carried no more", not carries(self, boat1) and self:PieceFree(arm1))
	set, whyNot = self:Release(boat2, x - 120, z)
	check.ok("a second boat is not set down on the first", set == false and whyNot == "ARMPT cannot stand there", whyNot)
	check.eq("but beside it", self:Release(boat2, x, z - 100), true)
	local t2 = tick()
	while not (done[tank.unit.id] and done[hover.unit.id] and done[plane.unit.id]) and tick() - t2 < 260 do TA.Sleep(0.1) end
	check.ok("the tank, the hovercraft and the aircraft are done", done[tank.unit.id] and done[hover.unit.id] and done[plane.unit.id], tick() - t2)
	-- The boats set down have sailed since: where the hovercraft can be set down, nothing was in the tank's way either.
	x, _, z = self:Position()
	local refused, landed = 0, false
	for _, to in ipairs{ { -110, -100 }, { -120, 0 }, { 0, -110 }, { -60, -60 }, { -110, 60 }, { 60, -100 } } do
		set, whyNot = self:Release(tank.unit, x + to[1], z + to[2])
		refused = refused + ((set == false and whyNot == "ARMFLASH cannot stand there") and 1 or 0)
		landed = self:Release(hover.unit, x + to[1], z + to[2])
		if landed then break end
		refused = refused - 1
	end
	check.ok("a hovercraft is set down on deep water", landed)
	check.eq("where a tank is not", refused, 1)
	check.ok("which stays on the ship", carries(self, tank.unit) and not carries(self, hover.unit))
	check.eq("an aircraft is let go where it is", self:Release(plane.unit), true)
	TA.Sleep(1)
	local _, py = plane.unit:Position()
	check.ok("and flies", not carries(self, plane.unit) and py > TA.WaterLevel() + 20, py)
	local built, names = self:Units{ builtBy = self }, {}
	for _, unit in ipairs(built) do names[unit.name] = (names[unit.name] or 0) + 1 end
	check.ok("self:Units{ builtBy = self } has what it built, set down or not",
		names.ARMPT and names.ARMPT >= 4 and names.ARMFLASH == 1 and names.ARMSH == 1 and names.ARMPEEP == 1 and #built == names.ARMPT + 3,
		#built .. " units, " .. tostring(names.ARMPT) .. " boats")
	while not self.asked or (self.asked < 3 and tick() - t0 < 500) do TA.Sleep(0.1) end
	TA.Sleep(5)
	check.done()
end
