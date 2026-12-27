-- What is under the pointer: a unit, a wreck or tree, or something that can be built; else what is selected.
local look = TA.Include("widgets/common/look.lua")

local widget = TA.Widget{
	name = "Unit info",
	description = "The unit or build button under the pointer, or what is selected.",
	author = "TADR",
	replaces = "bottombar",
	enabled = false,
	refresh = 0.05,
}

local W, H, PAD, PICTURE = 380, 80, 8, 64
local title = { size = 16, bold = true, shadow = true, color = look.text }
local line = { size = 13, shadow = true, color = look.dim }
local right = { size = 13, shadow = true, align = "right", color = look.dim }

local function Frame(self, picture)
	local x, y = self.x, self.y
	look.Panel(x, y, W, H)
	if picture then
		TA.DrawImage(picture, x + PAD, y + PAD, PICTURE, PICTURE)
		return x + PAD + PICTURE + 10, y + PAD
	end
	return x + PAD + 4, y + PAD
end

local function Pair(style, x, y, label, a, b, colorA, colorB)
	style.color = look.dim
	TA.DrawText(label, x, y, style)
	x = x + TA.TextSize(label .. " ", style)
	style.color = colorA
	TA.DrawText(a, x, y, style)
	x = x + TA.TextSize(a .. "  ", style)
	if b then
		style.color = colorB
		TA.DrawText(b, x, y, style)
		x = x + TA.TextSize(b .. "  ", style)
	end
	style.color = look.dim
	return x + 8
end

local function Info(self, t)
	local x, y = Frame(self, TA.UnitImage(t.name))
	TA.DrawText(t.title or t.name, x, y, title)
	local at = Pair(line, x, y + 22, "Metal", look.Short(t.metal), nil, look.metal)
	at = Pair(line, at, y + 22, "Energy", look.Short(t.energy), nil, look.energy)
	Pair(line, at, y + 22, "Health", look.Short(t.health), nil, look.good)
	TA.DrawText(t.description or "", x, y + 42, line)
end

local function Unit(self, u)
	local x, y = Frame(self, u.name and TA.UnitImage(u.name))
	local w = self.x + W - PAD - x
	TA.DrawText(u.title or "", x, y, title)
	if not u.mine and u.owner then
		TA.DrawText(u.owner, self.x + W - PAD, y + 2, right)
	elseif u.kills and u.kills > 0 then
		TA.DrawText(u.kills == 1 and "1 kill" or u.kills .. " kills", self.x + W - PAD, y + 2, right)
	end
	if u.health then
		local part = u.maxHealth > 0 and u.health / u.maxHealth or 0
		look.Bar(x, y + 25, w - 90, 8, part, look.Health(part))
		TA.DrawText(("%d / %d"):format(u.health, u.maxHealth), self.x + W - PAD, y + 21, right)
	end
	if u.building then
		local t = TA.UnitInfo(u.building)
		TA.DrawText(("Building %s, %d%%"):format(t and t.title or u.building, (u.buildDone or 0) * 100), x, y + 42, line)
	elseif u.metalMake then
		local at = Pair(line, x, y + 42, "Metal", "+" .. look.Short(u.metalMake), "-" .. look.Short(u.metalUse), look.good, look.bad)
		Pair(line, at, y + 42, "Energy", "+" .. look.Short(u.energyMake), "-" .. look.Short(u.energyUse), look.good, look.bad)
	end
end

local function Feature(self, f)
	local x, y = Frame(self)
	TA.DrawText(f.title or f.name or "", x, y, title)
	local at = x
	if (f.metal or 0) > 0 then at = Pair(line, at, y + 22, "Metal", look.Short(f.metal), nil, look.metal) end
	if (f.energy or 0) > 0 then Pair(line, at, y + 22, "Energy", look.Short(f.energy), nil, look.energy) end
end

local function Group(self, units)
	local x, y = Frame(self)
	local health, most, kinds, names = 0, 0, {}, {}
	for _, u in ipairs(units) do
		health, most = health + (u.health or 0), most + (u.maxHealth or 0)
		local name = u.title or "?"
		if not kinds[name] then names[#names + 1] = name end
		kinds[name] = (kinds[name] or 0) + 1
	end
	table.sort(names, function(a, b)
		return kinds[a] > kinds[b] or (kinds[a] == kinds[b] and a < b)
	end)
	TA.DrawText(#units .. " units", x, y, title)
	local part = most > 0 and health / most or 0
	look.Bar(x, y + 25, W - 2 * PAD - 8, 8, part, look.Health(part))
	local text = {}
	for i = 1, math.min(#names, 4) do text[i] = kinds[names[i]] .. " " .. names[i] end
	TA.DrawText(table.concat(text, ", ") .. (#names > 4 and ", ..." or ""), x, y + 42, line)
end

function widget:Resize(w, h)
	self.x, self.y = math.floor((w - W) / 2), h - H - 8
end

function widget:Draw()
	local b = TA.ButtonUnderMouse()
	local t = b and b.unit and TA.UnitInfo(b.unit)
	if t then return Info(self, t) end
	if b and b.help then
		local x, y = Frame(self)
		return TA.DrawText(b.help, x, y, line)
	end
	local u = TA.UnitUnderMouse()
	if u then return Unit(self, u) end
	local f = TA.FeatureUnderMouse()
	if f then return Feature(self, f) end
	local units = TA.SelectedUnits()
	if #units == 1 then return Unit(self, units[1]) end
	if #units > 1 then return Group(self, units) end
end
