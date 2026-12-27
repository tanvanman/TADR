-- carrier: ARMTHOVR
-- stimulus: foes
-- fire: at_will
-- reach: 300
-- set: Builder=1 WorkerTime=3000
-- menus: ARMVP
-- buttons: ARMSTUMP=@GUN@
-- builds: @GUN@ @EMG@ ARMFAV
-- part: GUN ARMSTUMP gun.lua
-- part: EMG ARMFLASH -
-- then: queue @GUN@
-- seconds: 17
-- A hull with three hardpoints and two kinds of turret: one on a Lua script, one on its stock
-- .cob. The hull has no weapon, so every shot at the three enemy buildings is a turret's.
local check = TA.Include("scripts/zchecklib.lua")
local script = TA.UnitScript{}
local turret1, turret2, link, base2 = TA.Pieces("turret1", "turret2", "link", "base2")
local GUN, EMG = "@GUN@", "@EMG@"
script.hardpoints = { turret1 = { GUN, EMG }, turret2 = GUN, [link] = { EMG } }

local built, lost, started, done, stopped, heard, asked = {}, {}, {}, {}, {}, {}, {}
local function tick() return math.floor(TA.GameTime() * 30 + 0.5) end
local function count(t) local n = 0 for _ in pairs(t) do n = n + 1 end return n end
local function foes(self)                       -- the three buildings' health, added up
	local sum = 0
	for _, foe in ipairs(self:Enemies(250)) do sum = sum + (foe.health or 0) end
	return sum
end
local function off(self, unit, piece)           -- map pixels between a unit and a piece of this one
	local x, _, z = unit:Position()
	local px, _, pz = self:PiecePosition(piece)
	return x and math.sqrt((x - px) ^ 2 + (z - pz) ^ 2) or 999
end

