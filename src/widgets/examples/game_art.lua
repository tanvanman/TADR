-- TA's own art in a widget: a piece of a PCX picture as metal, sprites out of GAF files as buttons, the game's
-- letters, and a moving explosion. A mod with its own files of these names shows its own art here.
local look = Game.Include("widgets/common/look.lua")

local BUTTONS = { "stop", "move", "attack" }
-- the sheet has one tile of metal, and flat colour around it
local METAL = { border = 0, tile = true, part = { 126, 40, 128, 32 } }
local TITLE = { font = "ta", color = look.energy, shadow = true, enlarge = "sharp" }
local W, H = 206, 96

local widget = Game.Widget{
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
	self:DrawPanel(self.images.metal, x, y, W, H, METAL)
	self:DrawBox(x, y, W, H, look.edge, 1)
	self:Cover(x, y, W, H)
	self:DrawText("Total Annihilation", x + 10, y + 8, TITLE)
	self:DrawAnimation(self.images.pointer, x + W - 22, y + 18)

	self.places = {}
	for i, name in ipairs(BUTTONS) do
		local image = self.images[name]
		local w, h = image.w, image.h
		local bx, by = x + 10 + (i - 1) * 64, y + 44
		-- the second frame is the button pressed in
		self:DrawImage(self.held == name and image.frames > 1 and image:Frame(2) or image, bx, by)
		self.places[name] = { x = bx, y = by, w = w, h = h }
	end

	if self.began and not self:DrawAnimation(self.images.boom, x + W / 2, y + H + 50, { time = Game.screen.time - self.began, loop = false }) then
		self.began = nil
	end
end

function widget:MouseDown(x, y, button)
	for name, p in pairs(self.places or {}) do
		if button == "left" and Game.Inside(x, y, p.x, p.y, p.w, p.h) then
			self.held = name
			if name == "stop" then self.began = Game.screen.time end
			return true
		end
	end
end

function widget:MouseUp()
	self.held = nil
end
