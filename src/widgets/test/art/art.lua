-- TA's own picture and letter files, run on its own by host_test.py, which makes the files and looks at the pixels.
local widget = Game.Widget{ name = "Art", enabled = true,
	images = { plain = "widgets/art.gaf:plain", move = "widgets/art.gaf:MOVE" }, fonts = { own = "widgets/art.fnt" } }

function widget:Draw()
	local plain, move = self.images.plain, self.images.move
	-- one of each colour, to compare with
	self:DrawImage(plain, 0, 0, 4, 4, { part = { 0, 0, 1, 1 } })
	self:DrawImage(plain, 4, 0, 4, 4, { part = { 3, 0, 1, 1 } })
	self:DrawImage(plain, 8, 0, 4, 4, { part = { 0, 2, 1, 1 } })
	self:DrawImage(plain, 20, 20)
	self:DrawImage(plain, 40, 20, nil, nil, { frame = 2 })
	self:DrawImage(plain:Frame(3), 60, 20)
	self:DrawImage(plain, 80, 20, 4, 4, { part = { 0, 0, 2, 1 } })        -- nothing of what is beside it
	self:DrawImage(plain, 86, 20, 4, 4, { part = { 1, 1, 2, 1 } })
	self:DrawImage(plain, 100, 20, nil, nil, { part = { 1, 0, 1, 1 } })
	self:DrawImage(plain, 101, 20, nil, nil, { part = { 3, 0, 1, 1 } })
	self:DrawPanel(plain, 120, 20, 20, 20, { border = 0, tile = true, part = { 0, 2, 4, 1 } })
	assert(self:DrawAnimation(move, 200, 200, { time = 0.49, loop = false }) == true, "playing")
	assert(self:DrawAnimation(move, 220, 220, { time = 1.5 + 0.51 }) == true, "round again")
	assert(self:DrawAnimation(move, 240, 240, { time = 1.51, loop = false }) == false, "over")
	assert(move.w == 2 and move.h == 2 and move.frames == 2 and move.x == 2 and move.y == 2, "a sprite's size")
	assert(move:Frame(2).x == 0 and move:Frame(1).x == 2 and move:Frame(2).frames == 2, "a frame of it")
	local map = Game.MapImage(40, 30)
	assert(map.w == 20 and map.h == 15 and map.frames == 1 and map.x == nil, "the megamap's size")
	self:DrawImage(map, 500, 300)
	self:DrawImage(map, 500, 300, 40, 30)
	assert(Game.MapImage(400, 300) == nil, "no megamap that large")
	local picture = Game.UnitInfo("move").image
	assert(picture.w == 2 and picture.h == 2 and picture.frames == 2, "a unit's picture from its menu's .GAF")
	local third = plain:Frame(3)
	assert(third.w == 5 and third.h == 4 and third.frames == 3, "a frame's size")

	local own, big = { font = "own", color = 0xFF0000 }, { font = "own", color = 0xFF0000, size = 4 }
	self:DrawText("xyx", 300, 20, own)                                    -- it has no y
	self:DrawText("x", 320, 20, big)
	self:DrawText("x", 340, 20, { font = "own", color = 0xFF0000, align = "right" })
	local w, h = Game.TextSize("xyx", own)
	assert(w == 6 and h == 2, "a text's size")
	w, h = Game.TextSize("xyx", big)
	assert(w == 12 and h == 4, "a larger text's size")
	w, h = Game.TextSize("y", own)
	assert(w == 0 and h == 2, "no letters")

	assert(not pcall(self.DrawImage, self, plain, 0, 0, 9, 9, { frame = 4 }), "a frame it lacks")
	assert(not pcall(self.DrawImage, self, plain, 0, 0, 9, 9, { frame = 0 }), "frame 0")
	assert(not pcall(plain.Frame, plain, 4) and not pcall(plain.Frame, plain, 0) and not pcall(map.Frame, map, 1), "no such frame")
	assert(not pcall(function() plain.w = 5 end), "a picture's size is not written to")
	assert(not pcall(self.DrawImage, self, 1, 0, 0), "a number is no picture")
	assert(not pcall(self.DrawImage, self, plain, 0, 0, 9, 9, { part = { 3, 0, 2, 1 } }), "a part past its side")
	assert(not pcall(self.DrawImage, self, plain, 0, 0, 9, 9, { part = { 0, 0, 0 / 0, 1 } }), "a part that is no number")
	assert(not pcall(self.DrawImage, self, plain, 0, 0, 9, 9, { part = { 1, 1 } }), "half a part")
	assert(not pcall(self.DrawAnimation, self, Game.MapImage(), 0, 0), "the minimap")
end
