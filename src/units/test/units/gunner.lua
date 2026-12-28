-- A unit's weapons as a script meets them (host_test.c, Gunner).
local script = Game.UnitScript{ weapons = { { mark = "first" }, {}, {}, { mark = "fourth" } } }
local base, turret, barrel, flare1, flare2 = Game.Pieces("base", "turret", "barrel", "flare1", "flare2")

function script:Create()
	local w = self.weapons
	self.asked, self.chosen = 0, 0
	print("weapons", #w, w[1].index, w[1].name, w[2].name, w[3].name, w[4].name, w[1].mark, w[4].mark)
	local i = w[1].info
	print("info", i.name, i.title, i.range, i.reload, i.damage, i.turret, i.ballistic, w[1].info == Game.WeaponInfo("laser"),
		Game.WeaponInfo("nosuch") == nil, w[3].info == nil)
	print("target", w[1].target)
	print("point", w[2].target.x, w[2].target.y, w[2].target.z)
	print("none", w[4].target == nil)
	print("reload", w[1].reloadLeft, w[2].reloadLeft, w[4].reloadLeft, w[3].reloadLeft == nil)
	print("longest", self.longestReload)
	local e = Game.Units{ owner = "enemy", near = self }
	print("enemies", #e, e[1], e[2], e[3], #Game.Units{ owner = "enemy", near = self, within = 100 }, pcall(Game.Units, { owner = "enemy", near = self, within = -1 }))
	print("canhit", w[1]:CanHit(e[1]), w[1]:CanHit(e[2]))
	print("set", w[4]:SetTarget(e[2]), w[4]:SetTarget(e[1]))
	print("canhit point", w[1]:CanHit(40, 60), w[1]:CanHit(400, 60))
	print("set point", w[4]:SetTarget(40, 60.5), w[4]:SetTarget(400, 60))
	print("bad point", pcall(w[4].SetTarget, w[4], -1, 5))
	print("half point", pcall(w[4].SetTarget, w[4], 5, "here"))
	print("clear", w[4]:ClearTarget())
	print("stranger", pcall(w[1].CanHit, { index = 1 }, e[1]))
	print("list", pcall(w[1].CanHit, w, e[1]))
	print("number", pcall(w[1].CanHit, w[1], 5))
	print("written", pcall(function() w[1].target = e[1] end))
	print("rename", pcall(function() w[1].name = "x" end))
	w[2] = { mine = true }
end

function script:Aim(weapon, heading, pitch)
	print("aim", weapon.index, weapon.name, weapon.mark, weapon.mine, weapon.reloadLeft)
	return true
end

function script:Fire(weapon) print("fire", weapon.index) end
function script:FireFrom(weapon) return weapon.index == 4 and { flare2, barrel } or flare1 end
function script:AimFrom(weapon) return turret end

-- Each call answers another way, in this order.
function script:CanFire(weapon)
	self.asked = self.asked + 1
	print("canfire", self.asked, weapon.index, weapon.name)
	if self.asked == 1 then return true end
	if self.asked == 2 then return false end
	if self.asked == 3 then return end
	error("no answer")
end

function script:ChooseTarget(weapon, targets)
	self.chosen = self.chosen + 1
	print("choose", self.chosen, weapon.index, #targets, targets[1], targets[2], targets[3])
	if self.chosen == 1 then return targets[1] end
	if self.chosen == 2 then return targets[3] end
	if self.chosen == 3 then return nil end
	if self.chosen == 4 then return false end
	if self.chosen == 5 then return Game.Unit(9) end
	if self.chosen == 6 then return 12 end
	error("no choice")
end

function script:Loaded()
	local w = self.weapons
	print("loaded", #w, w[1].reloadLeft, w[1].name, w[4].mark, w[2].mine, w[2].index, w[2].reloadLeft)
end

function script:Activate()
	print("copy", self.weapons[4]:SetTarget(Game.Unit(9)))
	print("copy", self.weapons[4]:ClearTarget())
	print("empty", self.weapons[4].reloadLeft == math.huge)
end
