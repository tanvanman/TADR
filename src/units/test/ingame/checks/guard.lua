-- carrier: ARMTHOVR
-- stimulus: guard
-- set: Builder=1 WorkerTime=60
-- builds: CORFAV
-- seconds: 24
-- A builder that guards a unit which builds on its pieces helps with one of its builds, as it
-- would help a plant: a construction vehicle stands just below the unit, told to guard it,
-- before the unit builds anything. The unit is a hovercraft, with the first build at its
-- middle: the game sends a helper to a point due south of the frame, and into a plant's yard a
-- vehicle takes up to 14 s.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
script.hardpoints = { base2 = { holds = "build" }, link = { holds = "build" } }
local middle, link = Game.Pieces("base2", "link")
local WHOLE = Game.UnitInfo("CORFAV").buildTime
local OWN = 2 / WHOLE                       -- of a scout, a tick: WorkerTime 60 is 2 a tick
local HELP = 3 / WHOLE                      -- and what the construction vehicle adds: its WorkerTime of 100 is 3 a tick, in whole points
local BOTH = OWN + HELP

-- how much of each build is done in a tick, over `seconds`
local function rate(self, seconds, a, b)
	local from, other = a.progress, b and b.progress
	self:Sleep(seconds)
	return (a.progress - from) / (seconds * 30), b and (b.progress - other) / (seconds * 30)
end

-- waits until the build goes faster than the unit alone builds it: the helper has come
local function helped(self, frame, seconds)
	for _ = 1, seconds * 2 do
		if rate(self, 0.5, frame) > OWN * 1.5 then return true end
	end
	return false
end

function script:Create()
	self:Sleep(1)
	local held = self:Build("CORFAV", link)
	local scout = self:Build("CORFAV", middle)
	check.ok("two builds begin", held and scout)
	if not held or not scout then return check.done() end
	held:SetBuildSpeed(0)
	self:Sleep(0.2)
	local kept = held.progress
	check.ok("the guard comes to help", helped(self, scout, 9))
	check.near("with it the build has the unit's speed and the guard's", rate(self, 1.5, scout), BOTH, 0.05 * BOTH)
	check.eq("the guard took the build that goes on, not the one the script paused", held.progress, kept)
	scout:SetBuildSpeed(0)
	held:SetBuildSpeed(1)
	self:Sleep(0.3)
	local alone, other = rate(self, 1.5, scout, held)
	held:SetBuildSpeed(0)                                -- for good: 1.8 s of the unit's own work is all it gets
	check.near("a builder at work goes on by itself while the script pauses the unit's own work", alone, HELP, 0.05 * HELP)
	check.near("the other build goes on at the unit's own speed meanwhile", other, OWN, 0.05 * OWN)
	scout:SetBuildSpeed(1)
	for _ = 1, 270 do
		if scout.progress == 1 then break end
		self:Sleep(1 / 30)
	end
	check.eq("the helped build is finished", scout.progress, 1)
	self:Sleep(0.2)
	local second, why = self:Build("CORFAV", middle)    -- where the first was: the guard has no way to go
	check.ok("the unit begins another", second, why)
	if not second then return check.done() end
	check.ok("and the guard goes over to it", helped(self, second, 8))
	check.near("which has both speeds in its turn", rate(self, 1.5, second), BOTH, 0.05 * BOTH)
	check.near("the paused build was left alone all the while", held.progress, kept + 1.8 * 30 * OWN, OWN / 2)
	check.done()
end

return script
