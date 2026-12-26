-- carrier: ARMASP
-- stimulus: pad
-- then: land
-- last: leave
-- seconds: 28
-- expect: ^note 
-- A repair pad: the game asks where an aircraft may set down, and puts it there.
local check = TA.Include("scripts/zchecklib.lua")
local script = TA.UnitScript{}
local base, landpad, nano1 = TA.Pieces("base", "landpad", "nano1")

function script:LandingPads()
	self.asked = (self.asked or 0) + 1
	if self.asked == 1 then
		check.eq("nothing has landed when the game first asks", #self:Carried(), 0)
		self:Start(function(self)
			TA.Sleep(4)
			local carried = self:Carried()
			check.eq("the aircraft that landed is carried", #carried, 1)
			TA.Log("note the pad was asked " .. self.asked .. " times, and sprayed " .. tostring(self.sprays) .. " times; on it: " .. tostring(carried[1]))
			check.ok("and the game asks NanoFrom to repair it", (self.sprays or 0) > 0, self.sprays)
			check.eq("Landed was called for it, once", self.landings, 1)
			local let, why = self:Detach(carried[1])
			check.ok("the pad cannot put it down itself: there is no free ground under it", not let and tostring(why):find("not free"), why)
			-- the last act sends the aircraft away, 20 seconds into the game
			check.ok("sent away, it is gone from the pad, and TookOff says so", TA.WaitUntil(function() return self.left end, 12))
			check.eq("with the piece it was on", self.leftFrom, landpad)
			check.eq("and nothing is carried any more", #self:Carried(), 0)
			check.done()
		end)
	end
	return { landpad }
end

function script:Landed(aircraft, piece)
	self.landings = (self.landings or 0) + 1
	check.eq("Landed: the aircraft is the fighter sent to the pad", aircraft.name, "ARMFIG")
	check.ok("on the piece LandingPads gave", piece == landpad and aircraft.piece == landpad, tostring(piece))
	check.eq("it is carried as an aircraft", aircraft.role, "aircraft")
	check.eq("and is the one self:Carried lists", self:Carried()[1], aircraft)
	TA.Log("note landed " .. tostring(aircraft) .. " on " .. tostring(piece) .. " at " .. string.format("%.1f", TA.GameTime()))
end

function script:TookOff(aircraft, piece)
	self.left, self.leftFrom = aircraft, piece
	TA.Log("note took off " .. tostring(aircraft) .. " from " .. tostring(piece) .. " at " .. string.format("%.1f", TA.GameTime()))
end

function script:NanoFrom()
	self.sprays = (self.sprays or 0) + 1
	return nano1
end
