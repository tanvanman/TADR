-- Everything COB does beyond a turret: the callbacks of moving, building, carrying and pads, the
-- unit's own values, and the units it carries.
local script = Game.UnitScript{}
local base, pad1, pad2, nano, link = Game.Pieces("base", "pad1", "pad2", "nano", "link")
script.hardpoints = {
	pad1 = { holds = "build" },
	pad2 = { holds = "aircraft" },
	[nano] = { holds = "aircraft" },
	link = { holds = "passenger" },
}

function script:Create() self.log = {} end
local function note(self, ...) self.log[#self.log + 1] = table.concat({ ... }, " ") end

function script:PaceChanged(n) note(self, "pace", n) end
function script:SurfaceChanged(n) note(self, "surface", n) end
function script:StartBuilding(heading, pitch) note(self, "build", heading, pitch) end
function script:StopBuilding() note(self, "stop") end
function script:WindChanged(speed, heading) note(self, "wind", speed, heading) end
function script:MetalChanged(amount) note(self, "metal", amount) end
function script:Damaged(health) note(self, "damaged", health) end
function script:StartTransport(height) note(self, "begin", height) end
function script:StopTransport() note(self, "end") end

function script:ChooseHardpoint(name, unit)
	if self.full then return nil end
	self.asked = unit
	return link
end

function script:Pickup(passenger)
	note(self, "pickup", passenger.id, tostring(passenger), tostring(passenger == self.asked))
	local ok, why = self:Attach(passenger)
	note(self, "attach", tostring(ok), tostring(why))
	local list = Game.Units{ host = self }
	note(self, "carried", #list, list[1] and list[1].id or "-", list[1] and list[1].role or "-", list[1] and list[1].hardpoint or "-", tostring(self:UnitOn(link)))
	self.passenger = passenger
end

function script:Drop(passenger, x, z)
	note(self, "drop at", x, z)
	local ok, why = self:Detach(passenger)
	note(self, "detach", tostring(ok), tostring(why), #Game.Units{ host = self })
	ok, why = self:Detach(passenger)
	note(self, "again", tostring(ok), why)
end

script.NanoFrom = { nano, link }

-- The values, by their names and by COB's numbers; SetOn makes the game call Activate at once.
function script:Activate() note(self, "activate", tostring(self.on)) end
function script:Deactivate() note(self, "deactivate", tostring(self.on)) end

function script:TargetLost()
	note(self, "on", tostring(self.on))
	self:SetOn(true)
	self:SetArmored(true)
	self:SetBusy(true)
	self:SetBuildStance(true)
	self:SetYardOpen(true)
	self:SetBuggerOff(true)
	note(self, "set", tostring(self.on), tostring(self.armored), tostring(self.busy), tostring(self.buildStance),
		tostring(self.yardOpen), tostring(self.buggerOff))
	self:SetOn(false)
	self:Set(20, 0)
	note(self, "get", self:Get(1), self:Get(20), self:Get(6), self:Get(99), self:Get(7, 3))
	note(self, "orders", self.moveState, self.fireState)
	note(self, "map", Game.GroundHeight(100, 200), self:DistanceTo(103, 304), self:AngleTo(100, 305))
	self:Sleep(0)
	note(self, "slept")
end

-- A unit no transport order is about.
function script:StopMoving()
	local function try(what, ...)
		local ok, why = self:Attach(...)
		note(self, what, tostring(ok), tostring(why))
		if ok then self:Detach((...)) end
	end
	try("attach nearby", self.passenger)
	try("attach hidden", self.passenger, "hidden")
	try("attach by name", self.passenger, "Link")
	try("attach on pad1", self.passenger, "pad1")
	try("attach on base", self.passenger, base)
	try("attach self", self)
end

function script:Fire()
	for _, line in ipairs(self.log) do print("worker", line) end
	self.log = {}
end

function script:Aim()
	local bad = {}
	bad[#bad + 1] = tostring(pcall(self.Attach, self, 7, link))
	bad[#bad + 1] = tostring(pcall(self.Get, self, 1.5))
	bad[#bad + 1] = tostring(pcall(self.Set, self, 1))
	bad[#bad + 1] = tostring(pcall(Game.GroundHeight, -1, 0))
	bad[#bad + 1] = tostring(pcall(self.SetOn, self))
	print("worker bad", table.concat(bad, " "))
	return true
end
