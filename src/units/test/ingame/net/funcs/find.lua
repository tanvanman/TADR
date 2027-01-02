-- carrier: ARMTHOVR
-- set: Builder=1 WorkerTime=30000
-- builds: @GUN@
-- part: GUN ARMSTUMP gun.lua
-- beside: mine ARMFAV 120 0
-- beside: mine ARMPW -90 0
-- beside: other STURDY 0 170
-- reach: 400
-- seconds: 40
-- see near: 4 ARMPW ARMFAV -> filter.near filter.within
-- see aboard: 1 @GUN@ -> filter.host
-- see role: 1 0 -> filter.role
-- see builder: 1 @GUN@ -> filter.builder
-- see category: ARMFAV ARMPW -> filter.category
-- see info: ARMFAV 1 -> filter.info
-- see foes: own 1 @STURDY@ 4 | copy 0 nil 4 -> filter.owner
-- see done: yes
-- Every field of a filter: both machines find the same units, but for the enemies. Those are the ones
-- the unit's player sees, which its own machine alone knows.
local probe = Game.Include("scripts/znprobe.lua")
local script = Game.UnitScript{}
script.hardpoints = { turret1 = { holds = "extension", takes = { "@GUN@" } } }
local looks = {}
local function name(list, i) return list[i] and list[i].name end
-- the unit itself, its turret, and the two beside it, the nearest first
local function around(more) more.within = 160 return Game.Units(more) end

function looks.near(self)
	local all, names = around{ near = self }, {}
	for _, u in ipairs(all) do if u.name == "ARMPW" or u.name == "ARMFAV" then names[#names + 1] = u.name end end
	return #all, names[1], names[2]
end
function looks.aboard(self) local all = Game.Units{ host = self } return #all, name(all, 1) end
function looks.role(self) return #Game.Units{ host = self, role = "extension" }, #Game.Units{ host = self, role = { "drone", "passenger" } } end
function looks.builder(self) local all = Game.Units{ builder = self } return #all, name(all, 1) end
function looks.category(self) return name(around{ near = self, category = "TANK", name = "ARMFAV" }, 1), name(around{ near = self, category = "KBOT" }, 1) end
function looks.info(self) return name(around{ near = self, speed = { min = (Game.UnitInfo("ARMFAV").speed + Game.UnitInfo("ARMPW").speed) / 2 }, name = { "ARMFAV", "ARMPW" } }, 1), #around{ near = self, side = "ARM", name = "ARMPW" } end
function looks.foes(self)
	local foes = Game.Units{ owner = "enemy", near = self, within = 220 }
	return #foes, name(foes, 1), #Game.Units{ owner = { "me", "ally" }, near = self, within = 160 }
end
probe.on(script, looks)

function script:UnitFinished(unit) self.gun = unit end
function script:Became()
	self:Sleep(1)
	if not self.mine then return end
	self:Build("@GUN@", "turret1")
	self:WaitUntil(function() return self.gun end, 10)
	self:Sleep(1)
	for _, key in ipairs{ "near", "aboard", "role", "builder", "category", "info", "foes" } do probe.look(self, key) end
	probe.done(self)
end
return script
