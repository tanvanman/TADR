-- The network step's mothership (network.py): she builds a drone on a piece, sends it out, calls it
-- back and takes it apart. Her machine alone decides; after each step both machines log where they
-- have the drone, and the other one that its copy gives no orders.
local script = Game.UnitScript{}
local DOCK = { holds = "drone", takes = { "ZN88" }, range = 400 }
script.hardpoints = { turret1 = DOCK, turret2 = DOCK }

local function log(self, what, more) Game.Log(("%s at %d, mine %s: %s"):format(what, self.id, tostring(self.mine), more)) end
local function carried(self)            -- her drones on board: those that are away have her as their host too
	local count = 0
	for _, unit in ipairs(Game.Units{ host = self }) do if unit.layer == "carried" then count = count + 1 end end
	return count
end
local function tell(self, when) self:Send(self, "look", when, self.drone) end

-- As net/shot.lua: a unit that took another's place is no frame on the other machine.
function script:Create()
	self:Sleep(1)
	if self.mine and self.name ~= "ZN89" then self:Become("ZN89") end
end

function script:Became()
	self:Sleep(1)
	if self.mine then log(self, "builds", tostring(self:Build("ZN88", "turret1") and true)) end
end

function script:UnitFinished(drone)
	self.drone = drone
	if not self.mine then return end
	self:Sleep(2)
	tell(self, "built")
	self:Sleep(2)
	local x, z = self.x, self.z
	log(self, "goes", tostring(self.drone:GoTo(x + 200, z)))
end

function script:UnitIdle(drone)
	self:Sleep(3)
	tell(self, "out")
	self:Sleep(2)
	log(self, "docks", tostring(drone:Dock("turret2")))
end

function script:UnitArrived(drone, hardpoint)
	self:Sleep(3)
	tell(self, "docked")
	self:Sleep(2)
	log(self, "reclaims", tostring(drone:Reclaim()))
	self:WaitUntil(function() return not drone.health end, 20)
	self:Sleep(3)
	tell(self, "gone")
end

function script:Message(from, name, when, drone)
	if name ~= "look" then return end
	local x, z = self.x, self.z
	local dx, dz = drone.x, drone.z
	log(self, when, dx and ("drone %d is %d away, carried %d"):format(drone.id, math.floor(math.sqrt((dx - x) ^ 2 + (dz - z) ^ 2) + 0.5), carried(self)) or "no drone")
	if not self.mine and dx then log(self, "copy", select(2, drone:GoTo(x, z)) or "obeys") end
end
return script
