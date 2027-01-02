-- carrier: ARMFAV
-- room: room
-- reach: 300
-- whole: no
-- set: MaxVelocity=0.6
-- remake drives: @SELF@
-- seconds: 30
-- see switches: true true
-- see drives: true
-- see done: yes
-- The other machine's engine makes its copy again while the unit drives. Create switched the unit on and
-- armoured it, and the owner said so once, to the first copy: the new one sets both itself. What is held
-- is the last time the copy writes, half a second after it is made.
local probe = Game.Include("scripts/znprobe.lua")
local script = Game.UnitScript{}
probe.on(script, { drives = function(self) return self.on end })

function script:Create()
	self:SetOn(true)
	self:SetArmored(true)
	self:Sleep(0.5)
	probe.note(self, "switches", self.on, self.armored)
	if not self.mine then return end
	self:Sleep(1)
	local x, z = self.x, self.z
	self:GoTo(x + 250, z)
	self:Sleep(1)
	self:Send(self, "look", "drives")
	for turn = 1, 40 do                     -- the list of units that moved has it at each new path, long before its turn in the stream
		self:GoTo(x + 125 + (turn % 2) * 125, z + (turn % 4 < 2 and 60 or -60))
		self:Sleep(0.25)
	end
	probe.done(self)
end
return script
