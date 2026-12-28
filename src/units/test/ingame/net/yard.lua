-- The network step's unit that builds on a piece (network.py): a tank that builds a scout on its
-- turret and sets it down beside itself. The machine that owns it decides: there Build,
-- SetBuildSpeed, Remove and Detach work, and on the other machine's copy they say why not. What is built is
-- told on both machines.
local script = Game.UnitScript{}
script.hardpoints = { turret = { holds = "build" } }

local function said(...)                -- what a call gave back, as one text
	local words = {}
	for i = 1, select("#", ...) do words[i] = tostring((select(i, ...))) end
	return table.concat(words, " ")
end
local function log(self, what, more) Game.Log(("%s at %d, mine %s%s"):format(what, self.id, tostring(self.mine), more and ": " .. more or "")) end

function script:Create()
	self:Sleep(3)
	log(self, "builds", said(self:Build("ARMFAV", "turret") and true))
end

function script:StartBuilding() log(self, "starts building") end
function script:StopBuilding() log(self, "stops building") end

function script:UnitBegun(scout, hardpoint)
	log(self, "started", ("unit %d %s"):format(scout.id, scout.name))
	if not self.mine then
		log(self, "copy", said(self:Build("ARMFAV", "turret")) .. " | " .. said(scout:SetBuildSpeed(0)) .. " | " .. said(self:Remove(scout)))
	end
end

function script:UnitFinished(scout, hardpoint)
	log(self, "done", ("unit %d, built %d"):format(scout.id, #Game.Units{ builder = self }))
	self:Sleep(1)
	local x, z = self.x, self.z
	log(self, "release", said(self:Detach(scout, x + 64, z)))
	self:Sleep(4)
	local fx, fz = scout.x, scout.z
	log(self, "released", ("unit %d is %d from the tank, carried %d"):format(scout.id, math.floor(math.sqrt((fx - x) ^ 2 + (fz - z) ^ 2) + 0.5), #Game.Units{ host = self }))
end
