-- carrier: ARMASP
-- stimulus: pad
-- then: land
-- last: leave
-- seconds: 28
-- expect: ^note 
-- A repair pad: a hardpoint that holds aircraft, where the game sets one down.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
local nano1 = Game.Pieces("nano1")
script.hardpoints = { landpad = { holds = "aircraft" } }

function script:Create()
			check.eq("nothing has landed at first", #Game.Units{ host = self }, 0)
			self:WaitUntil(function() return self.landings end, 19)
			self:Sleep(1)
			local carried = Game.Units{ host = self }
			check.eq("the aircraft that landed is carried", #carried, 1)
			Game.Log("note the pad sprayed " .. tostring(self.sprays) .. " times; on it: " .. tostring(carried[1]))
			check.ok("and the game asks NanoFrom to repair it", (self.sprays or 0) > 0, self.sprays)
			check.eq("UnitArrived was called for it, once", self.landings, 1)
			local let, why = self:Detach(carried[1])
			check.ok("the pad cannot put it down itself: there is no free ground under it", not let and tostring(why):find("not free"), why)
			-- the last act sends the aircraft away, 20 seconds into the game
			check.ok("sent away, it is gone from the pad, and UnitLeft says so", self:WaitUntil(function() return self.left end, 12))
			check.eq("with the hardpoint it was on", self.leftFrom, "landpad")
			check.eq("and nothing is carried any more", #Game.Units{ host = self }, 0)
			check.done()
end

function script:UnitArrived(aircraft, hardpoint)
	self.landings = (self.landings or 0) + 1
	check.eq("UnitArrived: the aircraft is the fighter sent to the pad", aircraft.name, "ARMFIG")
	check.ok("on the hardpoint for aircraft", hardpoint == "landpad" and aircraft.hardpoint == "landpad", tostring(hardpoint))
	check.eq("it is carried as an aircraft", aircraft.role, "aircraft")
	check.eq("and is the one Game.Units lists", Game.Units{ host = self }[1], aircraft)
	Game.Log("note landed " .. tostring(aircraft) .. " on " .. tostring(hardpoint) .. " at " .. string.format("%.1f", Game.time))
end

function script:UnitLeft(aircraft, hardpoint)
	self.left, self.leftFrom = aircraft, hardpoint
	Game.Log("note took off " .. tostring(aircraft) .. " from " .. tostring(hardpoint) .. " at " .. string.format("%.1f", Game.time))
end

function script:NanoFrom()
	self.sprays = (self.sprays or 0) + 1
	return nano1
end
