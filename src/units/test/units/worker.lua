-- Everything COB does beyond a turret: the callbacks of moving, building, carrying and pads, the
-- unit's own values, and the units it carries.
local script = TA.UnitScript{}
local base, pad1, pad2, nano, link = TA.Pieces("base", "pad1", "pad2", "nano", "link")

function script:Create() self.log = {} end
local function note(self, ...) self.log[#self.log + 1] = table.concat({ ... }, " ") end

function script:MoveRate(n) note(self, "rate", n) end
function script:WaterState(n) note(self, "water", n) end
function script:StartBuilding(heading, pitch) note(self, "build", heading, pitch) end
function script:StopBuilding() note(self, "stop") end
function script:Wind(speed, heading) note(self, "wind", speed, heading) end
function script:Metal(amount) note(self, "metal", amount) end
function script:Damaged(health) note(self, "damaged", health) end
function script:BeginTransport(height) note(self, "begin", height) end
function script:EndTransport() note(self, "end") end

function script:Pickup(passenger)
	note(self, "pickup", passenger.id, tostring(passenger), tostring(passenger == self.asked))
	local ok, why = self:Attach(passenger, link)
	note(self, "attach", tostring(ok), tostring(why))
	local list = self:Carried()
	note(self, "carried", #list, list[1] and list[1].id or "-")
	self.passenger = passenger
end

function script:Drop(passenger, x, z)
	note(self, "drop at", x, z)
	local ok, why = self:Detach(passenger)
	note(self, "detach", tostring(ok), tostring(why), #self:Carried())
	ok, why = self:Detach(passenger)
	note(self, "again", tostring(ok), why)
end

function script:NanoFrom() return nano end
function script:BuildFrom() return pad1 end
function script:CarryAt(passenger) self.asked = passenger; return link end
function script:LandingPads() return { pad1, pad2 } end

-- The values, by their names and by COB's numbers; SetOn makes the game call Activate at once.
function script:Activate() note(self, "activate", tostring(self:On())) end
function script:Deactivate() note(self, "deactivate", tostring(self:On())) end

function script:TargetCleared()
	note(self, "on", tostring(self:On()))
	self:SetOn(true)
	self:SetArmored(true)
	self:SetBusy(true)
	self:SetBuildStance(true)
	self:SetYardOpen(true)
	self:SetBuggerOff(true)
	note(self, "set", tostring(self:On()), tostring(self:Armored()), tostring(self:Busy()), tostring(self:BuildStance()),
		tostring(self:YardOpen()), tostring(self:BuggerOff()))
	self:SetOn(false)
	self:Set(20, 0)
	note(self, "get", self:Get(1), self:Get(20), self:Get(6), self:Get(99), self:Get(7, 3))
	note(self, "orders", self:MoveState(), self:FireState())
	note(self, "map", TA.GroundHeight(100, 200), TA.Distance(3, 4), TA.Angle(0, 5))
	local taken, why = self:Attach(self.passenger or self.asked, link)
	note(self, "stranger", tostring(taken), tostring(why))
	TA.Sleep(0)
	note(self, "slept")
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
	bad[#bad + 1] = tostring(pcall(TA.GroundHeight, -1, 0))
	bad[#bad + 1] = tostring(pcall(self.SetOn, self))
	print("worker bad", table.concat(bad, " "))
	return true
end
