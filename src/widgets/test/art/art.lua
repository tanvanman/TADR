-- TA's own picture and letter files, run on its own by host_test.py, which makes the files and looks at the pixels.
local widget = TA.Widget{ name = "Art", enabled = true,
	images = { plain = "widgets/art.gaf:plain", move = "widgets/art.gaf:MOVE" }, fonts = { own = "widgets/art.fnt" } }

function widget:Draw()
	local plain, move = self.images.plain, self.images.move
	-- one of each colour, to compare with
	TA.DrawImage(plain, 0, 0, 4, 4, { part = { 0, 0, 1, 1 } })
	TA.DrawImage(plain, 4, 0, 4, 4, { part = { 3, 0, 1, 1 } })
	TA.DrawImage(plain, 8, 0, 4, 4, { part = { 0, 2, 1, 1 } })
	TA.DrawImage(plain, 20, 20)
	TA.DrawImage(plain, 40, 20, nil, nil, { frame = 2 })
	TA.DrawImage(plain, 60, 20, nil, nil, { frame = 3 })
	TA.DrawImage(plain, 80, 20, 4, 4, { part = { 0, 0, 2, 1 } })        -- nothing of what is beside it
	TA.DrawImage(plain, 86, 20, 4, 4, { part = { 1, 1, 2, 1 } })
	TA.DrawImage(plain, 100, 20, nil, nil, { part = { 1, 0, 1, 1 } })
	TA.DrawImage(plain, 101, 20, nil, nil, { part = { 3, 0, 1, 1 } })
	TA.DrawPanel(plain, 120, 20, 20, 20, { border = 0, tile = true, part = { 0, 2, 4, 1 } })
	assert(TA.DrawAnimation(move, 200, 200, { time = 0.49, loop = false }) == true, "playing")
	assert(TA.DrawAnimation(move, 220, 220, { time = 1.5 + 0.51 }) == true, "round again")
	assert(TA.DrawAnimation(move, 240, 240, { time = 1.51, loop = false }) == false, "over")
	local w, h, frames, x, y = TA.ImageSize(move)
	assert(w == 2 and h == 2 and frames == 2 and x == 2 and y == 2, "a sprite's size")
	local map = TA.MegamapImage(40, 30)
	w, h, frames = TA.ImageSize(map)
	assert(w == 20 and h == 15 and frames == 1, "the megamap's size")
	TA.DrawImage(map, 500, 300)
	TA.DrawImage(map, 500, 300, 40, 30)
	assert(TA.MegamapImage(400, 300) == nil, "no megamap that large")
	w, h, frames = TA.ImageSize(TA.UnitImage("MOVE"))
	assert(w == 2 and h == 2 and frames == 2, "a unit's picture from its menu's .GAF")
	w, h, frames = TA.ImageSize(plain, 3)
	assert(w == 5 and h == 4 and frames == 3, "a frame's size")

	local own, big = { font = "own", color = 0xFF0000 }, { font = "own", color = 0xFF0000, size = 4 }
	TA.DrawText("xyx", 300, 20, own)                                    -- it has no y
	TA.DrawText("x", 320, 20, big)
	TA.DrawText("x", 340, 20, { font = "own", color = 0xFF0000, align = "right" })
	w, h = TA.TextSize("xyx", own)
	assert(w == 6 and h == 2, "a text's size")
	w, h = TA.TextSize("xyx", big)
	assert(w == 12 and h == 4, "a larger text's size")
	w, h = TA.TextSize("y", own)
	assert(w == 0 and h == 2, "no letters")

	assert(not pcall(TA.DrawImage, plain, 0, 0, 9, 9, { frame = 4 }), "a frame it lacks")
	assert(not pcall(TA.DrawImage, plain, 0, 0, 9, 9, { frame = 0 }), "frame 0")
	assert(not pcall(TA.DrawImage, plain, 0, 0, 9, 9, { part = { 3, 0, 2, 1 } }), "a part past its side")
	assert(not pcall(TA.DrawImage, plain, 0, 0, 9, 9, { part = { 0, 0, 0 / 0, 1 } }), "a part that is no number")
	assert(not pcall(TA.DrawImage, plain, 0, 0, 9, 9, { part = { 1, 1 } }), "half a part")
	assert(not pcall(TA.DrawAnimation, TA.MinimapImage(), 0, 0), "the minimap")
end
