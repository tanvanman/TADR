-- cob: none
-- inert: yes
-- stimulus: die
-- seconds: 12
-- A type with no .cob whose Lua file has a mistake: its units stand still, are shot at and die, and the game goes on.
local script = Game.UnitScript{}
function script:Create(
