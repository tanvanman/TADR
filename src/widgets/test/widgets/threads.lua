local w = Game.Widget{ name = "Deep through coroutines" }
-- resume and not wrap: wrap puts a place before the error at every level, and the reason shown is cut
local function f()
	local ok, why = coroutine.resume(coroutine.create(f))
	if not ok then error(why, 0) end
end
function w:Update() f() end
