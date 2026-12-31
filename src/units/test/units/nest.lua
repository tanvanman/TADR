-- Calls made inside a call, three deep, as the Create the game runs inside self:Build or self:Become would be:
-- they share one count among them, so once one has spent it every later one ends at its first instructions.
local script = Game.UnitScript{ weapons = { { turret = "turret" } } }
local entered, inA = 0, false
function script:Activate()                                      -- the test's SET runs it at once, as the game runs Create inside self:Build
	entered = entered + 1
	inA = true
	self:SetOn(false)                                           -- and Deactivate at once, inside this one (the game's SET queues both)
	inA = false
	while true do end
end
function script:Deactivate() if inA then while true do end end end
function script:Aim(weapon, heading)
	entered = 0
	for _ = 1, 20 do self:SetOn(true); self:SetOn(false) end
	print("nest done", entered)
	return true
end
return script
