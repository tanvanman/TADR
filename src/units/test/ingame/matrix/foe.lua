-- The enemy of the matrix: it holds its fire but for the turret its script finds, once finished, or, where a
-- blast beside the host is asked for, the ground just off the host's side.
local script = TA.UnitScript{}
local flare, turret = TA.Pieces("flare", "turret")
local WHAT, HOST, GUN = "@WHAT@", "@SELF@", "@GUN@"
local OFF = @OFF@                               -- map pixels from the host's middle: past its side

function script:Create()
	local w = self.weapons[1]
	local since                                 -- a turret that is to be paralysed first shows that it shoots
	while true do
		local gun, host
		for _, foe in ipairs(self:Enemies(500)) do
			if foe.name == GUN then gun = foe.health == foe.maxHealth and foe or nil elseif foe.name == HOST then host = foe end
		end
		if not gun then since = nil elseif not since then since = TA.GameTime() end
		if gun and host and WHAT == "beside" then
			local x, _, z = host:Position()
			local mx, _, mz = self:Position()
			local d = math.sqrt((mx - x) ^ 2 + (mz - z) ^ 2)
			w:SetTarget(x + (mx - x) * OFF / d, z + (mz - z) * OFF / d)
		elseif gun and WHAT ~= "beside" and (WHAT ~= "paralyser" or TA.GameTime() > since + 5 and TA.GameTime() > (self.fired or -9) + 9) then
			w:SetTarget(gun)
		else
			w:ClearTarget()
		end
		TA.Sleep(0.2)
	end
end

-- One hit of a paralyser is enough: more add up, and the host builds nothing for minutes.
function script:Fire() self.fired = TA.GameTime() end
function script:Aim(weapon, heading)
	self:Restart(weapon)
	self:Turn(turret, "y", heading, 600)
	self:WaitTurn(turret, "y")
	return true
end
function script:FireFrom() return flare end
function script:AimFrom() return turret end
return script
