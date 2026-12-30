-- What stays inside its count of instructions and is slow all the same: each call is ended by the count, as
-- what one instruction does in C counts by its size; and a call only the clock finds slow runs to its end.
local script = Game.UnitScript{ weapons = { { turret = "turret" } } }
local turret = Game.Pieces("turret")
local function text(n) return ("x"):rep(n) end
local slow = {                                                  -- instructions that each work on megabytes, for ever
	[26] = function() local s = text(3000000) while true do s:reverse() end end,
	[27] = function() local s = text(3000000) while true do local _ = s:rep(2) end end,
	[28] = function() local s = text(3000000) while true do local _ = s .. "y" end end,
	[29] = function() local t = { text(2000000), text(2000000) } while true do table.concat(t) end end,
	[30] = function() local s, o = text(3000000), text(2999999) .. "y" while true do local _ = s < o end end,
	[31] = function() local s = text(3000000) while true do s:find("y", 1, true) end end,
	[32] = function() local t = {} for i = 1, 100000 do t[i] = i end while true do table.insert(t, 1, 0); t[#t] = nil end end,
	[33] = function() while true do local t = {} for i = 1, 300000 do t[i] = i end end end,
}
local flips, deep = 0, false
local function busy() local x = 0 for i = 1, 50 do x = x + i end return x end
function script:Activate()                                      -- the game starts these from inside SetOn, on the owner's machine
	if deep then                                                -- inside the call, and entering the game again for ever
		deep = false
		while true do self:SetOn(false); self:SetOn(true) end
	end
	busy()
	print("stall activated")
end
function script:Deactivate() busy() end
function script:Create() self:Start(function() while true do self:Sleep(0); print("stall alive") end end) end
function script:Aim(weapon, heading)
	if heading > 172 then self:Turn(turret, "y", 5) return true end      -- the game takes a second over it
	if heading > 167.5 then                                     -- a switch thrown for ever: where it ends must not depend on Activate
		flips, deep = 0, heading > 170.5
		while true do self:SetOn(true); self:SetOn(false); flips = flips + 1 end
	end
	if heading > 166.5 then                                     -- lines written between throws: the 200 are the call's own
		for i = 1, 300 do print("stall line", i); self:SetOn(i % 2 == 1) end
	end
	if flips > 0 then print("stall flips", flips); flips = 0 end
	if heading > 125 then slow[math.floor(heading / 5 + 0.5)]() end
	if heading > 80 then return #("x"):rep(9000000) end         -- one text over 8 MB
	if heading > 40 then                                        -- one sort of many
		local t = {}
		for i = 1, 20000 do t[i] = (i * 7919) % 10007 end
		table.sort(t)
	end
	local t = { 5, 3, 9, 1 }
	table.sort(t, function(a, b) return a > b end)
	print("stall sorted", table.concat(t, " "), #("x"):rep(8000000))
	return true
end
