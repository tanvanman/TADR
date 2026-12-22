-- seconds: 3
-- The other side of sandbox.lua: each file has its own globals, and TA is not for writing.
local check = TA.Include("scripts/zchecklib.lua")
local script = TA.UnitScript{}
ZK_NEIGHBOUR = "neighbour"

function script:Create()
	TA.Sleep(1)
	check.eq("another file's global never shows", ZK_LEAK, nil)
	check.eq("this file's does", ZK_NEIGHBOUR, "neighbour")
	local low, high, whole = 100, -100, true
	for _ = 1, 400 do
		local n = TA.Random(-3, 3)
		low, high, whole = math.min(low, n), math.max(high, n), whole and n == math.floor(n)
	end
	check.ok("TA.Random gives whole numbers from the first to the second, both reached", low == -3 and high == 3 and whole, low .. " to " .. high)
	check.eq("TA.Random of one number is that number", TA.Random(5, 5), 5)
	check.fails("the low number comes first", nil, TA.Random, 5, 1)
	local t = TA.GameTime()
	check.ok("TA.GameTime is seconds of play", type(t) == "number" and t > 0)
	check.done()
end
