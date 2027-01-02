-- A unit with three forms (host_test.c, Forms). The game has no unit "rock", and says so.
local script = Game.UnitScript{}
script.forms = {
	sea = { unit = "BOAT", seconds = 1.5 },
	air = { unit = "SHIFTER" },
	stone = { unit = "ROCK", seconds = 0 },
}
function script:Create() self.kept = 7 end
function script:Activate()
	local got, why = self:Become("sea")
	print("sea", got == self, why, self.kept)
	print("stone", self:Become("stone"))
	print("cave", self:Become("air"))
	print("boat", self:Become("boat"))
	print("values", pcall(self.Become, self, "sea", 1))
end
function script:Deactivate() print("copy", self:Become("sea")) end
return script
