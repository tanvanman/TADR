-- A drone for the drone checks: a gunship's model that aims and fires by itself.
local script = Game.UnitScript{}
local flare1a, flare2a = Game.Pieces("flare1a", "flare2a")

function script:Create() self.shots = 0 end
function script:Aim() return true end
function script:Fire() self.shots = self.shots + 1 end
function script:FireFrom() return self.shots % 2 == 0 and flare1a or flare2a end
function script:AimFrom() return flare1a end
return script
