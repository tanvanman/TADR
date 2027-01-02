-- carrier: ARMVP
-- whole: no
-- see create: true true -> self:SetOn self:SetArmored .on .armored
-- see off: false false
-- see on: true true
-- see number: true true -> self:Set self:Get
-- see alone: own true true true true | copy false false false false
-- see each: true true true true -> self:SetBusy self:SetBuildStance self:SetYardOpen self:SetBuggerOff .busy .buildStance .yardOpen .buggerOff
-- see kept: true true
-- see done: yes
-- The settings. Whether a unit is on and armoured goes from its owner's machine to the others, also
-- from Create, where the one is set on both and the other on the owner's alone; the other four each machine sets for itself.
local probe = Game.Include("scripts/znprobe.lua")
local script = Game.UnitScript{}
local looks, orders = {}, {}

local function two(self) return self.on, self.armored end
looks.create, looks.off, looks.on, looks.kept = two, two, two, two
function looks.number(self) return self:Get(1) ~= 0, self:Get(20) ~= 0 end
local function four(self) return self.busy, self.buildStance, self.yardOpen, self.buggerOff end
looks.alone, looks.each = four, four

local function set(self, yes) self:SetBusy(yes) self:SetBuildStance(yes) self:SetYardOpen(yes) self:SetBuggerOff(yes) end
function orders.each(self) set(self, true) end
function orders.copy(self) if not self.mine then self:SetOn(false) self:SetArmored(false) self:Set(1, 0) end end       -- does nothing
probe.on(script, looks, {}, orders)

function script:Create()
	self:SetOn(true)
	if self.mine then self:SetArmored(true) end
	self:Sleep(1)
	if not self.mine then return end
	probe.look(self, "create")
	self:SetOn(false)
	self:SetArmored(false)
	probe.look(self, "off")
	self:SetOn(true)
	self:SetArmored(true)
	probe.look(self, "on")
	self:SetOn(false)
	self:SetArmored(false)
	self:Sleep(0.5)
	self:Set(1, 1)
	self:Set(20, 1)
	probe.look(self, "number")
	set(self, true)
	probe.look(self, "alone")
	set(self, false)
	probe.both(self, "each")
	probe.look(self, "each")
	probe.both(self, "copy")
	probe.look(self, "kept")
	probe.done(self)
end
return script
