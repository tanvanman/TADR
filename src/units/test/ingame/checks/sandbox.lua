-- seconds: 3
-- What a unit script cannot reach, and what stays its own.
local check = TA.Include("scripts/zchecklib.lua")
local script = TA.UnitScript{}
ZK_LEAK = "sandbox"        -- a global of this file: neighbour.lua must not see it

function script:Create()
	for _, name in ipairs{ "io", "os", "debug", "package", "require", "dofile", "loadfile", "load", "loadstring", "module",
			"jit", "ffi", "newproxy", "collectgarbage" } do
		check.eq("there is no " .. name, _G[name], nil)
	end
	check.eq("there is no string.dump", string.dump, nil)
	check.ok("the usual tables are there", type(math.floor) == "function" and type(string.format) == "function"
		and type(table.concat) == "function" and type(bit.band) == "function" and type(coroutine.create) == "function")
	check.fails("a file outside scripts/ cannot be included", nil, TA.Include, "../totala.ini")
	check.eq("a global is the file's own", ZK_LEAK, "sandbox")
	self.mine = 7
	self:Start(function(unit) unit.seen = unit.mine end)
	TA.Sleep(0.1)
	check.eq("what a unit keeps in self, its threads share", self.seen, 7)
	check.ok("self does not hold the script's functions, it finds them", rawget(self, "Create") == nil and self.Create == script.Create)
	TA.Sleep(1)
	check.eq("and another file's global never shows", ZK_NEIGHBOUR, nil)
	check.done()
end
