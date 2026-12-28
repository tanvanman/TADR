-- Its unit is taken away in the middle of a call.
local script = Game.UnitScript{}
local base = Game.Pieces("base")
function script:Activate()
	self:Emit(base, "smoke")      -- the test's game destroys the unit here
	self:Hide(base)
end
