-- Colours and small helpers the example widgets share. Game.Include("widgets/common/look.lua")
-- gives this table; only files directly in widgets/ are widgets of their own.
local look = {
	back = Game.Color(10, 13, 17, 0.72),
	edge = 0x3D4A57,
	text = 0xE6EAEE,
	dim = 0x95A1AD,
	accent = 0x4FA3DC,
	metal = 0xB9C6D6,
	energy = 0xF2C94C,
	good = 0x6FCF6F,
	bad = 0xE56B5D,
}

-- A see-through panel. The map under it takes no clicks. widget: the one that draws it.
function look.Panel(widget, x, y, w, h)
	widget:DrawBox(x, y, w, h, look.back)
	widget:DrawBox(x, y, w, h, look.edge, 1)
	widget:Cover(x, y, w, h)
end

-- The part of the screen TA's own parts leave free: x, y, w, h.
function look.Free()
	local w, h = Game.screen.w, Game.screen.h
	local x, y, bottom = 0, 0, h
	local top, info, panel = Game.Part("topbar"), Game.Part("bottombar"), Game.Part("sidepanel")
	if top and top.original then y = top.original.y + top.original.h end
	if info and info.original then bottom = info.original.y end
	if panel and panel.original then x = panel.original.w end
	return x, y, w - x, bottom - y
end

function look.Bar(widget, x, y, w, h, part, color)
	widget:DrawBox(x, y, w, h, 0x1A2027)
	widget:DrawBox(x, y, math.floor(w * math.max(0, math.min(part, 1)) + 0.5), h, color)
end

-- 950, 12.4k, 3.1M
function look.Short(n)
	local a = math.abs(n)
	if a >= 1e6 then return ("%.1fM"):format(n / 1e6) end
	if a >= 1e4 then return ("%.1fk"):format(n / 1e3) end
	if a >= 100 or n == math.floor(n) then return ("%d"):format(n) end
	return ("%.1f"):format(n)
end

-- green, yellow, red
function look.Health(part)
	return part > 0.66 and look.good or part > 0.33 and look.energy or look.bad
end

return look
