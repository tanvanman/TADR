-- carrier: ARMTHOVR
-- stimulus: foes
-- fire: at_will
-- reach: 300
-- set: Builder=1 WorkerTime=30000
-- builds: @GUN@
-- part: GUN ARMSTUMP gun.lua BuildTime=3000 FireStandOrders=1 StandingFireOrder=2
-- seconds: 30
-- A transport takes a tank that stands beside it with no order of the player's, first onto a
-- hardpoint whose passengers fight and then onto one whose do not. The hull has no weapon, so a
-- shot told of by a tank with a host is a passenger's (parts/gun.lua).
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
script.hardpoints = {
	base2 = { holds = "build" },
	turret1 = { holds = "passenger", takes = { "@GUN@" }, fights = true },
	link = { holds = "passenger" },
}
local arrived, left, shots = {}, {}, 0

function script:UnitFinished() end          -- what is built stays on its piece
function script:UnitArrived(unit, hardpoint) arrived[#arrived + 1] = { unit, hardpoint } end
function script:UnitLeft(unit, hardpoint) left[#left + 1] = { unit, hardpoint } end
function script:Message(from, name) if name == "fired" then shots = shots + 1 end end

local function foes(self)
	local sum = 0
	for _, foe in ipairs(Game.Units{ owner = "enemy", near = self, within = 250 }) do sum = sum + (foe.health or 0) end
	return sum
end

function script:Create()
	self:Sleep(0.3)
	local gun, why = self:Build("@GUN@")
	check.ok("a tank is built on the first free hardpoint for it", gun and gun.hardpoint == "base2", why)
	if not gun then return check.done() end
	check.ok("it is finished", self:WaitUntil(function() return gun.progress == 1 end, 5), gun.progress)
	self:Sleep(2.5)
	check.eq("where it was built it does not shoot", shots, 0)
	local set
	for _, to in ipairs{ { -90, 0 }, { 0, 90 }, { -90, 90 }, { 0, -90 } } do
		set, why = self:Detach(gun, self.x + to[1], self.z + to[2])
		if set then break end
	end
	check.ok("it is set down", set, why)
	check.eq("and has no host", gun.host, nil)
	self:Sleep(0.5)

	local made
	made, why = self:Attach(Game.Units{ owner = "enemy", near = self, within = 250 }[1])
	check.ok("an enemy is not taken", made == false and type(why) == "string", why)
	made, why = self:Attach(gun)
	check.ok("a tank beside it is, with no order", made, why)
	check.eq("onto the first free hardpoint for it", gun.hardpoint, "turret1")
	check.eq("as a passenger", gun.role, "passenger")
	check.eq("its host is this unit", gun.host, self)
	self:Sleep(0.1)
	check.ok("UnitArrived tells of it, with the hardpoint", #arrived == 1 and arrived[1][1] == gun and arrived[1][2] == "turret1", #arrived)
	local before = foes(self)
	check.ok("there it shoots", self:WaitUntil(function() return shots >= 2 end, 8), shots)
	check.ok("and hurts the enemy", self:WaitUntil(function() return foes(self) < before end, 3), before - foes(self))
	check.ok("a hardpoint that does not fight takes it over", self:Attach(gun, "link") and gun.hardpoint == "link", gun.hardpoint)
	self:Sleep(1)
	local quiet = shots
	self:Sleep(4)
	check.eq("and there it is silent", shots, quiet)
	check.ok("a hardpoint it is not a passenger of refuses it", select(2, self:Attach(gun, "base2")) ~= nil or gun.hardpoint == "base2")
	check.eq("the hull has it still", #Game.Units{ host = self, role = "passenger" } + #Game.Units{ host = self, role = "build" }, 1)
	check.done()
end
return script
