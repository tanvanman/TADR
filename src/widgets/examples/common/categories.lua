-- Sorts what a builder can make into four groups, by its stats. TA has no such groups, so a mod may
-- want some units elsewhere: name them in exceptions, or ship its own copy of this file.
local categories = {
	{ name = "Economy", key = "Z" },
	{ name = "Combat", key = "X" },
	{ name = "Utility", key = "C" },
	{ name = "Builders", key = "V" },
}
local ECONOMY, COMBAT, UTILITY, BUILDERS = 1, 2, 3, 4

-- exceptions["ARMGATE"] = UTILITY
local exceptions = {}

local known = {}

local function Sort(name)
	local t = Game.UnitInfo(name)
	if not t then return UTILITY end
	if t.mobile then return t.builds and BUILDERS or t.armed and COMBAT or UTILITY end
	-- in some mods a reactor or a gun builds its own upgrade, which makes no factory of it
	if t.makes > 2 then return BUILDERS end
	if t.extractsMetal > 0 or t.windPower > 0 or t.tidalPower > 0 or t.makesMetal then return ECONOMY end
	if t.armed then return COMBAT end
	if t.radar > 0 or t.sonar > 0 or t.jammer > 0 then return t.builds and BUILDERS or UTILITY end
	if t.energyMake >= 1 and not (t.builds and t.energyMake < 200) or not t.builds and (t.metalMake > 0 or t.metalStorage >= 100 or t.energyStorage >= 100) then return ECONOMY end
	return t.builds and BUILDERS or UTILITY
end

-- 1 to 4: its place in the list above
function categories.Of(name)
	known[name] = known[name] or exceptions[name] or Sort(name)
	return known[name]
end

return categories