function script:ExtensionBuilt(hardpoint, unit) built[#built + 1] = { hardpoint = hardpoint, unit = unit, at = tick() } end
function script:ExtensionLost(hardpoint, name) lost[#lost + 1] = { hardpoint = hardpoint, name = name, at = tick() } end
function script:BuildStarted(job) started[#started + 1] = job end
function script:BuildDone(job) done[#done + 1] = job end
function script:BuildStopped(job) stopped[#stopped + 1] = job end
function script:Message(name, from, ...) heard[#heard + 1] = { name = name, from = from, ... } end
local function last(name)
	for i = #heard, 1, -1 do if heard[i].name == name then return heard[i] end end
end
local function heardCount(name)
	local n = 0
	for _, m in ipairs(heard) do if m.name == name then n = n + 1 end end
	return n
end

-- The player's turret: no hardpoint the first time, so that it is seen waiting; then the third.
function script:ChooseHardpoint(name)
	asked[#asked + 1] = { name = name, at = tick() }
	if #asked >= 2 then return "turret2" end
end

function script:Create()
	local made = TA.GameTime()
	TA.Sleep(0.5)
	check.eq("no hardpoint has an extension at first", count(self:Extensions()), 0)
	check.eq("and Extension gives nothing for an empty one", self:Extension("turret1"), nil)
	check.fails("a hardpoint the script did not name is an error", "names no such hardpoint", self.BuildExtension, self, GUN, "base2")
	check.fails("so is a piece that is none", "names no such hardpoint", self.Extension, self, base2)
	local none, why = self:BuildExtension(EMG, "turret2")
	check.ok("a hardpoint refuses a type it does not take", none == nil and why == "the hardpoint turret2 takes no " .. EMG, why)
	none, why = self:BuildExtension("ARMFAV", "turret1")
	check.ok("also one the unit could build elsewhere", none == nil and why == "the hardpoint turret1 takes no ARMFAV", why)

	local hp = self:Health()
	local gunJob, why1 = self:BuildExtension(GUN, "turret1")
	local emgJob, why2 = self:BuildExtension(EMG, link)
	check.ok("BuildExtension starts a turret on a hardpoint, by its name", gunJob ~= nil, why1)
	check.ok("and by its piece", emgJob ~= nil, why2)
	if not (gunJob and emgJob) then return check.done() end
	check.eq("the job names its hardpoint", gunJob.hardpoint, "turret1")
	check.eq("and has its piece", gunJob.piece, turret1)
	check.eq("the second job's hardpoint has the piece's name", emgJob.hardpoint, "link")
	local gun, emg = gunJob.unit, emgJob.unit
	check.eq("Extension gives the unit while it is under construction", self:Extension("turret1"), gun)
	check.eq("which is a frame on the hardpoint's piece", gun.role .. " " .. tostring(gun.piece == turret1), "frame true")
	none, why = self:BuildExtension(GUN, "turret1")
	check.ok("a hardpoint that has one takes no second", none == nil and why == "the piece is taken", why)
	check.eq("nothing was told as built yet", #built, 0)

	TA.Sleep(1.5)                               -- 25 and 17 ticks of work
	check.eq("ExtensionBuilt came for both, once each", #built, 2)
	local byName = {}
	for _, b in ipairs(built) do byName[b.hardpoint] = b.unit end
	check.ok("each with its hardpoint's name and its unit", byName.turret1 == gun and byName.link == emg)
	check.eq("BuildDone came for both too", #done, 2)
	check.eq("a finished turret is an extension", gun.role .. " " .. emg.role, "extension extension")
	local all = self:Extensions()
	check.ok("Extensions lists them by hardpoint", count(all) == 2 and all.turret1 == gun and all.link == emg)
	check.eq("both stay carried", #self:Carried(), 2)
	local ok, whyNot = self:Release(gun)
	check.ok("Release leaves an extension where it is", ok == false and whyNot == "it is an extension: RemoveExtension takes it off", whyNot)
	ok, whyNot = self:Detach(emg)
	check.ok("and so does Detach", ok == false and whyNot == "it is an extension: RemoveExtension takes it off", whyNot)
	check.ok("the gun sits on its hardpoint's piece", off(self, gun, turret1) < 3, off(self, gun, turret1))
	check.ok("and the other turret on its own", off(self, emg, link) < 3, off(self, emg, link))

	-- The Lua turret was told, and knows its host.
	local mounted = last("mounted")
	check.ok("the turret's script got Mounted with its hardpoint", mounted and mounted[1] == "turret1", mounted and mounted[1])
	check.ok("and with its host, which self:Host gives it too, by name", mounted and mounted[2] == true and mounted[3] == "turret1")
	check.eq("Mounted came once", heardCount("mounted"), 1)

	-- They fight: the hull is told to fire at will, and has no weapon of its own.
	local before = foes(self)
	TA.Sleep(3)
	local gunShots = last("fired") and last("fired")[1] or 0
	check.ok("the Lua turret fires at the enemy from its hardpoint", gunShots >= 1, gunShots)
	check.ok("and the enemy buildings are hurt", foes(self) < before, before - foes(self))
	check.eq("no shot hurt the hull", self:Health(), hp)

	-- The host reaches a Lua turret's weapons, and steers one.
	local weapons = gun.weapons
	check.ok("a Lua turret's weapons are the host's to read", type(weapons) == "table" and weapons[1] and weapons[1].name == "ARM_LIGHTCANNON", weapons and weapons[1] and weapons[1].name)
	check.eq("a turret on a .cob has none to give", emg.weapons, nil)
	local weapon, now, other = weapons and weapons[1]
	if weapon then
		now = weapon:Target()
		for _, foe in ipairs(self:Enemies(250)) do
			if foe ~= now and weapon:CanHit(foe) then other = foe end
		end
		check.ok("the gun reaches a second enemy", other ~= nil)
		if other then
			local set, whySet = weapon:SetTarget(other)
			check.ok("the host sets the turret's target", set == true, whySet)
			TA.Sleep(1.5)
			check.eq("and the turret aims at it", weapon:Target(), other)
		end
	end

	-- The turret goes where the hardpoint's piece goes.
	self:Send(gun, "heading")
	TA.Sleep(0.2)
	local was = last("heading") and last("heading")[1]
	self:Move(turret1, "x", 16)
	self:Turn(turret1, "y", 90)
	TA.Sleep(0.3)
	check.ok("a moved hardpoint takes its turret along", off(self, gun, turret1) < 3, off(self, gun, turret1))
	self:Send(gun, "heading")
	TA.Sleep(0.2)
	local is = last("heading") and last("heading")[1]
	check.turned("a turned hardpoint turns its turret: the unit's own heading follows", (is or 999) - (was or 0), 90, 3)
	self:Move(turret1, "x", 0)
	self:Turn(turret1, "y", 0)

	-- Taking one off.
	hp = self:Health()
	ok, whyNot = self:RemoveExtension("turret1")
	check.ok("RemoveExtension takes the turret off", ok == true, whyNot)
	TA.Sleep(0.5)
	check.ok("ExtensionLost came, with the hardpoint and the turret's type", #lost == 1 and lost[1].hardpoint == "turret1" and lost[1].name == GUN, lost[1] and lost[1].name)
	check.eq("the hardpoint is empty", self:Extension("turret1"), nil)
	check.ok("and its piece free", self:PieceFree(turret1))
	check.eq("the turret is gone from the game", gun.health, nil)
	check.eq("which did the hull no harm", self:Health(), hp)
	ok, whyNot = self:RemoveExtension("turret1")
	check.ok("an empty hardpoint has nothing to take off", ok == false and whyNot == "there is no extension on it", whyNot)

	-- The turret on its stock script fights alone now.
	before = foes(self)
	local shots = heardCount("fired")
	TA.Sleep(2.5)
	check.ok("the turret on a .cob fires too", foes(self) < before, before - foes(self))
	check.eq("with no Lua turret left to fire", heardCount("fired"), shots)

	-- The player's click, ten seconds in: ChooseHardpoint is asked, and asked again.
	while #asked < 2 and TA.GameTime() - made < 13 do TA.Sleep(0.1) end
	check.ok("the player's click reaches ChooseHardpoint with the type", #asked >= 2 and asked[1].name == GUN, asked[1] and asked[1].name)
	check.ok("which is asked again a second after it gave none", asked[2] and asked[2].at - asked[1].at == 30, asked[2] and asked[2].at - asked[1].at)
	TA.Sleep(1.5)
	local third = self:Extension("turret2")
	check.ok("the turret is built on the hardpoint it named", third ~= nil and third.role == "extension" and third.name == GUN)
	check.ok("and ExtensionBuilt came for it", #built == 3 and built[3].hardpoint == "turret2" and built[3].unit == third)

	-- One that is taken off before it is finished is a build that stopped.
	local stops, losses = #stopped, #lost
	local job = self:BuildExtension(GUN, "turret1")
	TA.Sleep(0.3)
	check.ok("a turret under construction", job ~= nil and job:Progress() > 0 and job:Progress() < 1, job and job:Progress())
	ok, whyNot = self:RemoveExtension("turret1")
	TA.Sleep(0.3)
	check.ok("is taken off as a cancelled build", ok == true and #stopped == stops + 1 and stopped[#stopped] == job, whyNot)
	check.eq("and was never an extension to lose", #lost, losses)
	check.eq("two turrets are left", count(self:Extensions()), 2)
	-- In a long run the fight would go on until a reactor blows up, and the hull with it.
	self:RemoveExtension("turret2")
	self:RemoveExtension("link")
	check.done()
end

return script
