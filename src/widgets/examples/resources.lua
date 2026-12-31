-- Metal and energy at the top of the screen: what is stored, what comes in and goes out, and how
-- long until the store is full or empty.
local look = Game.Include("widgets/common/look.lua")

local widget = Game.Widget{
	name = "Resource bar",
	description = "Metal and energy, with the time until full or empty.",
	author = "TADR",
	replaces = "topbar",
	enabled = false,
	refresh = 0.1,
}

local H, GAP = 40, 8
local name = { size = 13, bold = true, shadow = true }
local big = { size = 15, bold = true, shadow = true, color = look.text }
local small = { size = 12, shadow = true, color = look.dim }
local right = { size = 12, shadow = true, align = "right" }

local function Span(seconds)
	if seconds >= 600 then return nil end
	return ("%d:%02d"):format(seconds / 60, seconds % 60)
end

local function Resource(title, color, r, x, y, w)
	look.Panel(widget, x, y, w, H)
	name.color = color
	widget:DrawText(title, x + 8, y + 5, name)
	widget:DrawText(look.Short(math.floor(r.stored)), x + 70, y + 4, big)
	widget:DrawText("/ " .. look.Short(math.floor(r.storage)), x + 76 + Game.TextSize(look.Short(math.floor(r.stored)), big), y + 6, small)

	local income, use = r.income or 0, r.use or 0       -- not known yet in the first seconds of a network game
	local change = income - use
	right.color = look.good
	widget:DrawText("+" .. look.Short(income), x + w - 62, y + 5, right)
	right.color = look.bad
	widget:DrawText("-" .. look.Short(use), x + w - 8, y + 5, right)

	local part = r.storage > 0 and r.stored / r.storage or 0
	look.Bar(widget, x + 8, y + 24, w - 60, 8, part, color)
	local left = change < 0 and Span(r.stored / -change) or change > 0 and Span((r.storage - r.stored) / change)
	if left and (change < 0 or part < 0.999) then
		right.color = change < 0 and look.bad or look.dim
		widget:DrawText(left, x + w - 8, y + 22, right)
	elseif part >= 0.999 and change > 0 then
		right.color = look.energy
		widget:DrawText("full", x + w - 8, y + 22, right)
	end
end

function widget:Draw()
	local me = Game.me             -- nobody, for who watches a replay without a player picked
	if not me then return end
	local screenW = Game.screen.w
	local w = math.floor(math.max(230, math.min(screenW * 0.2, 340)))
	local x = math.floor((screenW - 2 * w - GAP) / 2)
	Resource("METAL", look.metal, me.metal, x, 6, w)
	Resource("ENERGY", look.energy, me.energy, x + w + GAP, 6, w)
end
