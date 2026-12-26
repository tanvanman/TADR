-- carrier: ARMTHOVR
-- stimulus: foes
-- fire: hold
-- reach: 300
-- set: Builder=1 WorkerTime=3000
-- menus: ARMVP
-- buttons: ARMSTUMP=@GUN@
-- builds: @GUN@
-- part: GUN ARMSTUMP gun.lua
-- then: queue @GUN@
-- seconds: 14
-- loaded: 8 its turrets are on their hardpoints again, told to no one, and come off
-- A hull whose script has no ChooseHardpoint, and which holds its fire: the player's turret goes
-- to the first free hardpoint that takes it, and no turret fires while the hull may not.
local check = TA.Include("scripts/zchecklib.lua")
local script = TA.UnitScript{}
local turret1, turret2, link = TA.Pieces("turret1", "turret2", "link")
local GUN = "@GUN@"
script.hardpoints = { link = { "ARMFAV", GUN }, turret2 = GUN, turret1 = "ARMFAV" }     -- in the model: turret1, turret2, link

local built, lost, heard = {}, {}, {}
local function count(t) local n = 0 for _ in pairs(t) do n = n + 1 end return n end
local function foes(self)
	local sum, n = 0, 0
	for _, foe in ipairs(self:Enemies(250)) do sum, n = sum + (foe.health or 0), n + 1 end
	return sum, n
end
local function heardCount(name)
	local n = 0
	for _, m in ipairs(heard) do if m.name == name then n = n + 1 end end
	return n
end
function script:ExtensionBuilt(hardpoint, unit) built[#built + 1] = { hardpoint = hardpoint, unit = unit } end
function script:ExtensionLost(hardpoint, name) lost[#lost + 1] = { hardpoint = hardpoint, name = name } end
function script:Message(name, from, ...) heard[#heard + 1] = { name = name, from = from, ... } end

function script:Create()
	local made = TA.GameTime()
	TA.Sleep(0.5)
	if self.wasLoaded then return end           -- the game from the save: Loaded makes the checks
	local before, n = foes(self)
	check.eq("three enemy buildings stand in the turret's reach", n, 3)
	local job, why = self:BuildExtension(GUN, "turret2")
	check.ok("a turret is built on the second hardpoint", job ~= nil, why)
	TA.Sleep(8.5)
	check.ok("it is finished", #built == 1 and built[1].hardpoint == "turret2")
	check.eq("a hull that holds its fire has turrets that hold theirs", heardCount("fired"), 0)
	check.eq("and the enemy is unhurt", foes(self), before)
	-- The click, ten seconds in: turret1 takes no gun and turret2 has one, so it is the third.
	while #built < 2 and TA.GameTime() - made < 13 do TA.Sleep(0.1) end
	check.ok("the player's turret goes to the first free hardpoint that takes it", #built == 2 and built[2].hardpoint == "link", built[2] and built[2].hardpoint)
	check.eq("which makes two", count(self:Extensions()), 2)
	self.kept = self:Extension("link")
	check.done()
end

function script:Loaded()
	self.wasLoaded = true
	TA.Sleep(1)
	local all = self:Extensions()
	check.eq("both turrets are on their hardpoints", count(all), 2)
	check.ok("the same units as before the save", all.link == self.kept and all.turret2 ~= nil and all.turret2.role == "extension")
	check.eq("ExtensionBuilt does not come again", #built, 0)
	check.eq("each turret's script knows its host again", heardCount("loaded"), 2)
	local names = {}
	for _, m in ipairs(heard) do if m.name == "loaded" then names[m[1]] = true end end
	check.ok("by its hardpoint", names.link and names.turret2)
	local ok, why = self:RemoveExtension("link")
	TA.Sleep(0.5)
	check.ok("one comes off", ok == true and self:Extension("link") == nil, why)
	check.ok("and ExtensionLost says which", #lost == 1 and lost[1].hardpoint == "link" and lost[1].name == GUN)
	check.eq("the other stays", count(self:Extensions()), 1)
	check.done()
end

return script
