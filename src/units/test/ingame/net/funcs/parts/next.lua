-- What net/funcs/words.lua becomes.
local probe = Game.Include("scripts/znprobe.lua")
local script = Game.UnitScript{}
probe.on(script, {})
function script:Became(old, ...)
	probe.note(self, "became", old.id ~= self.id, ...)
	self:Sleep(1)
	if self.mine then probe.done(self) end
end
return script
