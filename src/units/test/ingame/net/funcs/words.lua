-- refused: self:Send self:SetShared self:Become
-- whole: no
-- seconds: 40
-- part: NEXT ARMSTUMP next.lua
-- see heard: hello 1 2.50 true nil turret -> self:Send script:Message
-- see changed: level 3 -> self:SetShared script:SharedChanged
-- see reads: 3 -> player.shared
-- see menu: own true | copy nil -> self:SetMenu .menu
-- see queue: 0
-- see became: true 7 text -> self:Become script:Became
-- see done: yes
-- Words between machines: messages, shared values, and a unit that becomes another.
local probe = Game.Include("scripts/znprobe.lua")
local script = Game.UnitScript{}
local turret = Game.Pieces("turret")
local looks = {}

function script:Told(from, name, ...) probe.note(self, "heard", name, ...) end
function script:SharedChanged(name, value) if name == "level" .. self.id then probe.note(self, "changed", "level", value) end end
function looks.reads(self) return self.owner.shared["level" .. self.id] end
function looks.menu(self) return self.menu.rebuild end
function looks.queue(self) return #self.queue end
probe.on(script, looks, {
	["self:Send"] = function(self) return self:Send(self, "never") end,
	["self:SetShared"] = function(self) return self:SetShared("level" .. self.id, 9) end,
	["self:Become"] = function(self) return self:Become("@NEXT@") end })

function script:Create()
	self:Sleep(1)
	if not self.mine then return end
	self:Send(self, "look", "refused")
	self:Sleep(0.5)
	self:Send(self, "hello", 1, 2.5, true, nil, turret)
	self:SetShared("level" .. self.id, 3)
	probe.look(self, "reads")
	self:SetMenu("rebuild", true)
	probe.look(self, "menu")
	probe.look(self, "queue")
	self:Become("@NEXT@", 7, "text")
end
return script
