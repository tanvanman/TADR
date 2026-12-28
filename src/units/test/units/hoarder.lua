-- A table too big for a saved game, and a thread that waits as the game is loaded (host_test.c, Hoarder).
local script = Game.UnitScript{}

function script:Create()
	while true do
		self:Sleep(0)
		if self.loaded then print("loaded, then the thread of Create") else print(self.id .. " the thread of Create went first") end
	end
end
function script:Loaded() self.loaded = true end

function script:Activate()
	self:SetShared("hoard", 5)
	self.huge = {}
	for i = 1, 300 do self.huge[i] = string.rep(string.char(65 + i % 26), 1000) end
end
function script:UnitBegun() print("build started " .. tostring(self.loaded)) end
function script:UnitCancelled() print("build stopped") end
return script
