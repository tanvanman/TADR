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
local check = TA.Include("scripts/zchecklib.lua")
local script = TA.UnitScript{}
local middle, link = TA.Pieces("base2", "link")
local WHOLE = TA.UnitInfo("CORFAV").buildTime
local OWN = 2 / WHOLE                       -- of a scout, a tick: WorkerTime 60 is 2 a tick
local HELP = 3 / WHOLE                      -- and what the construction vehicle adds: its WorkerTime of 100 is 3 a tick, in whole points
local BOTH = OWN + HELP

-- how much of each build is done in a tick, over `seconds`
local function rate(seconds, a, b)
	local from, other = a:Progress(), b and b:Progress()
	TA.Sleep(seconds)
	return (a:Progress() - from) / (seconds * 30), b and (b:Progress() - other) / (seconds * 30)
end

-- waits until the build goes faster than the unit alone builds it: the helper has come
local function helped(job, seconds)
	for _ = 1, seconds * 2 do
		if rate(0.5, job) > OWN * 1.5 then return true end
	end
	return false
end

function script:Create()
	TA.Sleep(1)
	local held = self:Build("CORFAV", link)
	local scout = self:Build("CORFAV", middle)
	check.ok("two builds begin", held ~= nil and scout ~= nil)
	if not held or not scout then return check.done() end
	held:Pause()
	TA.Sleep(0.2)
	local kept = held:Progress()
	check.ok("the guard comes to help", helped(scout, 9))
	check.near("with it the build has the unit's speed and the guard's", rate(1.5, scout), BOTH, 0.05 * BOTH)
	check.eq("the guard took the build that goes on, not the one the script paused", held:Progress(), kept)
	scout:Pause()
	held:Pause(false)
	TA.Sleep(0.3)
	local alone, other = rate(1.5, scout, held)
	held:Pause()                                -- for good: 1.8 s of the unit's own work is all it gets
	check.near("a builder at work goes on by itself while the script pauses the unit's own work", alone, HELP, 0.05 * HELP)
	check.near("the other build goes on at the unit's own speed meanwhile", other, OWN, 0.05 * OWN)
	scout:Pause(false)
	for _ = 1, 270 do
		if scout:Progress() == 1 then break end
		TA.Sleep(1 / 30)
	end
	check.eq("the helped build is finished", scout:Progress(), 1)
	TA.Sleep(0.2)
	local second, why = self:Build("CORFAV", middle)    -- where the first was: the guard has no way to go
	check.ok("the unit begins another", second ~= nil, why)
	if not second then return check.done() end
	check.ok("and the guard goes over to it", helped(second, 8))
	check.near("which has both speeds in its turn", rate(1.5, second), BOTH, 0.05 * BOTH)
	check.near("the paused build was left alone all the while", held:Progress(), kept + 1.8 * 30 * OWN, OWN / 2)
	check.done()
end

return script
