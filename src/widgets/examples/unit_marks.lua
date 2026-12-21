-- Marks on the map: a ring, the health and the weapon's range of the unit under the pointer.
local look = TA.Include("widgets/common/look.lua")

local widget = TA.Widget{
	name = "Unit marks",
	description = "A ring, the health and the weapon's range around the unit under the pointer.",
	author = "TADR",
	enabled = false,
	refresh = 0,            -- every frame, to stay on the unit while the map scrolls
	layer = -10,            -- under the other widgets
}

local RANGE = TA.Color(255, 96, 64, 0.6)

function widget:Draw()
	local unit = TA.UnitUnderMouse()
	if not unit then return end
	local x, y, w, h = TA.UnitArea(unit)
	if not x then return end        -- the megamap is open
	local middleX, middleY, size = x + w / 2, y + h / 2, math.max(w, h)
	TA.DrawCircle(middleX, middleY, size * 0.7 + 4, unit.mine and look.good or look.bad, 2)
	if unit.health then
		local part = unit.maxHealth > 0 and unit.health / unit.maxHealth or 0
		look.Bar(x, middleY + size * 0.7 + 10, w, 5, part, look.Health(part))
	end
	local info = unit.name and TA.UnitInfo(unit.name)
	if info and info.range > 0 then
		TA.DrawCircle(middleX, middleY, info.range / TA.Scale(), RANGE, 1)     -- TA.Scale: a range is in map pixels
	end
end
