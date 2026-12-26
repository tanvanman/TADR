-- carrier: ARMASP
-- stimulus: pad
-- seconds: 24
-- expect: ^note 
-- script:CallIn: a pad calls in a damaged aircraft of its player that has nothing to do. While it
-- says no, the aircraft stays where it is, as beside a COB script's pad (the case `pad` of cases.py).
local check = TA.Include("scripts/zchecklib.lua")
local script = TA.UnitScript{}
local landpad, nano1 = TA.Pieces("landpad", "nano1")

function script:LandingPads() return { landpad } end
function script:NanoFrom() return nano1 end

-- The fighter the test put beside the pad. Other tests' aircraft are in reach too: they get a no.
function script:CallIn(aircraft)
	local x, _, z = self:Position()
	local ax, _, az = aircraft:Position()
	if not ax or TA.Distance(ax - x, az - z) > 160 then return false end
	self.fighter = self.fighter or aircraft
	if aircraft ~= self.fighter then return false end
	self.asked = (self.asked or 0) + 1
	if self.open then self.yes = (self.yes or 0) + 1 end
	return self.open
end

function script:Landed(aircraft, piece) self.landed, self.landedOn, self.open, self.landedAt = aircraft, piece, false, TA.GameTime() end
function script:TookOff(aircraft) self.left, self.leftAt = aircraft, TA.GameTime() end

function script:Create()
	TA.Sleep(4)
	local fighter = self.fighter
	check.ok("CallIn is asked about the hurt fighter beside the pad, once a second", (self.asked or 0) >= 3 and (self.asked or 0) <= 5, self.asked)
	if not fighter then return check.done() end
	check.eq("it gets the aircraft", fighter.name, "ARMFIG")
	check.ok("which has under 3/4 of its health", fighter.health < fighter.maxHealth * 0.75, fighter.health)
	check.eq("while it says no, nothing lands", #self:Carried(), 0)
	local x, _, z = fighter:Position()
	local hurt = fighter.health
	self.open = true
	check.ok("once it says yes the aircraft lands on the pad, with no order from the player", TA.WaitUntil(function() return self.landed end, 10))
	check.ok("the one it said yes to, on the piece LandingPads gave", self.landed == fighter and self.landedOn == landpad, tostring(self.landed))
	check.eq("an aircraft on its way is not asked about again", self.yes, 1)
	check.ok("it is repaired and leaves by itself", TA.WaitUntil(function() return self.left end, 20))
	check.ok("with 3/4 of its health or more", fighter.health >= fighter.maxHealth * 0.75, fighter.health)
	TA.Sleep(4)
	local nx, _, nz = fighter:Position()
	local off = nx and TA.Distance(nx - x, nz - z)
	TA.Log(string.format("note the fighter came with %d of %d, landed at %.1f s, left at %.1f s with %s, and is %.0f from where it was at %.1f s",
		hurt, fighter.maxHealth, self.landedAt or -1, self.leftAt or -1, tostring(fighter.health), off or -1, TA.GameTime()))
	check.ok("and goes back to where it was", off and off < 48, off)
	check.done()
end

return script
