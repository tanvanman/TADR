-- Every kind of mistake a callback can make. The unit, and the game, go on.
local script = Game.UnitScript{}
local base = Game.Pieces("base")
local other
function script:Create()
	self.alive = 0
	self:Start(self.Alive)
end
function script:Alive()
	while true do self.alive = self.alive + 1; self:Sleep(0) end
end
function script:Aim(weapon, heading)
	if heading > 100 then local t = nil; return t.field end     -- an error in a thread
	if heading > 50 then while true do end end                 -- never waits
	if heading > 20 then while true do pcall(function() while true do end end) end end   -- hides it in pcall
	if heading > 10 then local t = {}; for i = 1, 1e9 do t[i] = string.rep("x", 8000000 - i) end end   -- eats memory, 8 MB at a time
	return true
end
function script:FireFrom(weapon) self:Sleep(1); return base end  -- must answer at once
function script:AimFrom(weapon) return "turret" end            -- not a piece
function script:SweetSpot() error("no sweet spot") end
function script:Killed(severity) return {} end
function script:Fire(weapon)                                    -- 64 threads, and no more
	local n = 0
	for i = 1, 100 do if self:Start(self.Alive) then n = n + 1 end end
	self.started = n
end
function script:Activate() print("faulty", self.alive > 0, self.started) end
function script:Deactivate()
	self:Turn(base, "w", 1)
end
function script:StartMoving() self:Turn(base, "x", 0/0) end
function script:StopMoving() stash = self end                  -- a global: this file's own
function script:TargetLost() self:Sleep(0); coroutine.wrap(function() self:Sleep(1) end)() end
function script:Rocked() self:Turn(base, "x", 10, { time = 1, ease = function() self:Turn(base, "y", 1) end }) end
function script:Hit() self:Turn(base, "x", 10, { time = 1, ease = function() return "soon" end }) end
