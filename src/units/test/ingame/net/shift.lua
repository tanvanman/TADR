-- A unit that changes its form in a network game (network.py): on the ground, in the air and back, on
-- one patrol. Each machine writes twice a second what it has of the unit.
local script = Game.UnitScript{}
script.forms = {
	tank = { unit = "ZN93", seconds = 1.5 },
	slow = { unit = "ZN94", seconds = 1.5 },
	air = { unit = "ZN95", seconds = 1.5 },
}

function script:Create()
	Game.Log(("shift %d made"):format(self.id))
	self:Sleep(2)
	self:Start(function(self)
		while Game.time < 40 do
			Game.Log(("shift %d mine %s t%d %s x%.0f z%.0f y%.0f %s"):format(self.id, tostring(self.mine), math.floor(Game.time * 30 + 0.5), self.name, self.x, self.z, self.y, self.layer))
			self:Sleep(0.5)
		end
	end)
	if not self.mine then
		self:Sleep(1)
		Game.Log(("shift %d copy: %s"):format(self.id, tostring(select(2, self:Become("slow")))))
		return
	end
	local x, z = self.x, self.z
	self:Patrol({ { x + 300, z }, { x, z } })
	for _, form in ipairs{ "slow", "air", "slow", "tank", "air", "tank" } do
		self:Sleep(4)
		local got, why = self:Become(form)
		if got ~= self then Game.Log(("shift %d error: no %s, %s"):format(self.id, form, tostring(why))) end
	end
end
function script:Destroyed() Game.Log("shift error: destroyed " .. self.id) end
return script
