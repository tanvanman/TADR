-- What net/funcs/build.lua and target.lua mount: it says when it is mounted, and where.
local probe = Game.Include("scripts/znprobe.lua")
local script = Game.UnitScript{}
function script:Mounted(host, hardpoint) probe.note(self, "mounted", host == self.host, hardpoint) end
function script:Message(from, name, shown) if name == "bar" then self:SetHealthBar(shown) end end
return script
