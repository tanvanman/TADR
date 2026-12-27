-- One host of the matrix of what a shot at an extension hurts (abtest.py makes a check of this file
-- for each host and weapon of its MATRIX; @WHAT@ is the weapon, @AIR@ whether the host is in the
-- air). An enemy (matrix/foe.lua) shoots at whatever turret the host has. The host puts one on
-- eight times: targetable or not, its health bar shown or not, each set in script.hardpoints and
-- then with self:SetExtension, half of those calls made before the turret is there.
local check = TA.Include("scripts/zchecklib.lua")
local script = TA.UnitScript{}
local WHAT, AIR = "@WHAT@", @AIR@
local GUN, PLAIN = "@GUN@", "@PLAIN@"

local by = {}                                   -- targetable, healthBar --> the hardpoint whose table says so
do
	local pieces = { @PIECES@ }
	script.hardpoints = { [PLAIN] = GUN }
	for i, said in ipairs{ { true, true }, { true, false }, { false, true }, { false, false } } do
		by[i] = { piece = pieces[i], targetable = said[1], healthBar = said[2] }
		script.hardpoints[pieces[i]] = { GUN, targetable = said[1], healthBar = said[2] }
	end
end

function script:HitByWeapon() self.hits = (self.hits or 0) + 1 end
function script:Message(name)
	if name == "hit" then self.gunHits = (self.gunHits or 0) + 1 end
	if name == "shot" then self.gunShots = (self.gunShots or 0) + 1 end
end

-- A paralyser takes no health, and no script is told of it. What shows it: a paralysed turret
-- falls silent, and a paralysed host is refused another type for that reason before any other.
local function paralysed(self) return select(2, self:Become("ARMPW")) == "the unit is paralysed" end
local function stunned(self, name, targetable)
	local shoots = TA.WaitUntil(function() return (self.gunShots or 0) > 0 end, 5)
	if not check.ok(name .. "the turret shoots at first", shoots) and not shoots then return end
	local last, quiet, host = self.gunShots, 0, false
	for _ = 1, 40 do
		TA.Sleep(0.5)
		quiet, last = self.gunShots == last and quiet + 1 or 0, self.gunShots
		host = host or paralysed(self)
		if quiet >= 8 then break end
	end
	check.ok(name .. "and falls silent", quiet >= 8, last .. " shots")      -- an extension is as silent as its host
	check.eq(name .. "the host is paralysed", host, not targetable)
end

local function try(self, at, targetable, bar, called)
	local name = ("%s, bar %s, set by %s: "):format(targetable and "targetable" or "a part of its host", bar and "on" or "off", called or "the table")
	local set = { targetable = targetable, healthBar = bar }
	if called == "a call before" then check.eq(name .. "SetExtension", self:SetExtension(at, set), true) end
	local job, why
	TA.WaitUntil(function() job, why = self:BuildExtension(GUN, at) return job end, 30)
	if not job then return check.ok(name .. "the turret is begun", false, why) end
	if called == "a call after" then check.eq(name .. "SetExtension", self:SetExtension(at, set), true) end
	TA.WaitUntil(function() local e = self:Extension(at) return not e or e.role == "extension" end, 60)     -- a paralysed host's build waits
	local gun = self:Extension(at)
	if not gun or gun.role ~= "extension" then return check.ok(name .. "the turret is finished", false) end
	local function off()
		check.eq(name .. "RemoveExtension", self:RemoveExtension(at), true)
		TA.WaitUntil(function() return not self:Extension(at) end, 5)
		TA.Sleep(2.5)                           -- what is still on its way
	end
	if WHAT == "paralyser" then
		self.gunShots = 0
		stunned(self, name, targetable)
		return off()
	end
	local me = TA.Unit(self.id)
	local full, hull, hits, gunHits = gun.maxHealth, me.health, self.hits or 0, self.gunHits or 0
	local function left() return gun.health or 0 end
	-- until something is hit, and a moment more for what the same shot does to the other
	local came = TA.WaitUntil(function() return left() < full or me.health < hull or (self.hits or 0) > hits or (self.gunHits or 0) > gunHits end, 25)
	TA.Sleep(0.3)
	local gunHurt = left() < full or (self.gunHits or 0) > gunHits
	local hullHurt = me.health < hull or (self.hits or 0) > hits
	local said = ("turret %d of %d, %d hits; host %d of %d, %d hits"):format(left(), full, (self.gunHits or 0) - gunHits, me.health, hull, (self.hits or 0) - hits)
	check.ok(name .. "a shot comes", came, said)
	if came then
		check.ok(name .. (targetable and "the turret is hurt" or "the turret is not hurt"), gunHurt == targetable, said)
		-- a shell or a missile that hits the turret has a blast, which may reach the host too
		if WHAT == "beside" or not targetable then
			check.ok(name .. "the host is hurt", hullHurt, said)
		elseif WHAT == "laser" then
			check.ok(name .. "the host is not", not hullHurt, said)
		end
	end
	off()
end

function script:Create()
	TA.Sleep(1)
	if AIR then
		self:TakeOff()
		check.ok("the host is in the air", TA.WaitUntil(function() return self:Layer() == "air" end, 15), self:Layer())
		TA.Sleep(3)
	end
	-- the targetable ones first: a paralysed host builds nothing
	for i = 1, 2 do try(self, by[i].piece, by[i].targetable, by[i].healthBar) end
	try(self, PLAIN, true, true, "a call before")
	try(self, PLAIN, true, false, "a call after")
	for i = 3, 4 do try(self, by[i].piece, by[i].targetable, by[i].healthBar) end
	try(self, PLAIN, false, true, "a call after")
	try(self, PLAIN, false, false, "a call before")
	check.done()
end
