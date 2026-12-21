-- TA's own art in a widget: a piece of a PCX picture as metal, sprites out of GAF files as buttons, the game's
-- letters, and a moving explosion. A mod with its own files of these names shows its own art here.
local look = TA.Include("widgets/common/look.lua")

local BUTTONS = { "stop", "move", "attack" }
-- the sheet has one tile of metal, and flat colour around it
local METAL = { border = 0, tile = true, part = { 126, 40, 128, 32 } }
local TITLE = { font = "ta", color = look.energy, shadow = true, enlarge = "sharp" }
local W, H = 206, 96

local widget = TA.Widget{
	name = "Game art",
	description = "An example: a window made of TA's own pictures and letters.",
	author = "TADR",
	enabled = false,
	images = {
		metal = "bitmaps/armguitoptile.pcx",
		stop = "anims/commongui.gaf:ARMSTOP",
		move = "anims/commongui.gaf:ARMMOVE",
		attack = "anims/commongui.gaf:ARMATTACK",
		pointer = "anims/cursors.gaf:cursormove",
		boom = "anims/fx.gaf:Explosion",
	},
	fonts = { ta = "fonts/armfont.fnt" },
}

function widget:Place()
	local x, y, w = look.Free()
	return x + math.floor((w - W) / 2), y + 60
end

function widget:Draw()
	local x, y = self:Place()
	TA.DrawPanel(self.images.metal, x, y, W, H, METAL)
	TA.DrawBox(x, y, W, H, look.edge, 1)
	TA.CoverArea(x, y, W, H)
	TA.DrawText("Total Annihilation", x + 10, y + 8, TITLE)
	TA.DrawAnimation(self.images.pointer, x + W - 22, y + 18)

	self.places = {}
	for i, name in ipairs(BUTTONS) do
		local image = self.images[name]
		local w, h, frames = TA.ImageSize(image)
		local bx, by = x + 10 + (i - 1) * 64, y + 44
		-- the second frame is the button pressed in
		TA.DrawImage(image, bx, by, w, h, { frame = self.held == name and frames > 1 and 2 or 1 })
		self.places[name] = { x = bx, y = by, w = w, h = h }
	end

	if self.began and not TA.DrawAnimation(self.images.boom, x + W / 2, y + H + 50, { time = TA.Time() - self.began, loop = false }) then
		self.began = nil
	end
end

function widget:MouseDown(x, y, button)
	for name, p in pairs(self.places or {}) do
		if button == "left" and TA.Inside(x, y, p.x, p.y, p.w, p.h) then
			self.held = name
			if name == "stop" then self.began = TA.Time() end
			return true
		end
	end
end

function widget:MouseUp()
	self.held = nil
end
