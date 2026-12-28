-- What stays inside its count of instructions and is slow all the same: each is ended, the first by the clock.
local script = Game.UnitScript{ weapons = { { turret = "turret" } } }
function script:Create() self:Start(function() while true do self:Sleep(0); print("stall alive") end end) end
function script:Aim(weapon, heading)
	if heading > 120 then                                       -- instructions that each work on megabytes
		local text = ("x"):rep(3000000)
		while true do text:reverse() end
	end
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
