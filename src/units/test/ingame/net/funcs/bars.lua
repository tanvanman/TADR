-- carrier: ARMTHOVR
-- set: Builder=1 WorkerTime=30000
-- builds: @GUN@
-- part: GUN ARMSTUMP gun.lua
-- seconds: 90
-- bar shown: on @GUN@
-- bar hidden: off @GUN@ -> unit:SetHealthBar
-- bar again: on @GUN@
-- bar own: off @GUN@ -> self:SetHealthBar
-- see done: yes
-- The health bar of a turret, as the other machine draws it.
local probe = Game.Include("scripts/znprobe.lua")
local script = Game.UnitScript{}
script.hardpoints = { turret1 = { holds = "extension", takes = { "@GUN@" } } }
local looks = {}
function looks.shown() return true end
looks.hidden, looks.again, looks.own = looks.shown, looks.shown, looks.shown
probe.on(script, looks)

-- the harness looks at the screen once the line is written: 10 seconds of play are one of its
local function shot(self, key) probe.look(self, key) self:Sleep(14) end

function script:UnitFinished(unit) self.gun = unit end
function script:Became()
	self:Sleep(1)
	if not self.mine then return end
	self:Build("@GUN@", "turret1")
	self:WaitUntil(function() return self.gun end, 10)
	self:Sleep(12)                          -- until the other machine has its health
	shot(self, "shown")
	self.gun:SetHealthBar(false)
	shot(self, "hidden")
	self.gun:SetHealthBar(true)
	shot(self, "again")
	self:Send(self.gun, "bar", false)       -- its own script does it, on each machine
	shot(self, "own")
	probe.done(self)
end
return script
