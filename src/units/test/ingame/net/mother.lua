-- The network step's mothership (network.py): she builds a drone on a piece, sends it out, calls it
-- back and takes it apart. Her machine alone decides; after each step both machines log where they
-- have the drone, and the other one that its copy gives no orders.
local script = TA.UnitScript{ drones = { "ZN88", range = 400 } }
local turret1, turret2 = TA.Pieces("turret1", "turret2")

local function log(self, what, more) TA.Log(("%s at %d, mine %s: %s"):format(what, self.id, tostring(self.mine), more)) end
local function tell(self, when) self:Tell("look", when, self.drone) end

-- As net/shot.lua: a unit that took another's place is no frame on the other machine.
function script:Create()
	TA.Sleep(1)
	if self.mine and self.name ~= "ZN89" then self:Become("ZN89") end
end

function script:Became()
	TA.Sleep(1)
	if self.mine then log(self, "builds", tostring(self:Build("ZN88", turret1) ~= nil)) end
end

function script:BuildDone(job)
	self.drone = job.unit
	if not self.mine then return end
	TA.Sleep(2)
	tell(self, "built")
	TA.Sleep(2)
	local x, _, z = self:Position()
	log(self, "goes", tostring(self.drone:GoTo(x + 200, z)))
end

function script:DroneIdle(drone)
	TA.Sleep(3)
	tell(self, "out")
	TA.Sleep(2)
	log(self, "docks", tostring(drone:Dock(turret2)))
end

function script:DroneDocked(drone, piece)
	TA.Sleep(3)
	tell(self, "docked")
	TA.Sleep(2)
	log(self, "reclaims", tostring(drone:Reclaim()))
	TA.WaitUntil(function() return not drone.health end, 20)
	TA.Sleep(3)
	tell(self, "gone")
end

function script:Message(name, _, when, drone)
	if name ~= "look" then return end
	local x, _, z = self:Position()
	local dx, _, dz = drone:Position()
	log(self, when, dx and ("drone %d is %d away, carried %d"):format(drone.id, math.floor(math.sqrt((dx - x) ^ 2 + (dz - z) ^ 2) + 0.5), #self:Carried()) or "no drone")
	if not self.mine and dx then log(self, "copy", select(2, drone:GoTo(x, z)) or "obeys") end
end
return script
