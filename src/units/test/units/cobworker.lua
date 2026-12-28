-- A port that kept COB's names for the rest of what the game calls.
local script = Game.UnitScript{}
local base, pad1, pad2, nano, link = Game.Pieces("base", "pad1", "pad2", "nano", "link")
local log = {}
function script:MoveRate2() log[#log + 1] = "rate2" end
function script:setSFXoccupy(n) log[#log + 1] = "occupy " .. n end
function script:SetDirection(n) log[#log + 1] = "direction " .. n end
function script:SetSpeed(n) log[#log + 1] = "speed " .. n end
function script:TakeDamage(percent) log[#log + 1] = "damage " .. percent end
function script:TransportPickup(passenger) log[#log + 1] = "pickup " .. passenger.id end
function script:QueryNanoPiece() return nano end
function script:QueryBuildInfo() return pad2 end
function script:QueryTransport() return link end
function script:QueryLandingPad() return pad2, pad1 end
function script:Activate() print("cobworker", table.concat(log, ", ")) end
