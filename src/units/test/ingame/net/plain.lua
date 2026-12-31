-- The network step's file checks (network.py). One type has this file the same on both machines;
-- one has a byte more of it on the joiner; one has it the same in the archives and another, loose,
-- in the host's folder.
local script = Game.UnitScript{}
local MARK = "the archive's"

function script:Create()
	Game.Log(("stands at %d on %s script"):format(self.id, MARK))
end
