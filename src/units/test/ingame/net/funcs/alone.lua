-- carrier: ARMVP
-- whole: no
-- see create: false false
-- see done: yes
-- Create switches the copy alone on and armours it, as one does that asks for the progress of its own build: the
-- copy is always made as a frame. The owner's word follows though its own Create set neither.
local probe = Game.Include("scripts/znprobe.lua")
local script = Game.UnitScript{}
probe.on(script, { create = function(self) return self.on, self.armored end })

function script:Create()
	if not self.mine then
		self:SetOn(true)
		self:SetArmored(true)
	end
	self:Sleep(1)
	if not self.mine then return end
	probe.look(self, "create")
	probe.done(self)
end
return script
