-- A mothership and its drones (host_test.c, Drones): what the script says of them, the orders it
-- gives, what it is told, and its menu. The test starts its steps under names the engine has.
local script = TA.UnitScript{}
script.drones = { "tank", "Boat", range = 300, orphans = "stay" }
script.repairPads = { pad1 = "drones", pad2 = "aircraft", [(TA.Pieces("link"))] = "both" }

local drone
function script:DroneIdle(d) print("idle", d.id, d == drone) end
function script:DroneDocked(d, piece) print("docked", d.id, tostring(piece)) end
function script:DroneLost(d, name) print("lost", d.id, name) end
function script:DroneRepaired(d, piece) print("repaired", d.id, tostring(piece)) end
function script:Menu(name, value) print("menu", name, type(value), tostring(value)) end

function script:Activate()
	drone = self:Drones()[1]
	print("drones", #self:Drones(), #self:Drones("tank"), #self:Drones("boat"))
	print("go", drone:GoTo(100, 200))
	print("attack", drone:Attack(self))
	print("strike", drone:Attack(5, 6))
	print("guard", drone:Guard(self))
	print("patrol", drone:Patrol({ { 1, 2 }, { 3, 4 } }))
	print("dock", drone:Dock((TA.Pieces("pad2"))))
	print("halt", drone:Halt())
	print("repair", drone:Repair())
	print("reclaim", drone:Reclaim())
	print("keep", drone:Reclaim(false))
	print("own", self:Patrol({ { 7, 8 } }))
	print("layer", drone:Layer(), drone:Order() and drone:Order().kind)
	print("mother", self:Mothership())
end

function script:Deactivate()
	print("far", drone:GoTo(900, 900))
end

function script:StartMoving()
	print("point", pcall(drone.GoTo, drone, 1))
	print("minus", pcall(drone.GoTo, drone, -1, 5))
	print("none", pcall(drone.Patrol, drone, {}))
	print("many", pcall(drone.Patrol, drone, { {1,1},{1,1},{1,1},{1,1},{1,1},{1,1},{1,1},{1,1},{1,1},{1,1},{1,1},{1,1},{1,1},{1,1},{1,1},{1,1},{1,1} }))
	print("shape", pcall(drone.Patrol, drone, { { 1 } }))
	print("whom", pcall(drone.Guard, drone, nil))
	print("dot", pcall(drone.GoTo, 5, 5))
	print("wing", pcall(drone.Dock, drone, "wing"))
end

function script:StopMoving()
	print("set", self:SetMenu("aa", 10), self:SetMenu("rebuild", true), self:SetMenu("state", "busy"))
	print("again", self:SetMenu("aa", 12), self:SetMenu("rebuild", nil))
	print("long", pcall(self.SetMenu, self, ("x"):rep(32), 1))
	print("text", pcall(self.SetMenu, self, "t", ("x"):rep(33)))
	print("sort", pcall(self.SetMenu, self, "t", {}))
end

function script:MoveRate1()
	for i = 1, 62 do self:SetMenu("v" .. i, i) end
	print("full", self:SetMenu("more", 1))
end
return script
