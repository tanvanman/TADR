-- Every way to resize a picture. A, B and C are colours of the sprite as they are; "-" in ART is a blend, or nothing.
local widget = TA.Widget{ name = "Resize", enabled = true, images = { plain = "widgets/art.gaf:PLAIN", move = "widgets/art.gaf:MOVE" },
	fonts = { own = "widgets/art.fnt" } }

function widget:Draw()
	local plain, move = self.images.plain, self.images.move
	local function Put(x, w, how) TA.DrawImage(plain, x, 100, w, 1, how) end
	local ba, bba, packed = { 2, 1, 2, 1 }, { 1, 1, 3, 1 }, { 1, 0, 2, 1 }
	Put(400, 6, { part = ba })
	Put(410, 6, { part = ba, enlarge = "smooth" })
	Put(420, 6, { part = ba, enlarge = "nearest" })
	Put(430, 5, { part = ba, enlarge = "nearest" })
	Put(440, 5, { part = ba, enlarge = "sharp" })
	Put(450, 6, { part = ba, enlarge = "sharp", shrink = "nearest" })
	Put(460, 6, { part = packed, frame = 2, enlarge = "nearest" })
	Put(470, 6, { part = ba, shrink = "nearest" })                      -- that is for the other way
	Put(480, 1, { part = bba })
	Put(482, 1, { part = bba, shrink = "average" })
	Put(484, 1, { part = bba, shrink = "nearest" })
	Put(486, 1, { part = bba, shrink = "smooth" })
	Put(488, 2, { part = bba, shrink = "nearest" })
	Put(492, 2, { part = bba, shrink = "smooth" })
	Put(496, 1, { part = bba, enlarge = "nearest" })
	TA.DrawImage(plain, 500, 100, 8, 1, { enlarge = "nearest", shrink = "nearest" })   -- wider and lower: the middle row
	TA.DrawImage(plain, 520, 100, 400, 1, { part = { 2, 1, 1, 1 }, enlarge = "sharp" })
	TA.DrawPanel(plain, 400, 110, 12, 3, { border = 0, part = ba, enlarge = "nearest" })
	TA.DrawPanel(plain, 420, 110, 12, 3, { border = 0, part = ba, enlarge = "nearest", tile = true, scale = 3 })
	TA.DrawAnimation(move, 446, 116, { time = 0, scale = 3, enlarge = "nearest" })
	TA.DrawImage(TA.MinimapImage(), 10, 400, 60, 60, { shrink = "nearest" })
	TA.DrawImage(TA.MinimapImage(), 80, 400, 190, 150, { enlarge = "sharp" })

	-- the letter is 3 wide and 2 high: x-x over -x-
	local function Letter(x, size, how)
		how.font, how.color, how.size = "own", 0xFF0000, size
		TA.DrawText("x", x, 130, how)
		local w, h = TA.TextSize("x", how)
		assert(h == size and w == math.floor(3 * size / 2 + 0.5), "every way takes the same room")
	end
	Letter(400, 4, {})
	Letter(410, 4, { enlarge = "nearest" })
	Letter(420, 4, { enlarge = "sharp" })
	Letter(430, 3, { enlarge = "nearest" })
	Letter(440, 3, { enlarge = "sharp" })
	Letter(450, 1, { shrink = "nearest" })
	TA.DrawText("plain", 600, 130, { enlarge = "nearest", size = 20 })  -- nothing for a font of Windows

	local function Refused(reason, ...)
		local ok, why = pcall(...)
		assert(not ok and why:find(reason, 1, true), why)
	end
	Refused('enlarge is "nearest", "smooth" or "sharp"', TA.DrawImage, plain, 0, 0, 9, 9, { enlarge = "average" })
	Refused('shrink is "nearest", "smooth" or "average"', TA.DrawPanel, plain, 0, 0, 9, 9, { border = 0, shrink = "sharp" })
	Refused('enlarge is', TA.DrawAnimation, move, 0, 0, { enlarge = true })
	Refused('shrink is', TA.TextSize, "x", { font = "own", shrink = "sharp" })
	Refused('shrink is', TA.DrawImage, TA.MinimapImage(), 0, 0, 9, 9, { shrink = {} })
end
