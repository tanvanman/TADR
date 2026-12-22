-- Colours and small helpers the example widgets share. TA.Include("widgets/common/look.lua")
-- gives this table; only files directly in widgets/ are widgets of their own.
local look = {
	back = TA.Color(10, 13, 17, 0.72),
	edge = 0x3D4A57,
	text = 0xE6EAEE,
	dim = 0x95A1AD,
	accent = 0x4FA3DC,
	metal = 0xB9C6D6,
	energy = 0xF2C94C,
	good = 0x6FCF6F,
	bad = 0xE56B5D,
}

-- A see-through panel. The map under it takes no clicks.
function look.Panel(x, y, w, h)
	TA.DrawBox(x, y, w, h, look.back)
	TA.DrawBox(x, y, w, h, look.edge, 1)
	TA.CoverArea(x, y, w, h)
end

-- The part of the screen TA's own parts leave free: x, y, w, h.
function look.Free()
	local w, h = TA.ScreenSize()
	local x, y, bottom = 0, 0, h
	local _, top, _, topH = TA.OriginalArea("topbar")
	if top then y = top + topH end
	local _, info = TA.OriginalArea("bottombar")
	if info then bottom = info end
	local _, _, panelW = TA.OriginalArea("sidepanel")
	if panelW then x = panelW end
	return x, y, w - x, bottom - y
end

function look.Bar(x, y, w, h, part, color)
	TA.DrawBox(x, y, w, h, 0x1A2027)
	TA.DrawBox(x, y, math.floor(w * math.max(0, math.min(part, 1)) + 0.5), h, color)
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
