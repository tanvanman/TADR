-- Messages between units and shared values (host_test.c, Talker).
local script = Game.UnitScript{}
local base, turret = Game.Pieces("base", "turret")

local function say(...)
	local words = { ... }
	for i = 1, select("#", ...) do words[i] = tostring(words[i]) end
	return table.concat(words, " ")
end

function script:Message(from, name, ...)
	print(self.id .. " heard " .. name .. " from " .. from.id .. ": " .. say(...))
	if name == "piece" then
		local piece = ...
		print(self.id .. " piece " .. tostring(piece == turret))
	elseif name == "who" then
		local unit = ...
		print(self.id .. " unit " .. tostring(unit) .. " " .. tostring(unit == from))
	elseif name == "fail" then
		error("on purpose")
	end
end

function script:SharedChanged(name, value)
	print(self.id .. " shared " .. name .. " = " .. tostring(value) .. " reads " .. tostring(self.owner.shared[name]))
end

-- What the test asks for, by the first word the game gives.
function script:Activate()
	print("tell", self:Send(self, "hello", 1, 2.5, "three", true, false, nil, turret, self))
	print("eight", self:Send(self, "eight", 1, 2, 3, 4, 5, 6, 7, 8))
	print("nine", pcall(self.Send, self, self, "nine", 1, 2, 3, 4, 5, 6, 7, 8, 9))
end

function script:Deactivate()
	print("all", self:Send({}, "all"))
	print("named", self:Send({ name = "TALKER" }, "named"))
	print("category", self:Send({ category = "KBOT" }, "kbots"))
	print("near", self:Send({ near = self, within = 100 }, "near"))
	print("both", self:Send({ category = "KBOT", near = self, within = 100 }, "both"))
	local list = Game.Units()
	print("units " .. #list)
	print("some " .. #Game.Units{ category = "KBOT" } .. " " .. #Game.Units{ category = { "TANK", "KBOT" } })
	print("list", self:Send(list, "list"))
	print("empty", self:Send(Game.Units{ name = "NOSUCH" }, "empty"))
	print("one", self:Send(list[2], "who", self))
	print("piece", self:Send(self, "piece", turret))
end

-- To other players' units, by what they are to this one.
function script:StopTransport()
	print("foes", self:Send({ owner = "enemy", near = self, within = 100 }, "foes", 5, true, -2.6, self, "text"))
	print("friends", self:Send({ owner = { "me", "ally" } }, "friends"))
	print("tooth", self:Send(Game.Unit(94), "tooth", 1))
end

function script:StartMoving()
	print("set", self:SetShared("armour", 3))
	print("same", self:SetShared("armour", 3))
	print("text", self:SetShared("word", "thirty-two bytes of text exactly"))
	print("gone", self:SetShared("word"))
	local shared = self.owner.shared
	print("read", shared.armour, shared.word, shared.never)
	print("written", pcall(function() shared.armour = 5 end))
end

function script:StopMoving()
	local ok, why = true
	local sent = 0
	for i = 1, 14 do
		ok, why = self:Send(self, "fast", i)
		if ok then sent = sent + 1 end
	end
	print("fast " .. sent .. " " .. tostring(why))
end

function script:SetMaxReloadTime()
	print("bad name", pcall(self.Send, self, self, ""))
	print("bad name", pcall(self.Send, self, self, string.rep("n", 32)))
	print("bad value", pcall(self.Send, self, self, "x", {}))
	print("bad value", pcall(self.Send, self, self, "x", print))
	print("bad text", pcall(self.Send, self, self, "x", string.rep("t", 33)))
	print("bad number", pcall(self.Send, self, self, "x", 0 / 0))
	print("bad to", pcall(self.Send, self, 5, "x"))
	print("bad filter", pcall(self.Send, self, { flies = true }, "x"))
	print("bad near", pcall(self.Send, self, { near = self, within = -1 }, "x"))
	print("bad within", pcall(self.Send, self, { within = 5 }, "x"))
	print("bad owner", pcall(self.Send, self, { owner = "foe" }, "x"))
	print("bad centre", pcall(self.Send, self, { near = Game.Units()[2], within = 5 }, "x"))
	print("bad list", pcall(self.Send, self, { 1, 2 }, "x"))
	print("bad shared", pcall(self.SetShared, self, "x", turret))
	print("long", self:Send({ name = string.rep("N", 31), category = string.rep("C", 31) }, string.rep("m", 31),
		string.rep("a", 32), string.rep("b", 32), string.rep("c", 32), string.rep("d", 32)))
	for i = 1, 300 do
		local ok, why = self:SetShared("name" .. i, i)
		if not ok and why:find("256") then print("names " .. i - 1) break end
		if i % 8 == 0 then self:Sleep(1.1) end
	end
	print("fail", self:Send(self, "fail"))
end

-- The saved game: what a load must bring back of the player's shared values.
function script:StartBuilding()
	print("kept", self:SetShared("name2"), self:SetShared("id", "kept"), self:SetShared("armour", 7))
end

function script:StopBuilding()
	print("changed", self:SetShared("id"), self:SetShared("armour", 1), self:SetShared("name1"))
end

function script:Rocked()
	local shared = self.owner.shared
	print(self.id .. " reads " .. tostring(shared.armour) .. " " .. tostring(shared.id) .. " " .. tostring(shared.name1) .. " " .. tostring(shared.name255))
end
