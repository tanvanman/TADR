-- The same file as the game's own copy, which host_test.c takes away for a while and brings back elsewhere.
local widget = Game.Widget{ name = "Lent", enabled = true,
	images = { plain = "widgets/lent.gaf:PLAIN", move = "widgets/lent.gaf:MOVE" } }

function widget:Draw()
	local plain = self.images.plain
	self:DrawImage(plain, 400, 20)                                        -- raw: from the game's memory
	self:DrawImage(plain, 420, 20, nil, nil, { frame = 2 })               -- packed and layered: kept once drawn
	self:DrawImage(plain, 440, 20, nil, nil, { frame = 3 })
	self:DrawImage(plain, 460, 20, 12, 9)
	self:DrawImage(self.images.move, 500, 20)                             -- two sprites share this one, so TA's loader spoils it
end
