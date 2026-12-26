-- seconds: 4
-- loaded: 4 the script starts again at Create, with an empty self, and its threads run
-- A saved game. A loaded game starts each unit's script again at Create, with an empty self, and
-- the script's threads run as in a new game. These checks pass in the game as it starts; abtest.py's
-- `saved` step then saves the game, loads it in a game started afresh, and must read them a second time.
--
-- The engine puts a loaded unit's pieces back as the save had them after Create has started, so
-- what Create does to a piece before its first sleep is replaced there: the checks on pieces come
-- after one.
local check = TA.Include("scripts/zchecklib.lua")
local script = TA.UnitScript{}
local turret = TA.Pieces("turret")

function script:Create()
	check.ok("self is empty at Create", self.kept == nil, self.kept)
	self.kept = "from the game before"
	local t0 = TA.GameTime()
	TA.Sleep(1)
	check.near("a thread sleeps its second", TA.GameTime() - t0, 1, 0.1)
	self:Turn(turret, "y", 90)
	t0 = TA.GameTime()
	self:Turn(turret, "y", 45, 90)
	self:WaitTurn(turret, "y")
	check.near("a turn takes its time", TA.GameTime() - t0, 0.5, 0.1)
	check.turned("and the piece is on its target", self:PieceAngle(turret, "y"), 45, 0.5)
	check.done()
end
