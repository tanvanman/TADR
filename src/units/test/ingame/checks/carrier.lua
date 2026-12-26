-- carrier: ARMATLAS
-- cob: none
-- sea: yes
-- set: Objectname=ARMTSHIP Amphibious=1 Floater=1 WaterLine=3 MaxWaterDepth=255 MaxSlope=255 Builder=1 WorkerTime=600 cruisealt=60 MaxVelocity=1 Acceleration=0.2
-- builds: CORPT
-- part: HULL ARMTSHIP hull.lua Builder=1 WorkerTime=600
-- seconds: 28
-- loaded: 4 the aircraft the ship became is in the air with its five boats
-- A carrier that flies and sails: two unit types with one model. The aircraft sits on the water,
-- begins four boats on its four arms, takes off and finishes them in the air, sets down on the
-- water and becomes the ship (parts/hull.lua), which sails, begins a fifth and becomes the
-- aircraft again, which finishes it in the air.
local check = TA.Include("scripts/zchecklib.lua")
local script = TA.UnitScript{}
local arms = { TA.Pieces("arm1", "arm2", "arm3", "arm4") }
local arm5 = TA.Pieces("arm5")
local BOAT = TA.UnitInfo("CORPT")
local STEP = 20 / BOAT.buildTime            -- of a boat, a tick: WorkerTime 600 is 20 a tick
local TICK = 1 / 30
local done = 0

function script:BuildDone() done = done + 1 end     -- with BuildDone, what is built stays on its arm

local function layer(self, want, seconds)
	for _ = 1, seconds * 30 do
		if self:Layer() == want then return true end
		TA.Sleep(TICK)
	end
	return false
end

-- The second aircraft: what the ship became.
function script:Became(old, word, boats, progress)
	self.again = true
	check.eq("the ship became the aircraft again, with what it was handed", word, "up")
	check.eq("it sits on the water", self:Layer(), "ground")
	local jobs = self:Jobs()
	check.eq("the build that was under way is its own now", #jobs, 1)
	local fifth = jobs[1]
	if not fifth then return check.done() end
	check.ok("on the arm of the same name, as far along as it was", fifth.piece == arm5 and fifth.name == "CORPT" and fifth:Progress() >= progress, fifth:Progress())
	check.eq("with the frame and the boats the ship carried", #self:Carried(), boats + 1)
	check.eq("TakeOff", self:TakeOff(), true)
	check.ok("and it flies off the water", layer(self, "air", 6), self:Layer())
	local before = done
	for _ = 1, 150 do
		if done > before then break end
		TA.Sleep(TICK)
	end
	check.ok("the fifth boat is finished in the air, and BuildDone comes to the new unit", done == before + 1 and fifth:Progress() == 1, fifth:Progress())
	self.boats = boats + 1
	check.done()
end

-- The saved game has the second aircraft alone: neither the first nor the ship is in it.
function script:Loaded()
	TA.Sleep(1)
	check.eq("a unit that became another keeps its table in a saved game", self.again, true)
	check.eq("and what it carries", #self:Carried(), self.boats)
	check.eq("it is in the air still", self:Layer(), "air")
	check.eq("and builds nothing", #self:Jobs(), 0)
	check.done()
end

function script:Create()
	TA.Sleep(0.2)
	if self.again then return end
	local x0, y0, z0 = self:Position()
	check.eq("an aircraft made on the water sits on it", self:Layer(), "ground")
	check.near("at its waterline", y0, TA.WaterLevel() - 3, 2)

	local jobs = {}
	for i, arm in ipairs(arms) do jobs[i] = self:Build("CORPT", arm) end
	check.ok("it begins a boat on each of its four arms", jobs[1] and jobs[2] and jobs[3] and jobs[4])
	if not (jobs[1] and jobs[2] and jobs[3] and jobs[4]) then return check.done() end
	TA.Sleep(1)
	check.near("on the water each is 30 ticks of the whole WorkerTime along in a second", jobs[4]:Progress(), 30 * STEP, 2 * STEP)

	check.eq("TakeOff", self:TakeOff(), true)
	check.ok("it takes off with them", layer(self, "air", 6), self:Layer())
	self:GoTo(x0 + 100, z0 + 40)
	local before = jobs[1]:Progress()
	TA.Sleep(1)
	check.near("and builds as fast in the air", jobs[1]:Progress() - before, 30 * STEP, 2 * STEP)
	local _, y = self:Position()
	check.ok("it is off the water", y > TA.WaterLevel() + 20, y)
	local fx, fy, fz = jobs[3].unit:Position()
	local px, py, pz = self:PiecePosition(arms[3])
	check.ok("a frame flies with its arm", math.max(math.abs(fx - px), math.abs(fy - py), math.abs(fz - pz)) < 3, fx - px .. " " .. fy - py .. " " .. fz - pz)
	for _ = 1, 240 do
		if done == 4 then break end
		TA.Sleep(TICK)
	end
	check.eq("the four boats are finished", done, 4)
	check.eq("and stay on its arms", #self:Carried(), 4)

	for _ = 1, 240 do                       -- over the point: an aircraft with nothing to do lands by itself, one that carries does not
		local x, _, z = self:Position()
		if TA.Distance(x - x0 - 100, z - z0 - 40) < 30 then break end
		TA.Sleep(TICK)
	end
	check.eq("Land", self:Land(), true)
	check.ok("it sets down on the water", layer(self, "ground", 10), self:Layer())
	_, y = self:Position()
	check.near("at its waterline again", y, TA.WaterLevel() - 3, 2)
	local ship, why = self:Become("@HULL@", self.info.name, 4)
	check.ok("and becomes the ship", ship ~= nil and ship.name == "@HULL@", why)
end

return script
