-- carrier: ARMASP
-- stimulus: pad
-- seconds: 24
-- expect: ^note 
-- script:CanCallIn: a pad calls in a damaged aircraft of its player that has nothing to do. While it
-- says no, the aircraft stays where it is, as beside a COB script's pad (the case `pad` of cases.py).
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
local nano1 = Game.Pieces("nano1")

script.hardpoints = { landpad = { holds = "aircraft" } }
script.NanoFrom = nano1

-- The fighter the test put beside the pad. Other tests' aircraft are in reach too: they get a no.
function script:CanCallIn(aircraft)
	if not aircraft.x or self:DistanceTo(aircraft) > 160 then return false end
	self.fighter = self.fighter or aircraft
	if aircraft ~= self.fighter then return false end
	self.asked = (self.asked or 0) + 1
	if self.open then self.yes = (self.yes or 0) + 1 end
	return self.open
end

function script:UnitArrived(aircraft, hardpoint) self.landed, self.landedOn, self.open, self.landedAt = aircraft, hardpoint, false, Game.time end
function script:UnitLeft(aircraft) self.left, self.leftAt = aircraft, Game.time end

function script:Create()
	self:Sleep(4)
	local fighter = self.fighter
	check.ok("CanCallIn is asked about the hurt fighter beside the pad, once a second", (self.asked or 0) >= 3 and (self.asked or 0) <= 5, self.asked)
	if not fighter then return check.done() end
	check.eq("it gets the aircraft", fighter.name, "ARMFIG")
	check.ok("which has under 3/4 of its health", fighter.health < fighter.maxHealth * 0.75, fighter.health)
	check.eq("while it says no, nothing lands", #Game.Units{ host = self }, 0)
	local x, z = fighter.x, fighter.z
	local hurt = fighter.health
	self.open = true
	check.ok("once it says yes the aircraft lands on the pad, with no order from the player", self:WaitUntil(function() return self.landed end, 10))
	check.ok("the one it said yes to, on the hardpoint for aircraft", self.landed == fighter and self.landedOn == "landpad", tostring(self.landed))
	check.eq("an aircraft on its way is not asked about again", self.yes, 1)
	check.ok("it is repaired and leaves by itself", self:WaitUntil(function() return self.left end, 20))
	check.ok("with 3/4 of its health or more", fighter.health >= fighter.maxHealth * 0.75, fighter.health)
	self:Sleep(4)
	local nx, nz = fighter.x, fighter.z
	local off = nx and math.sqrt((nx - x) ^ 2 + (nz - z) ^ 2)
	Game.Log(string.format("note the fighter came with %d of %d, landed at %.1f s, left at %.1f s with %s, and is %.0f from where it was at %.1f s",
		hurt, fighter.maxHealth, self.landedAt or -1, self.leftAt or -1, tostring(fighter.health), off or -1, Game.time))
	check.ok("and goes back to where it was", off and off < 48, off)
	check.done()
end

return script
