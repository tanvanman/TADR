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
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
local turret1, link = Game.Pieces("turret1", "link")
local GUN, EMG = "@GUN@", "@EMG@"
script.hardpoints = {
	turret1 = { holds = "extension", takes = { GUN, EMG } }, turret2 = { holds = "extension", takes = { GUN } }, [link] = { holds = "extension", takes = { EMG } },
}

local built, lost, started, stopped, heard, asked = {}, {}, {}, {}, {}, {}
local function tick() return math.floor(Game.time * 30 + 0.5) end
local function foes(self)                       -- the three buildings' health, added up
	local sum = 0
	for _, foe in ipairs(Game.Units{ owner = "enemy", near = self, within = 250 }) do sum = sum + (foe.health or 0) end
	return sum
end
local function off(self, unit, piece)           -- map pixels between a unit and a piece of this one
	local x, z = unit.x, unit.z
	local px, _, pz = self:PiecePosition(piece)
	return x and math.sqrt((x - px) ^ 2 + (z - pz) ^ 2) or 999
end

function script:UnitFinished(unit, hardpoint) built[#built + 1] = { hardpoint = hardpoint, unit = unit, at = tick() } end
function script:UnitLost(unit, hardpoint) lost[#lost + 1] = { hardpoint = hardpoint, name = unit.name, at = tick() } end
function script:UnitBegun(unit, hardpoint) started[#started + 1] = { unit = unit, hardpoint = hardpoint } end
function script:UnitCancelled(unit, hardpoint) stopped[#stopped + 1] = { unit = unit, hardpoint = hardpoint } end
function script:Message(from, name, ...) heard[#heard + 1] = { name = name, from = from, ... } end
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
	local made = Game.time
	self:Sleep(0.5)
	check.eq("no hardpoint has an extension at first", check.extensions(self), 0)
	check.eq("and UnitOn gives nothing for an empty one", self:UnitOn("turret1"), nil)
	check.fails("a hardpoint the script did not name is an error", "names nothing there", self.Build, self, GUN, "base2")
	check.fails("so is one the model has not", "has no piece", self.UnitOn, self, "nosuch")
	local none, why = self:Build(EMG, "turret2")
	check.ok("a hardpoint refuses a type it does not take", not none and why == "the hardpoint turret2 takes no " .. EMG, why)
	none, why = self:Build("ARMFAV", "turret1")
	check.ok("also one the unit could build elsewhere", not none and why == "the hardpoint turret1 takes no ARMFAV", why)

	local hp = self.health
	local gun, why1 = self:Build(GUN, "turret1")
	local emg, why2 = self:Build(EMG, link)
	check.ok("Build starts a turret on a hardpoint, by its name", gun, why1)
	check.ok("and by its piece", emg, why2)
	if not (gun and emg) then return check.done() end
	check.eq("the unit names its hardpoint", gun.hardpoint, "turret1")
	check.eq("the second one's has the piece's name", emg.hardpoint, "link")
	check.eq("UnitOn gives the unit while it is under construction", self:UnitOn("turret1"), gun)
	check.ok("which is an extension that is not finished, and has its host", gun.role == "extension" and gun.progress < 1 and gun.host == self, gun.progress)
	none, why = self:Build(GUN, "turret1")
	check.ok("a hardpoint that has one takes no second", not none and why == "the piece is taken", why)
	check.eq("nothing was told as built yet", #built, 0)

	self:Sleep(1.5)                               -- 25 and 17 ticks of work
	check.eq("UnitBegun came for both", #started, 2)
	check.eq("UnitFinished came for both, once each", #built, 2)
	local byName = {}
	for _, b in ipairs(built) do byName[b.hardpoint] = b.unit end
	check.ok("each with its hardpoint's name and its unit", byName.turret1 == gun and byName.link == emg)
	check.eq("a finished turret is an extension", gun.role .. " " .. gun.progress .. " " .. emg.role, "extension 1 extension")
	check.eq("a filter finds them by what they are", check.extensions(self), 2)
	check.eq("both stay carried", #Game.Units{ host = self }, 2)
	local ok, whyNot = self:Detach(gun, self.x + 80, self.z)
	check.ok("Detach at a point leaves an extension where it is", ok == false and whyNot == "it is an extension: Remove takes it off", whyNot)
	ok, whyNot = self:Detach(emg)
	check.ok("and so does Detach alone", ok == false and whyNot == "it is an extension: Remove takes it off", whyNot)
	check.ok("the gun sits on its hardpoint's piece", off(self, gun, turret1) < 3, off(self, gun, turret1))
	check.ok("and the other turret on its own", off(self, emg, link) < 3, off(self, emg, link))

	-- The Lua turret was told, and knows its host.
	local mounted = last("mounted")
	check.ok("the turret's script got Mounted with its hardpoint", mounted and mounted[1] == "turret1", mounted and mounted[1])
	check.ok("and with its host, which self.host and self.hardpoint give it too", mounted and mounted[2] == true and mounted[3] == "turret1")
	check.eq("Mounted came once", heardCount("mounted"), 1)

	-- They fight: the hull is told to fire at will, and has no weapon of its own.
	local before = foes(self)
	self:Sleep(3)
	local gunShots = last("fired") and last("fired")[1] or 0
	check.ok("the Lua turret fires at the enemy from its hardpoint", gunShots >= 1, gunShots)
	check.ok("and the enemy buildings are hurt", foes(self) < before, before - foes(self))
	check.eq("no shot hurt the hull", self.health, hp)

	-- The host reaches a Lua turret's weapons, and steers one.
	local weapons = gun.weapons
	check.ok("a Lua turret's weapons are the host's to read", type(weapons) == "table" and weapons[1] and weapons[1].name == "ARM_LIGHTCANNON", weapons and weapons[1] and weapons[1].name)
	check.eq("a turret on a .cob has none to give", emg.weapons, nil)
	local weapon, now, other = weapons and weapons[1]
	if weapon then
		now = weapon.target
		for _, foe in ipairs(Game.Units{ owner = "enemy", near = self, within = 250 }) do
			if foe ~= now and weapon:CanHit(foe) then other = foe end
		end
		check.ok("the gun reaches a second enemy", other ~= nil)
		if other then
			local set, whySet = weapon:SetTarget(other)
			check.ok("the host sets the turret's target", set == true, whySet)
			self:Sleep(1.5)
			check.eq("and the turret aims at it", weapon.target, other)
		end
	end

	-- The turret goes where the hardpoint's piece goes.
	self:Send(gun, "heading")
	self:Sleep(0.2)
	local was = last("heading") and last("heading")[1]
	self:Move(turret1, "x", 16)
	self:Turn(turret1, "y", 90)
	self:Sleep(0.3)
	check.ok("a moved hardpoint takes its turret along", off(self, gun, turret1) < 3, off(self, gun, turret1))
	self:Send(gun, "heading")
	self:Sleep(0.2)
	local is = last("heading") and last("heading")[1]
	check.turned("a turned hardpoint turns its turret: the unit's own heading follows", (is or 999) - (was or 0), 90, 3)
	self:Move(turret1, "x", 0)
	self:Turn(turret1, "y", 0)

	-- Taking one off.
	hp = self.health
	ok, whyNot = self:Remove(self:UnitOn("turret1"))
	check.ok("Remove takes the turret off", ok == true, whyNot)
	self:Sleep(0.5)
	check.ok("UnitLost came, with the hardpoint and the turret's type", #lost == 1 and lost[1].hardpoint == "turret1" and lost[1].name == GUN, lost[1] and lost[1].name)
	check.eq("the hardpoint is empty", self:UnitOn("turret1"), nil)
	check.ok("and its piece free", (self:UnitOn(turret1) == nil))
	check.eq("the turret is gone from the game", gun.health, nil)
	check.eq("which did the hull no harm", self.health, hp)
	ok, whyNot = self:Remove(gun)
	check.ok("and cannot be taken off again", ok == false and type(whyNot) == "string", whyNot)

	-- The turret on its stock script fights alone now.
	before = foes(self)
	local shots = heardCount("fired")
	self:Sleep(2.5)
	check.ok("the turret on a .cob fires too", foes(self) < before, before - foes(self))
	check.eq("with no Lua turret left to fire", heardCount("fired"), shots)

	-- The player's click, ten seconds in: ChooseHardpoint is asked, and asked again.
	while #asked < 2 and Game.time - made < 13 do self:Sleep(0.1) end
	check.ok("the player's click reaches ChooseHardpoint with the type", #asked >= 2 and asked[1].name == GUN, asked[1] and asked[1].name)
	check.ok("which is asked again a second after it gave none", asked[2] and asked[2].at - asked[1].at == 30, asked[2] and asked[2].at - asked[1].at)
	self:Sleep(1.5)
	local third = self:UnitOn("turret2")
	check.ok("the turret is built on the hardpoint it named", third and third.role == "extension" and third.progress == 1 and third.name == GUN)
	check.ok("and UnitFinished came for it", #built == 3 and built[3].hardpoint == "turret2" and built[3].unit == third)

	-- One that is taken off before it is finished is a build that stopped.
	local stops, losses = #stopped, #lost
	local frame = self:Build(GUN, "turret1")
	self:Sleep(0.3)
	check.ok("a turret under construction", frame and frame.progress > 0 and frame.progress < 1, frame and frame.progress)
	ok, whyNot = self:Remove(self:UnitOn("turret1"))
	self:Sleep(0.3)
	check.ok("is taken off as a cancelled build", ok == true and #stopped == stops + 1 and stopped[#stopped].unit == frame and stopped[#stopped].hardpoint == "turret1", whyNot)
	check.eq("and was never an extension to lose", #lost, losses)
	check.eq("two turrets are left", check.extensions(self), 2)
	-- In a long run the fight would go on until a reactor blows up, and the hull with it.
	self:Remove(self:UnitOn("turret2"))
	self:Remove(self:UnitOn("link"))
	check.done()
end

return script
