-- The selected unit's menu: its values, what a press sends, and when one is allowed.
local widget = TA.Widget{ name = "Unit menu", enabled = true }

function widget:Draw()
	local menu = TA.UnitMenu()
	assert(menu.rebuild == true and menu.away == false and menu.aa == 12.5 and menu.flames == "shapes" and menu.none == nil, "the values")
	assert(not pcall(TA.UnitMenuPress, "rebuild", false), "no press without the player's")
	TA.CoverArea(700, 400, 60, 40)
end

function widget:KeyDown(key)
	if key ~= "F8" then return end
	for _, bad in ipairs{ { "" }, { ("n"):rep(32), true }, { "n\0", true }, { "aa" }, { "aa", {} }, { "aa", 0 / 0 }, { "aa", 1e300 }, { "aa", ("t"):rep(33) }, { "aa", "t\0" } } do
		assert(not pcall(TA.UnitMenuPress, bad[1], bad[2]), "refused")
	end
	assert(TA.UnitMenuPress("aa", 7.5) == true, "told: what was refused did not use the press up")
	assert(not pcall(TA.UnitMenuPress, "aa", 8), "a second press for the same key")
	return true
end

function widget:MouseDown(x, y)
	if not TA.Inside(x, y, 700, 400, 60, 40) then return end
	assert(TA.UnitMenuPress("nobody", true) == false, "no unit to tell")
	return true
end

function widget:MouseMove() assert(not pcall(TA.UnitMenuPress, "flames", "both"), "not while it is dragged") end
function widget:MouseUp() assert(TA.UnitMenuPress("flames", "both"), "where it is let go") end
