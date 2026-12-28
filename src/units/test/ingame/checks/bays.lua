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
-- the player queued in its build menu, which ChooseHardpoint gives a piece.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
local arm1, arm2, arm3, arm4, arm5, link, magnet, turret, door1 =
	Game.Pieces("arm1", "arm2", "arm3", "arm4", "arm5", "link", "magnet", "turret", "door1")
script.hardpoints = {}
for _, piece in ipairs{ arm1, arm2, arm3, arm4, arm5, link, magnet, turret, door1 } do script.hardpoints[piece] = { holds = "build" } end
local BOAT = Game.UnitInfo("ARMPT")
local STEP = 20 / BOAT.buildTime            -- of a boat, a tick: WorkerTime 600 is 20 a tick
local started, done, stopped, begun, ended = {}, {}, {}, 0, 0
local function tick() return math.floor(Game.time * 30 + 0.5) end
local function carries(self, unit)
	for _, carried in ipairs(Game.Units{ host = self }) do if carried == unit then return true end end
	return false
end
local function count(t) local n = 0 for _ in pairs(t) do n = n + 1 end return n end

function script:StartBuilding() begun = begun + 1 end
function script:StopBuilding() ended = ended + 1 end
function script:UnitBegun(unit, hardpoint) started[unit.id] = { unit = unit, on = hardpoint } end
function script:UnitCancelled(unit, hardpoint) stopped[unit.id] = { unit = unit, on = hardpoint, name = unit.name, progress = unit.progress, health = unit.health } end
function script:UnitFinished(unit, hardpoint) done[unit.id] = { at = tick(), carried = carries(self, unit) } end

