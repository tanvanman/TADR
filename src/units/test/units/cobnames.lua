-- A port that kept COB's names for its weapon.
local script = Game.UnitScript{}
local base, flare = Game.Pieces("base", "flare")
function script:AimPrimary(heading, pitch) self.aimed = heading; return 1 end
function script:FirePrimary() self.fired = true end
function script:QueryPrimary() return flare end
function script:AimFromPrimary() return base end
function script:AimSecondary(heading, pitch) return 0 end        -- COB's "not yet"
function script:Activate() print("cob", self.aimed, self.fired) end
