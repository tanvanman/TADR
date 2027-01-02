-- carrier: ARMTHOVR
-- set: Builder=1 WorkerTime=3000
-- builds: ARMFAV @GUN@ @QUICK@
-- part: GUN ARMSTUMP gun.lua BuildTime=12000
-- part: QUICK ARMFAV - BuildTime=1
-- seconds: 80
-- refused: self:Build self:Remove self:Detach unit:SetBuildSpeed unit:SetHealthBar unit:SetTargetable
-- see begun: turret1 ZNSELF ARMFAV -> script:UnitBegun
-- see frame: same 0.3
-- see role: build turret1 true carried -> self:Build self:UnitOn .role .hardpoint .host
-- see paused: true -> unit:SetBuildSpeed
-- see building: ARMFAV
-- see works: own true | copy *
-- see cancelled: ARMFAV turret1 -> script:UnitCancelled
-- see empty: nil 0 -> self:Remove
-- see finished: ARMFAV turret1 -> script:UnitFinished
-- see down: nil ground -> self:Detach
-- see downat: same 4
-- see mounted: true link -> script:Mounted
-- see extension: extension 1
-- see quick: 1 @QUICK@
-- see lost: link -> script:UnitLost
-- see done: yes
-- What is built on a unit's pieces: begun, paused, cancelled, finished, set down, and taken off.
local probe = Game.Include("scripts/znprobe.lua")
local script = Game.UnitScript{}
script.hardpoints = {
	turret1 = { holds = "build", takes = { "ARMFAV", "@QUICK@" } },
	link = { holds = "extension", takes = { "@GUN@" } },
}
local looks = {}

function script:UnitBegun(unit, hardpoint) self.unit = unit if unit.name == "ARMFAV" then probe.note(self, "begun", hardpoint, "ZNSELF", unit.name) end end
function script:UnitFinished(unit, hardpoint)
	if unit.name == "ARMFAV" then probe.note(self, "finished", unit.name, hardpoint) elseif hardpoint == "link" then self.gun = unit end
end
function script:UnitCancelled(unit, hardpoint) probe.note(self, "cancelled", unit.name, hardpoint) end
function script:UnitLost(unit, hardpoint) probe.note(self, "lost", hardpoint) end

function looks.frame(self) local u = self:UnitOn("turret1") return u and u.progress end
function looks.role(self) local u = self:UnitOn("turret1") return u and u.role, u and u.hardpoint, u and u.host == self, u and u.layer end
-- The other machine has the progress when the unit's turn in the game's stream comes, every 10 seconds
-- here: it is to have some, and the same a whole round later.
function looks.paused(self)
	local u = self:UnitOn("turret1")
	self:WaitUntil(function() return u.progress > 0 end, 12)
	local p = u.progress
	self:Sleep(11)
	return u.progress == p and p > 0 and p < 1
end
function looks.building(self) return self.building end
function looks.works(self) local p = self.buildProgress return type(p) == "number" and p > 0 and p < 1 end
function looks.empty(self) return self:UnitOn("turret1"), #Game.Units{ host = self } end
function looks.down(self, unit) return self:UnitOn("turret1"), unit.layer end
function looks.downat(self, unit) return unit.x, unit.z end
-- built in a tick: it is finished before the other machine has seen it on the piece, unfinished
function looks.quick(self)
	local built = Game.Units{ builder = self, name = "@QUICK@" }
	return #built, built[1] and built[1].name
end
function looks.extension(self) local u = self:UnitOn("link") return u and u.role, #Game.Units{ host = self } end
probe.on(script, looks, {
	["self:Build"] = function(self) return self:Build("ARMFAV", "turret1") end,
	["self:Remove"] = function(self, unit) return self:Remove(unit) end,
	["self:Detach"] = function(self, unit) return self:Detach(unit) end,
	["unit:SetBuildSpeed"] = function(self, unit) return unit:SetBuildSpeed(1) end,
	["unit:SetHealthBar"] = function(self, unit) return unit:SetHealthBar(false) end,
	["unit:SetTargetable"] = function(self, unit) return unit:SetTargetable(true) end })

function script:Became()
	self:Sleep(1)
	if not self.mine then return end
	local unit = self:Build("ARMFAV", "turret1")
	unit:SetBuildSpeed(0.05)
	self:Sleep(1)
	unit:SetBuildSpeed(0)
	self:Sleep(1)
	probe.look(self, "frame")
	probe.look(self, "role")
	probe.look(self, "building")
	probe.look(self, "works")
	probe.look(self, "paused")
	self:Sleep(24)
	self:Send(self, "look", "refused", unit)
	self:Sleep(0.5)
	self:Remove(unit)
	probe.look(self, "empty")
	unit = self:Build("ARMFAV", "turret1")
	self:WaitUntil(function() return unit.progress == 1 end, 10)
	self:Sleep(1)
	for _, to in ipairs{ { -90, 0 }, { 0, 90 }, { 90, 0 }, { 0, -90 } } do
		if self:Detach(unit, self.x + to[1], self.z + to[2]) then break end
	end
	self:Sleep(1)
	probe.look(self, "down", unit)
	probe.look(self, "downat", unit)
	local gun = self:Build("@GUN@", "link")
	self:WaitUntil(function() return self.gun end, 10)
	self:Sleep(1)
	probe.look(self, "extension")
	self:Remove(gun)
	self:Sleep(1)
	self:Build("@QUICK@", "turret1")
	self:Sleep(1)
	probe.look(self, "quick")
	probe.done(self)
end
return script
