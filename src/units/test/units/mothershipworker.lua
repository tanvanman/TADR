-- A mothership and its drones (host_test.c, Drones): what the script says of them, the orders it
-- gives, what it is told, and its menu. The test starts its steps under names the engine has.
local script = Game.UnitScript{}
script.hardpoints = {
	pad1 = { holds = "drone", takes = { "tank", "Boat" }, range = 300, orphans = "stay", repairs = true, targetable = false },
	pad2 = { holds = "aircraft" },
	[(Game.Pieces("link"))] = { holds = "aircraft", repairs = true },
}

local drone
function script:UnitIdle(d) print("idle", d.id, d == drone) end
function script:UnitArrived(d, hardpoint) print("docked", d.id, hardpoint) end
function script:UnitLeft(d, hardpoint) print("left", d.id, hardpoint) end
function script:UnitLost(d, hardpoint) print("lost", d.id, d.name, hardpoint) end
function script:UnitRepaired(d, hardpoint) print("repaired", d.id, hardpoint) end
function script:Message(from, name, value) print("menu", name, type(value), tostring(value), from.id, from == self.owner) end

function script:Activate()
	drone = Game.Units{ host = self, role = "drone" }[1]
	print("drones", #Game.Units{ role = "drone" }, #Game.Units{ role = "drone", name = "tank" }, #Game.Units{ role = { "drone", "extension" }, name = { "boat", "plane" } })
	print("drone", drone.role, drone.host == self, drone.hardpoint)
	print("go", drone:GoTo(100, 200))
	print("attack", drone:Attack(self))
	print("strike", drone:Attack(5, 6))
	print("guard", drone:Guard(self))
	print("patrol", drone:Patrol({ { 1, 2 }, { 3, 4 } }))
	print("dock", drone:Dock("pad1"))
	print("halt", drone:Halt())
	print("repair", drone:Repair())
	print("reclaim", drone:Reclaim())
	print("keep", drone:Reclaim(false))
	print("own", self:Patrol({ { 7, 8 } }))
	print("layer", drone.layer, drone.order and drone.order.kind)
	print("mother", self.host)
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
	print("written", pcall(function() drone.health = 5 end))
	print("kept", pcall(function() drone.task = 5 end))
end

function script:StopMoving()
	print("set", self:SetMenu("aa", 10), self:SetMenu("rebuild", true), self:SetMenu("state", "busy"))
	print("again", self:SetMenu("aa", 12), self:SetMenu("rebuild", nil))
	print("long", pcall(self.SetMenu, self, ("x"):rep(32), 1))
	print("text", pcall(self.SetMenu, self, "t", ("x"):rep(33)))
	print("sort", pcall(self.SetMenu, self, "t", {}))
	print("nan", pcall(self.SetMenu, self, "aa", 0 / 0), self.menu.aa)
	print("read", self.menu.aa, self.menu.rebuild, self.menu.state, pcall(function() self.menu.aa = 5 end))
end

function script:PaceChanged()
	for i = 1, 62 do self:SetMenu("v" .. i, i) end
	print("full", self:SetMenu("more", 1))
end
return script
