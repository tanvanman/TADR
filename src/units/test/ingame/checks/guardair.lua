-- carrier: ARMTHOVR
-- stimulus: airguard
-- set: Builder=1 WorkerTime=60
-- builds: CORFAV
-- seconds: 14
-- A construction aircraft that guards a unit which builds on its pieces helps with its build, as
-- checks/guard.lua's vehicle does: the guard of the air has code of its own in the engine.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
script.hardpoints = { base2 = { holds = "build" }, link = { holds = "build" } }
local middle = Game.Pieces("base2")
local WHOLE = Game.UnitInfo("CORFAV").buildTime
local OWN = 2 / WHOLE                       -- of a scout, a tick: WorkerTime 60 is 2 a tick
local HELP = 1 / WHOLE                      -- and the aircraft's: its WorkerTime of 50 is 1 a tick, in whole points

local function rate(self, frame, seconds)
	local from = frame.progress
	self:Sleep(seconds)
	return (frame.progress - from) / (seconds * 30)
end

function script:Create()
	self:Sleep(1)
	local scout = self:Build("CORFAV", middle)
	check.ok("a build begins", scout)
	if not scout then return check.done() end
	local came = false
	for _ = 1, 18 do
		if rate(self, scout, 0.5) > OWN * 1.25 then came = true break end
	end
	check.ok("the aircraft comes to help", came)
	check.near("with it the build has the unit's speed and the aircraft's", rate(self, scout, 1.5), OWN + HELP, 0.05 * (OWN + HELP))
	scout:SetBuildSpeed(0)
	self:Sleep(0.3)
	check.near("and the aircraft's alone while the script pauses the unit's own work", rate(self, scout, 1.5), HELP, 0.05 * HELP)
	check.done()
end

return script
