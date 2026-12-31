local w = Game.Widget{ name = "Good one", layer = 5, refresh = 0.1 }
function w:Activate() self.x, self.y = self.saved.x or 20, self.saved.y or 20; self.n = 0 end
function w:Update(dt) self.n = self.n + dt end
function w:Draw()
	local W, H = Game.screen.w, Game.screen.h
	self:DrawBox(self.x, self.y, 260, 120, Game.Color(0, 0, 0, 0.6))
	self:DrawBox(self.x, self.y, 260, 120, 0x33CCFF, 2)
	self:DrawText("Héllo wörld — 12:34", self.x + 10, self.y + 10, { size = 22, bold = true, shadow = true })
	self:DrawText("centred", self.x + 130, self.y + 50, { align = "center", color = 0xFFCC00 })
	self:DrawImage(Game.MapImage(), 400, 20, 252, 200)
	self:DrawCameraBox(400, 20, 252, 200)
	self:PlaceMinimap(400, 20, 252, 200)
	self:Cover(640, 208, 12, 12)          -- a grip on the minimap's corner: its clicks are the widget's
	self:Cover(self.x, self.y, 260, 120)
	local x = 20
	for _, b in ipairs(Game.PanelButtons()) do
		self:DrawImage(b.image, x, 300, b.w, b.h)
		self:PlaceButton(b, x, 300, b.w, b.h)
		x = x + 70
	end
	self:DrawLine(0, H - 1, W, H - 100, 0xFF0000)
end
function w:MouseDown(x, y) return Game.Inside(x, y, self.x, self.y, 260, 120) or Game.Inside(x, y, 640, 208, 12, 12) end
function w:MouseMove(x, y) self.x, self.y = x, y; self:Save("x", x); self:Save("y", y) end
function w:KeyDown(key) if key == "Q" then Game.PanelButtons()[2]:Press(); print(pcall(function() Game.PanelButtons()[2]:Press() end)); return true end end
