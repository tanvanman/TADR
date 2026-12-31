-- A unit's menu: its values, what a widget sends its script, and when it may.
local widget = Game.Widget{ name = "Unit menu", enabled = true }

function widget:Draw()
	local unit = Game.Units{ selected = true }[1]
	local menu = unit.menu
	assert(menu.rebuild == true and menu.away == false and menu.aa == 12.5 and menu.flames == "shapes" and menu.none == nil, "the values")
	assert(Game.Unit(9).menu == nil, "a unit without one")
	assert(not pcall(self.Send, self, unit, "rebuild", false), "nothing sent without the player's click")
	self.unit = unit
	self:Cover(700, 400, 60, 40)
end

function widget:KeyDown(key)
	if key ~= "F8" then return end
	local unit = self.unit
	for _, bad in ipairs{ { "" }, { ("n"):rep(32), true }, { "n\0", true }, { "aa" }, { "aa", {} }, { "aa", 0 / 0 }, { "aa", 1e300 }, { "aa", ("t"):rep(33) }, { "aa", "t\0" } } do
		assert(not pcall(self.Send, self, unit, bad[1], bad[2]), "refused")
	end
	assert(not pcall(self.Send, self, 7, "aa", 7.5) and not pcall(self.Send, self, { owner = "me" }, "aa", 7.5), "a unit, not a number or a filter")
	assert(self:Send(unit, "aa", 7.5) == true, "told: what was refused did not use the click up")
	assert(not pcall(self.Send, self, unit, "aa", 8), "a second one for the same key")
	return true
end

function widget:MouseDown(x, y)
	if not Game.Inside(x, y, 700, 400, 60, 40) then return end
	assert(self:Send(self.unit, "nobody", true) == false, "no script to tell")
	return true
end

function widget:MouseMove() assert(not pcall(self.Send, self, self.unit, "flames", "both"), "not while it is dragged") end
function widget:MouseUp() assert(self:Send(self.unit, "flames", "both"), "where it is let go") end
