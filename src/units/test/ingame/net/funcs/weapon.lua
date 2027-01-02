-- carrier: ARMLLT
-- set: StandingFireOrder=2
-- whole: no
-- reach: 300
-- beside: other STURDY 160 -96
-- beside: other STURDY 160 16
-- seconds: 30
-- refused: weapon:SetTarget weapon:ClearTarget
-- see aimed: 1 true -> script:Aim weapon.index
-- see fired: 1 -> script:Fire
-- see from: yes -> script:FireFrom
-- see aimfrom: yes -> script:AimFrom
-- see chose: own yes | copy - -> script:ChooseTarget
-- see may: own yes | copy - -> script:CanFire
-- see facts: same -> weapon.name weapon.info
-- see canhit: true false -> weapon:CanHit
-- see first: own true | copy nil -> weapon.target
-- see second: own true | copy nil
-- see turned: same 3 -> weapon:SetTarget
-- see swung: true
-- see reload: own true | copy false -> weapon.reloadLeft
-- see cleared: own true true | copy true false
-- see silent: true -> weapon:ClearTarget
-- see done: yes
-- A weapon steered by its script: the copy on the other machine aims where the unit does.
local probe = Game.Include("scripts/znprobe.lua")
local script = Game.UnitScript{}
local base, flare, turret, sleeve, barrel = Game.Pieces("base", "flare", "turret", "sleeve", "barrel")
local looks = {}

local function once(self, key, ...) if not self["_" .. key] then self["_" .. key] = true probe.note(self, key, ...) end end
function script:Aim(weapon, heading, pitch)
	self:Restart(weapon)
	once(self, "aimed", weapon.index, type(heading) == "number")
	self:Turn(turret, "y", heading, 300)
	self:WaitTurn(turret, "y")
	return true
end
function script:Fire(weapon) self.shots = (self.shots or 0) + 1 once(self, "fired", weapon.index) end
function script:FireFrom() once(self, "from") return flare end
function script:AimFrom() once(self, "aimfrom") return turret end
function script:TargetLost() self.lost = true end
function script:ChooseTarget(weapon, targets) once(self, "chose") if self.quiet then return nil end return targets[1] end
function script:CanFire(weapon) once(self, "may") return true end

function looks.facts(self) local w = self.weapons[1] return w.name, w.info.range, w.info.reload end
function looks.canhit(self, one) local w = self.weapons[1] return w:CanHit(self.x + 100, self.z), w:CanHit(self.x + 2000, self.z) end
function looks.first(self, unit)
	self.at = self:PieceAngle(turret, "y")
	local target = self.weapons[1].target
	return target and target == unit
end
looks.second = function(self, unit) local target = self.weapons[1].target return target and target == unit end
function looks.swung(self) return math.abs(self:PieceAngle(turret, "y") - self.at) > 15 end
function looks.silent(self) local was = self.shots self:Sleep(2) return self.shots == was end
function looks.turned(self) return self:PieceAngle(turret, "y") end
function looks.reload(self)
	local most = 0
	for _ = 1, 60 do most = math.max(most, self.weapons[1].reloadLeft) self:Sleep(0.03) end
	return most > 0.1
end
function looks.cleared(self) return self.weapons[1].target == nil, self.lost == true end
probe.on(script, looks, {
	["weapon:SetTarget"] = function(self, unit) return self.weapons[1]:SetTarget(unit) end,
	["weapon:ClearTarget"] = function(self) return self.weapons[1]:ClearTarget() end })

function script:Create()
	self:Sleep(2)
	if not self.mine then return end
	local foes = Game.Units{ owner = "enemy", near = self, within = 250 }
	local w = self.weapons[1]
	probe.look(self, "facts")
	probe.look(self, "canhit")
	w:SetTarget(foes[1])
	self:Sleep(2)
	self:Send(self, "look", "refused", foes[2])
	probe.look(self, "first", foes[1])
	w:SetTarget(foes[2])
	self:Sleep(2)
	probe.look(self, "second", foes[2])
	probe.look(self, "swung")
	probe.look(self, "turned")
	self:Send(self, "look", "reload")
	self:Sleep(2.5)
	self.quiet = true
	w:ClearTarget()
	self:Sleep(1)
	probe.look(self, "cleared")
	probe.look(self, "silent")
	self:Sleep(2)
	probe.done(self)
end
return script