-- The player's boat: no piece the first two times, so that it is seen waiting in the queue.
function script:ChooseHardpoint(name)
	self.asked = (self.asked or 0) + 1
	if self.asked == 1 then
		check.eq("ChooseHardpoint gets the name of the type the player queued", name, "ARMPT")
		self.askedAt = tick()
		return nil
	elseif self.asked == 2 then
		check.near("with no piece given, it is asked again a second later", tick() - self.askedAt, 30, 1)
		local queue = self.queue
		check.ok("and the boat waits in self.queue", #queue == 1 and queue[1].name == "ARMPT" and queue[1].count == 1,
			#queue .. " " .. tostring(queue[1] and queue[1].name) .. " " .. tostring(queue[1] and queue[1].count))
		return nil
	end
	return door1
end

local function fromMenu(self)
	local waited = 0
	while not self.asked and waited < 12 do self:Sleep(0.1) waited = waited + 0.1 end
	check.ok("the click in the build menu reached ChooseHardpoint", self.asked, "it was never asked")
	local mine
	while not mine and waited < 16 do
		self:Sleep(0.1) waited = waited + 0.1
		mine = self:UnitOn(door1)
	end
	check.ok("the piece it gave got the boat", mine and mine.name == "ARMPT", mine and mine.name)
	if not mine then return end
	check.eq("which left the queue", #self.queue, 0)
	check.eq("ChooseHardpoint was asked three times for it", self.asked, 3)
	local at = tick()
	while not done[mine.id] and tick() - at < 150 do self:Sleep(0.1) end
	check.ok("and UnitFinished came for it", done[mine.id], "after " .. tick() - at .. " ticks")
end

function script:UnitArrived(aircraft) check.ok("UnitArrived is not called for an aircraft the ship builds", false, aircraft.name) end
function script:UnitLeft(aircraft) check.ok("nor UnitLeft", false, aircraft.name) end

function script:Create()
	self:Start(fromMenu)
	-- What the game does not build on a piece.
	local unit, why = self:Build("NOSUCH", arm1)
	check.ok("Build of a name the game has not gives false, and why", unit == false and why == "there is no such unit", why)
	unit, why = self:Build("ARMROY", arm1)
	check.ok("of a type not in the unit's build list", unit == false and tostring(why):find("not in the unit's build list"), why)
	unit, why = self:Build("ARMLLT", arm1)
	check.ok("of a building", unit == false and tostring(why):find("does not move"), why)

	-- Four boats at once, while the ship sails.
	local jobs, arms = {}, { arm1, arm2, arm3, arm4 }
	local t0 = tick()
	for i, arm in ipairs(arms) do jobs[i] = self:Build("ARMPT", arm) end
	check.ok("Build gives a unit for each of four pieces", jobs[1] and jobs[2] and jobs[3] and jobs[4])
	if not (jobs[1] and jobs[2] and jobs[3] and jobs[4]) then return check.done() end
	check.eq("the four are under construction", #check.builds(self), 4)
	check.ok("each is a unit with its type's name, its host, its hardpoint and what it is there", tostring(jobs[2]):match("^unit %d+$") and jobs[2].name == "ARMPT" and jobs[2].host == self
		and jobs[2].hardpoint == "arm2" and jobs[2].role == "build", tostring(jobs[2]) .. " " .. tostring(jobs[2].name) .. " " .. tostring(jobs[2].hardpoint) .. " " .. tostring(jobs[2].role))
	check.eq("and UnitOn gives it", self:UnitOn("arm2"), jobs[2])
	check.eq("self.building is a type it builds", self.building, "ARMPT")
	check.eq("a piece with a build on it is not free", (self:UnitOn(arm1) == nil), false)
	check.eq("and another is", (self:UnitOn(arm5) == nil), true)
	unit, why = self:Build("ARMPT", arm1)
	check.ok("Build on a piece that is taken gives false, and why", unit == false and why == "the piece is taken", why)
	self:Sleep(1)
	local same = true
	for i = 1, 4 do same = same and math.abs(jobs[i].progress - 30 * STEP) <= STEP end
	check.ok("after a second each of the four is 30 ticks of the whole WorkerTime along", same, jobs[1].progress .. " " .. jobs[4].progress .. " for " .. 30 * STEP)
	local vx, vz = self.vx, self.vz
	check.ok("the ship sails while it builds", math.sqrt(vx * vx + vz * vz) > 1.5, vx .. " " .. vz)
	check.eq("UnitBegun came for each", count(started), 4)
	check.ok("with the unit Build gave, and its hardpoint", started[jobs[3].id] and started[jobs[3].id].unit == jobs[3] and started[jobs[3].id].on == "arm3")
	check.eq("StartBuilding came once, with the first", begun, 1)
	self:Sleep(1)
	local off = 0
	for i = 1, 4 do
		local fx, fy, fz = jobs[i].x, jobs[i].y, jobs[i].z
		local px, py, pz = self:PiecePosition(arms[i])
		off = math.max(off, math.abs(fx - px), math.abs(fy - py), math.abs(fz - pz))
	end
	check.ok("each frame is where its piece is, as the ship moves", off < 2, off)
	local useOfFour = Game.Unit(self.id).metalUse     -- the game's own figure, which it brings up to date once a second
	while count(done) < 4 and tick() - t0 < 200 do self:Sleep(0) end
	local took = {}
	for i = 1, 4 do took[i] = done[jobs[i].id] and done[jobs[i].id].at - t0 or -1 end
	local whole = math.ceil(BOAT.buildTime / 20)
	check.ok("the four are done together, in the time of one: BuildTime / (WorkerTime / 30) ticks",
		math.abs(took[1] - whole) <= 2 and took[1] == took[2] and took[2] == took[3] and took[3] == took[4], table.concat(took, " ") .. " for " .. whole)
	self:Sleep(0.1)
	check.eq("StopBuilding came once, after the last", ended, 1)
	check.eq("a finished unit is at 1", jobs[1].progress, 1)
	check.eq("and none is under construction", #check.builds(self), 0)
	check.ok("what is finished stays on its piece: UnitFinished found it carried", done[jobs[1].id].carried and #Game.Units{ host = self } == 4, #Game.Units{ host = self })
	check.eq("so its piece is not free", (self:UnitOn(arm1) == nil), false)

	-- One boat alone, then slowed, paused and cancelled.
	local one = self:Build("ARMPT", arm5)
	self:Sleep(1)
	check.near("one boat alone is no faster than each of the four", one.progress, 30 * STEP, STEP)
	self:Sleep(1.5)
	local useOfOne = Game.Unit(self.id).metalUse
	check.near("a boat alone takes its metal over its build time", useOfOne, BOAT.metal * 30 * STEP, 1)
	check.near("and the four took four times the metal a second", useOfFour / useOfOne, 4, 0.1)
	Game.Log(("note metal a second, a second into the builds: %.1f for four, %.1f for one"):format(useOfFour, useOfOne))
	check.eq("StartBuilding came again", begun, 2)
	check.fails("SetBuildSpeed takes 0 to 1", nil, one.SetBuildSpeed, one, 2)
	local before = one.progress
	check.eq("SetBuildSpeed(0.5)", one:SetBuildSpeed(0.5), true)
	self:Sleep(1)
	check.near("builds at half the speed", one.progress - before, 15 * STEP, STEP / 2)
	one:SetBuildSpeed(0.25)
	before = one.progress
	check.eq("SetBuildSpeed(0)", one:SetBuildSpeed(0), true)
	self:Sleep(2)
	check.eq("stops the work, and the frame keeps what it has", one.progress, before)
	check.eq("a paused build is still one", #check.builds(self), 1)
	one:SetBuildSpeed(0.25)
	self:Sleep(0.5)
	check.near("and goes on at the speed it is given", one.progress - before, 15 * STEP / 4, STEP / 4)
	local had = one.progress
	check.eq("Remove takes it off", self:Remove(one), true)
	self:Sleep(0.2)
	check.ok("UnitCancelled came for it, with its hardpoint", stopped[one.id] and stopped[one.id].unit == one and stopped[one.id].on == "arm5")
	check.eq("and StopBuilding", ended, 2)
	check.eq("its piece is free again", (self:UnitOn(arm5) == nil), true)
	check.eq("the unit that is gone says there how far it came", stopped[one.id].progress, had)
	check.ok("and what it was, but nothing of what it had", stopped[one.id].name == "ARMPT" and stopped[one.id].health == nil and one.health == nil)
	local again, whyNot = self:Remove(one)
	check.ok("and can be removed no more", again == false and type(whyNot) == "string", whyNot)
	local back = 0                              -- the game's own figure of what the unit made, brought up to date once a second
	for n = 1, 12 do back = math.max(back, Game.Unit(self.id).metalMake) self:Sleep(0.1) end
	Game.Log(("note metal back for a boat cancelled at %.2f: %.1f of its %d"):format(had, back, BOAT.metal))
	check.near("the metal the frame took came back to the player", back, had * BOAT.metal, 1)

	-- Setting down what it built. The tank, the hovercraft and the aircraft are built meanwhile.
	local tank, hover, plane = self:Build("ARMFLASH", link), self:Build("ARMSH", turret), self:Build("ARMPEEP", magnet)
	check.ok("three types build at once", tank and hover and plane and #check.builds(self) >= 3)
	if not (tank and hover and plane) then return check.done() end
	local boat1, boat2 = jobs[1], jobs[2]
	local x, z = self.x, self.z
	local set, whyNot = self:Detach(boat1)
	check.ok("a boat is not set down under its piece, where the ship is", set == false and whyNot == "ARMPT cannot stand under its piece", whyNot)
	check.ok("and stays on the ship", carries(self, boat1))
	set, whyNot = self:Detach(boat1, x - 600, z)
	check.ok("nor at a point out of reach", set == false and tostring(whyNot):find("out of reach"), whyNot)
	check.eq("Detach at a point beside the ship", self:Detach(boat1, x - 120, z), true)
	local bx, by, bz = boat1.x, boat1.y, boat1.z
	check.ok("puts the boat there, on the water", math.abs(bx - (x - 120)) < 1 and math.abs(bz - z) < 1 and by == Game.waterLevel, bx - x .. " " .. bz - z .. " " .. by)
	check.ok("and it is carried no more", not carries(self, boat1) and (self:UnitOn(arm1) == nil))
	set, whyNot = self:Detach(boat2, x - 120, z)
	check.ok("a second boat is not set down on the first", set == false and whyNot == "ARMPT cannot stand there", whyNot)
	check.eq("but beside it", self:Detach(boat2, x, z - 100), true)
	local t2 = tick()
	while not (done[tank.id] and done[hover.id] and done[plane.id]) and tick() - t2 < 260 do self:Sleep(0.1) end
	check.ok("the tank, the hovercraft and the aircraft are done", done[tank.id] and done[hover.id] and done[plane.id], tick() - t2)
	-- The boats set down have sailed since: where the hovercraft can be set down, nothing was in the tank's way either.
	x, z = self.x, self.z
	local refused, landed = 0, false
	for _, to in ipairs{ { -110, -100 }, { -120, 0 }, { 0, -110 }, { -60, -60 }, { -110, 60 }, { 60, -100 } } do
		set, whyNot = self:Detach(tank, x + to[1], z + to[2])
		refused = refused + ((set == false and whyNot == "ARMFLASH cannot stand there") and 1 or 0)
		landed = self:Detach(hover, x + to[1], z + to[2])
		if landed then break end
		refused = refused - 1
	end
	check.ok("a hovercraft is set down on deep water", landed)
	check.eq("where a tank is not", refused, 1)
	check.ok("which stays on the ship", carries(self, tank) and not carries(self, hover))
	check.eq("an aircraft is let go where it is", self:Detach(plane), true)
	self:Sleep(1)
	local py = plane.y
	check.ok("and flies", not carries(self, plane) and py > Game.waterLevel + 20, py)
	local built, names = Game.Units{ builder = self }, {}
	for _, unit in ipairs(built) do names[unit.name] = (names[unit.name] or 0) + 1 end
	check.ok("Game.Units{ builder = self } has what it built, set down or not",
		names.ARMPT and names.ARMPT >= 4 and names.ARMFLASH == 1 and names.ARMSH == 1 and names.ARMPEEP == 1 and #built == names.ARMPT + 3,
		#built .. " units, " .. tostring(names.ARMPT) .. " boats")
	while not self.asked or (self.asked < 3 and tick() - t0 < 500) do self:Sleep(0.1) end
	self:Sleep(5)
	check.done()
end
