-- TA.DrawPanel and TA.DrawCircle, run on its own by host_test.py, which looks at the pixels. nine.png is 12 x 12: red
-- corners of 4 with one white pixel, edges half green and half black, a blue middle.
local widget = TA.Widget{ name = "Panels", enabled = true, images = { nine = "widgets/images/nine.png" } }

function widget:Draw()
	local nine = self.images.nine
	TA.DrawPanel(nine, 0, 0, 100, 60, { border = 4 })
	TA.DrawPanel(nine, 120, 0, 100, 60, { border = 4, tile = true })
	TA.DrawPanel(nine, 240, 0, 100, 60, { border = { 4, 4, 4, 4 }, tile = true, scale = 2 })
	TA.DrawPanel(nine, 360, 0, 6, 60, { border = 4 })           -- no room for both borders
	TA.DrawPanel(nine, 380, 0, 100, 60, { border = { 4, 0, 4, 0 } })
	TA.DrawPanel(nine, 500, 0, 100, 60)                         -- a third of it each
	TA.DrawPanel(nine, 620, 0, 100, 60, { border = 4, opacity = 0 })
	TA.DrawPanel(nine, 1000, 590, 100, 60, { border = 4, tile = true })
	TA.DrawCircle(100, 300, 20, 0xFF0000)
	TA.DrawCircle(200, 300, 20, 0xFF0000, 4)
	TA.DrawCircle(300, 300, 0, 0xFF0000)                        -- one pixel
	TA.DrawCircle(512, 300, 900, 0x00FF00, 10)                  -- all off the screen
	TA.DrawCircle(700, -5000, 5400, 0x0000FF, 4)                -- a little of a very large one
	assert(not pcall(TA.DrawPanel, nine, 0, 0, 50, 50, { border = 6 }), "borders that leave nothing")
	assert(not pcall(TA.DrawPanel, nine, 0, 0, 50, 50, { border = { 1, 2, 3 } }), "three borders")
	assert(not pcall(TA.DrawPanel, TA.MinimapImage(), 0, 0, 50, 50), "the minimap")
end
