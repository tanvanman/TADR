-- seconds: 8
-- expect: attempt to perform arithmetic on
-- expect: ran too long without waiting
-- expect: boom
-- A script's mistakes: each ends its own thread, is logged, and leaves the unit and the game running.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
local base, flare, turret, barrel = Game.Pieces("base", "flare", "turret", "barrel")

function script:Create()
	local alive = self:Start(function(unit)
		while true do
			unit.beats = (unit.beats or 0) + 1
			self:Sleep(0.1)
		end
	end)

	local broken = self:Start(function(unit)
		local nothing
		unit.before = true
		unit.after = nothing + 1
	end)
	self:Sleep(0.1)
	check.ok("an error ends its thread where it happens", self.before and self.after == nil and not self:IsRunning(broken))

	local thrown = self:Start(function() error("boom") end)
	self:Sleep(0.1)
	check.ok("so does error()", not self:IsRunning(thrown))

	local caught, why = pcall(function() error("kept") end)
	check.ok("pcall catches a script's own error", not caught and tostring(why):find("kept", 1, true))
	caught = pcall(function() self:Sleep(0.1) end)
	check.ok("and a wait works inside pcall", caught)

	local endless = self:Start(function(unit)
		unit.loops = 0
		while true do unit.loops = unit.loops + 1 end
	end)
	self:Sleep(0.1)
	check.ok("a loop that never waits is stopped", not self:IsRunning(endless) and self.loops > 1000, self.loops)

	local stubborn = self:Start(function(unit)
		while true do
			pcall(function() while true do unit.spins = (unit.spins or 0) + 1 end end)
		end
	end)
	self:Sleep(0.2)
	local spins = self.spins
	self:Sleep(0.2)
	check.ok("pcall does not save one that goes on", not self:IsRunning(stubborn) and self.spins == spins, self.spins)

	local beats = self.beats
	self:Sleep(0.5)
	check.ok("the unit's other threads ran through all of it", self:IsRunning(alive) and self.beats >= beats + 4, self.beats - beats)
	check.fails("Game.UnitScript is for the file's load", "while the file loads", Game.UnitScript, {})
	check.fails("Game.Include too", "while the file loads", Game.Include, "scripts/zchecklib.lua")
	check.done()
end
