-- What a script that means harm, or a very unlucky one, can try. Each is an error; the unit goes on.
local script = TA.UnitScript{ weapons = { { turret = "turret" } } }
local base = TA.Pieces("base")
local loaded = pcall(TA.Random, 1, 6)                           -- the game's draw, while the file loads
local con, why1 = pcall(TA.Include, "scripts/con")              -- a device, not a file
local com, why2 = pcall(TA.Include, "scripts/common/com1.lua")
local deepest = 0
function script:Create()
	self.alive = 0
	self:Start(self.Alive)
end
function script:Alive()
	while true do self.alive = self.alive + 1; TA.Sleep(0) end
end
function script:Other() self.other = (self.other or 0) + 1; TA.Sleep(0); self.other = self.other + 1 end
function script:Aim(weapon, heading)
	if heading > 160 then                                       -- a sleep that cannot happen, caught, then its own thread stopped
		local caught = pcall(string.gsub, "x", "x", function() TA.Sleep(1) end)
		self:Stop(coroutine.running())
		self:Start(self.Other)
		local t = {}
		coroutine.wrap(function() for i = 1, 20000 do t[i % 64] = { i } end end)()
		print("hostile gsub", caught)
		return true
	end
	if heading > 140 then                                       -- a thread of the unit, run by the script
		local thread = self:Start(function() end, function() coroutine.yield() end)
		print("hostile resume", pcall(coroutine.resume, thread))
		local sleeper = self:Start(function() TA.Sleep(5) end)
		TA.Sleep(0)
		print("hostile resume2", pcall(coroutine.resume, sleeper))
		print("hostile wrap", pcall(coroutine.wrap, sleeper))
		return true
	end
	if heading > 120 then                                       -- the budget's error, handled for ever
		xpcall(function() while true do end end, function() while true do end end)
	end
	if heading > 100 then                                       -- deeper and deeper, through coroutines
		local function f() deepest = deepest + 1; coroutine.wrap(f)() end
		f()
	end
	if heading > 80 then                                        -- and through gsub
		local function f() return (("x"):gsub("x", f)) end
		f()
	end
	if heading > 60 then for i = 1, 100000 do print("hostile flood", i) end end
	if heading > 40 then                                        -- xpcall as it is meant
		print("hostile xpcall", xpcall(function(a, b) return a + b end, print, 2, 3))
		print("hostile xpcall", xpcall(function() error("oops", 0) end, function(e) return "handled " .. e end))
	end
	local text, pattern = ("a"):rep(40) .. "b", ("a-"):rep(40) .. "c"
	if heading > 40 then return true end
	if heading > 20 then text:find(pattern)                     -- a pattern that tries every way to fail, for ever
	elseif heading > 15 then pcall(string.gsub, text, pattern, "")      -- so do the other three, and catching it does not help
	elseif heading > 10 then for found in text:gmatch(pattern) do end
	elseif heading > 5 then text:match(pattern) end
	print("hostile pattern", ("x"):rep(50000):find("^x*()$"))
	print("hostile pattern", ("12 ab 3 c 45 def"):match(("(%d+) (%a+)"):rep(3, " ")))
	return true
end
function script:Fire(weapon)                                    -- a weapon's entry that answers by a function of the script's
	setmetatable(self.weapons[1], { __index = function() while true do end end })
	self.weapons[1].turret = nil
end
function script:Activate() print("hostile", self.alive, self.other, loaded) end
function script:Rock() self:Move(base, "y", -7000); self:Move(base, "y", 7000, { time = 1 }) end
function script:Deactivate() print("hostile include", con, why1, com, why2, "depth", deepest) end
