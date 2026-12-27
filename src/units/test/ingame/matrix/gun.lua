-- The turret of the matrix. It tells its host of every hit it takes. It never shoots, but where the
-- weapon is a paralyser: there it shoots at the ground without a pause, until it is paralysed.
local script = TA.UnitScript{}
local flare, turret = TA.Pieces("flare", "turret")

local function tell(self, what)
	local host = self:Host()
	if host then self:Send(host, what) end
end

function script:HitByWeapon() tell(self, "hit") end

function script:Mounted()
	while "@WHAT@" == "paralyser" do
		local x, _, z = self:Position()
		self.weapons[1]:SetTarget(x - 100, z)
		TA.Sleep(0.5)
	end
end

function script:Aim(weapon, heading)
	self:Restart(weapon)
	self:Turn(turret, "y", heading, 600)
	self:WaitTurn(turret, "y")
	return true
end
function script:Fire() tell(self, "shot") end
function script:FireFrom() return flare end
function script:AimFrom() return turret end
return script
