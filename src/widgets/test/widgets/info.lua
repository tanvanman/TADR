-- Game.UnitInfo, on the units of host_test.c: by name, by name and filter, and all that fit a filter.
local widget = Game.Widget{ name = "Unit info", enabled = true }

local function Names(filter, sort)
	local names = {}
	for i, t in ipairs(Game.UnitInfo(filter, sort)) do names[i] = t.name end
	return table.concat(names, " ")
end

local function Is(wanted, filter, sort)
	local got = Names(filter, sort)
	assert(got == wanted, ("wanted %s, got %s"):format(wanted, got))
	-- one unit at a time must agree
	for _, t in ipairs(Game.UnitInfo({})) do
		local info = Game.UnitInfo(t.name:lower(), filter)
		assert((info ~= nil) == ((" " .. wanted .. " "):find(" " .. t.name .. " ", 1, true) ~= nil), t.name)
		assert(not info or info.name == t.name and info.metal == t.metal, t.name)
	end
end

local function Refuses(words, filter, sort)
	local ok, why = pcall(Game.UnitInfo, filter, sort)
	assert(not ok and why:find(words, 1, true), words .. " / " .. tostring(why))
end

function widget:Draw()
	local unit = Game.mouse.unit
	local x, y, w, h = unit:ScreenArea()
	assert(x == 300 and y == 200 and w == 96 and h == 96)
	for _, wrong in ipairs{ { {} }, { 7 }, { { id = 7 } }, { Game.me } } do assert(not pcall(unit.ScreenArea, wrong[1])) end
	local f = Game.mouse.feature
	assert(f.name == "ARMPW_DEAD" and f.title == "Peewee Wreckage" and f.reclaimable and f.metal == 34 and f.energy == 0)
	assert(not pcall(self.DrawCircle, self, 5, 5, -1, 0))
end

function widget:Activate()
	Is("ARMLAB ARMPW ARMBRTHA CORAK ARMFIG CORINT", {})
	Is("ARMFIG", { flies = true })
	Is("ARMLAB ARMPW ARMBRTHA CORAK CORINT", { flies = false })
	Is("ARMLAB ARMPW ARMBRTHA ARMFIG", { side = "ARM" })
	Is("ARMLAB ARMPW ARMBRTHA CORAK ARMFIG CORINT", { side = { "arm", "Core" } })
	Is("ARMPW", { name = "armpw" })
	Is("ARMBRTHA ARMFIG CORINT", { range = { min = 600 } })
	Is("ARMPW CORAK ARMFIG", { range = { min = 1, max = 600 } })
	Is("ARMPW CORAK", { metal = 53 })
	Is("ARMPW CORAK ARMFIG", { metal = { 53, 121 } })
	Is("CORINT", { side = "CORE", mobile = false, range = { min = 1000 } })
	Is("ARMLAB ARMFIG", { any = { { flies = true }, { builds = true } } })
	Is("ARMPW ARMBRTHA CORAK CORINT", { none = { { flies = true }, { builds = true } } })
	Is("CORAK", { none = { { side = "ARM" }, { any = { { range = { min = 1000 } } } } } })
	Is("", { any = {} })
	Is("ARMLAB ARMPW ARMBRTHA CORAK ARMFIG CORINT", { none = {} })
	Is("ARMPW", { builtBy = "armlab" })
	Is("ARMPW", { builtBy = { "CORLAB", "ARMLAB" } })
	Is("ARMLAB", { canBuild = "ARMPW" })
	Is("ARMLAB", { makes = { min = 1 } })
	Is("", { builtBy = "NOSUCH" })
	Is("ARMPW CORAK", { test = function(t) return t.metal < 60 end })
	assert(Game.UnitInfo("NOSUCH") == nil and Game.UnitInfo("NOSUCH", {}) == nil, "a unit there is not")
	assert(Game.UnitInfo("armpw").name == "ARMPW" and Game.UnitInfo("ARMPW", nil).metal == 53, "by name")
	assert(select("#", Game.UnitInfo("ARMPW", { flies = true })) == 0, "nothing, not false")
	assert(#Game.UnitInfo({ flies = true, mobile = false }) == 0, "an empty list")
	for _, wrong in ipairs({ { nil }, { 5, "x" }, { true }, { "ARMPW", "-range" }, { "ARMPW", true }, { {}, {} }, { "ARMPW", { rnage = 1 } } }) do
		assert(not pcall(Game.UnitInfo, wrong[1], wrong[2]), "a wrong kind of argument")
	end

	assert(Names({ armed = true }, "range") == "ARMPW CORAK ARMFIG ARMBRTHA CORINT", "lowest first")
	assert(Names({ armed = true }, "-range") == "CORINT ARMBRTHA ARMFIG CORAK ARMPW", "highest first")
	assert(Names({ armed = true }, "metal") == "ARMPW CORAK ARMFIG ARMBRTHA CORINT", "equal ones stay in order")
	assert(Names({ armed = true }, "-metal") == "CORINT ARMBRTHA ARMFIG ARMPW CORAK", "also from the highest")
	assert(Names({}, "name") == "ARMBRTHA ARMFIG ARMLAB ARMPW CORAK CORINT", "by text")
	assert(Game.UnitInfo({ builds = true })[1].makes == 1, "makes")

	-- a mistake shows even when no unit gets as far as it
	local rest = { flies = true, hovers = true }
	for words, wrong in pairs({
		["no \"rnage\""] = { rnage = { min = 1 } }, ["flies is true or false"] = { flies = 1 }, ["range is a number"] = { range = "far" },
		["metal is a number"] = { metal = { mn = 1 } }, ["side is a text"] = { side = 5 }, ["test is a function"] = { test = true },
		["any is a list of filters"] = { any = { flies = true } }, ["none is a list of filters"] = { none = { true } },
		["builtBy is a text"] = { builtBy = { { "ARMLAB" } } }, ["a filter is a table"] = { "flies" },
		["no \"deep\""] = { any = { {}, { none = { { deep = 1 } } } } } }) do
		Refuses(words, wrong)
		rest.any = { wrong }
		Refuses(words, rest)
	end
	Refuses("no \"-x\"", {}, "--x")
	local circle = {}
	circle.any = { circle }
	Refuses("more than 8", circle)
	Refuses("from the test", { test = function() error("from the test") end })
	assert(Game.UnitInfo("ARMPW") == Game.UnitInfo("armpw") and Game.UnitInfo("ARMPW").image == nil, "one table a unit type")
	assert(Game.WeaponInfo("lightlaser").range == 180 and Game.WeaponInfo("NOSUCH") == nil, "a weapon's facts")
	assert(not pcall(self.Save, self, "Enabled", 1), "the HUD settings' own name")
	self.good = true
end

function widget:Draw() assert(self.good, "Activate") end
