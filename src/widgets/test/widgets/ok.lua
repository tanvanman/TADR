local w = TA.Widget{ name = "Good one", layer = 5, refresh = 0.1 }
function w:Start() self.x, self.y = TA.Load("x", 20), TA.Load("y", 20); self.n = 0 end
function w:Update(dt) self.n = self.n + dt end
function w:Draw()
	local W, H = TA.ScreenSize()
	TA.DrawBox(self.x, self.y, 260, 120, TA.Color(0, 0, 0, 0.6))
	TA.DrawBox(self.x, self.y, 260, 120, 0x33CCFF, 2)
	TA.DrawText("Héllo wörld — 12:34", self.x + 10, self.y + 10, { size = 22, bold = true, shadow = true })
	TA.DrawText("centred", self.x + 130, self.y + 50, { align = "center", color = 0xFFCC00 })
	TA.DrawImage(TA.MinimapImage(), 400, 20, 252, 200)
	TA.DrawCameraBox(400, 20, 252, 200)
	TA.MinimapArea(400, 20, 252, 200)
	TA.CoverArea(self.x, self.y, 260, 120)
	local x = 20
	for _, b in ipairs(TA.PanelButtons()) do
		TA.DrawImage(TA.ButtonImage(b), x, 300, b.w, b.h)
		TA.ButtonArea(b, x, 300, b.w, b.h)
		x = x + 70
	end
	TA.DrawLine(0, H - 1, W, H - 100, 0xFF0000)
end
function w:MouseDown(x, y) return TA.Inside(x, y, self.x, self.y, 260, 120) end
function w:MouseMove(x, y) self.x, self.y = x, y; TA.Save("x", x); TA.Save("y", y) end
function w:KeyDown(key) if key == "Q" then TA.PressButton(TA.PanelButtons()[2]); print(pcall(TA.PressButton, TA.PanelButtons()[2])); return true end end
