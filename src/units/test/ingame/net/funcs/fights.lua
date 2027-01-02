-- carrier: ARMTHOVR
-- part: GUN ARMSTUMP shooter.lua StandingFireOrder=2
-- part: CALM ARMSTUMP shooter.lua StandingFireOrder=2
-- beside: mine @GUN@ 60 80
-- beside: mine @CALM@ -60 80
-- beside: other STURDY 160 -96
-- seconds: 50
-- see firedP: yes -> hardpoint.fights
-- see firedQ: -
-- see done: yes
-- Two passengers that fire at will, with an enemy in reach. Aboard, the one whose hardpoint says that it
-- fights goes on firing and the other does not, on both machines.
local probe = Game.Include("scripts/znprobe.lua")
local script = Game.UnitScript{}
script.hardpoints = {
	turret1 = { holds = "passenger", takes = { "@GUN@" }, fights = true },
	turret2 = { holds = "passenger", takes = { "@CALM@" } },
}
probe.on(script, {})

function script:Became()
	self:Sleep(12)                          -- until the other machine has the two whole
	if not self.mine then return end
	self:Attach(Game.Units{ near = self, name = "@GUN@" }[1], "turret1")
	self:Attach(Game.Units{ near = self, name = "@CALM@" }[1], "turret2")
	self:Sleep(14)
	probe.done(self)
end
return script
