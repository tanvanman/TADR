-- The build menu: what it lists, its orders, and one press for one key.
local widget = Game.Widget{ name = "Build menu", enabled = true }

function widget:Draw()
	local list, whole = Game.BuildButtons()
	assert(#list == 30 and whole == true, "the list")
	assert(list[2].unit == "ARMU1" and list[2].kind == "build" and list[2].queued == 5, "a button")
	assert(list[2].page == 1 and list[2].x == 64 and list[2].y == 0 and list[7].page == 2 and list[7].x == 0 and list[7].h == 64, "its place on TA's pages")
	assert(list[5].key == "U" and list[2].key == nil, "the mod's letter")
	assert(self:KeepOrders() == true, "the orders")
	assert(list[1].image, "the picture of one on the page shown")
	assert(list[20].image == nil, "no picture of one that is not")
	self.third = list[3]
	self:PlaceButton(list[4], 700, 500, 40, 40)
end

function widget:KeyDown(key)
	if key ~= "F9" then return end
	self.third:Press()
	assert(not pcall(self.third.Press, self.third), "a second press for the same key")
	assert(not pcall(self.KeepOrders, self), "outside Draw")
	return true
end
