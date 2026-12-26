-- The network step's talkers (network.py): three units a machine, the lowest of each three speaks.
-- Every copy of a unit, on both machines, logs what it hears; the step compares the two logs with
-- each other and with what the units' places and owners say should be heard.
local script = TA.UnitScript{}
local base, turret = TA.Pieces("base", "turret")
local WAIT = 12             -- seconds: both machines have every unit by then

local function word(value)
	if value == turret then return "turret" end
	if type(value) == "number" or type(value) == "string" or type(value) == "boolean" or value == nil then return tostring(value) end
	return value.id and "unit" .. value.id or "?"
end

local function say(...)
	local words = {}
	for i = 1, select("#", ...) do words[i] = word((select(i, ...))) end
	return table.concat(words, " ")
end

function script:Message(name, from, ...)
	TA.Log(("heard %s at %d from %d: %s"):format(name, self.id, from.id, say(...)))
end

function script:SharedChanged(name, value)
	TA.Log(("shared %s at %d = %s, reads %s"):format(name, self.id, word(value), word(self:Shared(name))))
end

local function speak(self, others)
	local long = string.rep("x", 24)     -- seven of them: 198 bytes with the rest, in four packets; eight are too many
	local function sent(what, ok, why) TA.Log(("sent %s by %d: %s %s"):format(what, self.id, tostring(ok), tostring(why))) end
	sent("hello", self:Tell("hello", 1, 2.5, "three", true, false, nil, turret, self))
	sent("all", self:Send({}, "all"))
	sent("named", self:Send({ name = self.name }, "named", self.name))
	sent("tanks", self:Send({ category = "TANK" }, "tanks"))
	sent("planes", self:Send({ category = "VTOL" }, "planes"))
	sent("near", self:Send({ name = self.name, near = 400 }, "near"))
	TA.Sleep(2)
	sent("list", self:Send(others, "list", #others))
	sent("none", self:Send(self:Units{ name = "NOSUCH" }, "none"))
	sent("one", self:Send(others[#others], "one", others[#others], self))
	sent("long", self:Send({ name = self.name }, "long", long, long, long, long, long, long, long))
	sent("too long", self:Send({ name = self.name }, "long", long, long, long, long, long, long, long, long))
	TA.Sleep(2)
	local fast = 0
	for i = 1, 14 do
		if self:Tell("fast", i) then fast = fast + 1 end
	end
	sent("fast", fast)
	TA.Sleep(2)
	sent("level", self:SetShared("level", 3))
	sent("word", self:SetShared("word", "a text"))
	sent("gone", self:SetShared("gone", 1))
	TA.Sleep(2)     -- a value set and taken away in one tick is read as gone by the units here, and may still be read as set on the other machine
	sent("gone again", self:SetShared("gone"))
end

function script:Create()
	TA.Sleep(WAIT)
	local others = self:Units{ name = self.name }
	table.sort(others, function(a, b) return a.id < b.id end)
	TA.Log(("talkers at %d: %d, mine %s"):format(self.id, #others, tostring(self.mine)))
	if not self.mine then
		TA.Log(("copy %d sends: %s"):format(self.id, say(self:Tell("no"))))
		TA.Log(("copy %d shares: %s"):format(self.id, say(self:SetShared("no", 1))))
	elseif others[1].id == self.id then
		speak(self, others)
	end
	TA.Sleep(WAIT)
	TA.Log(("reads at %d: %s %s %s %s"):format(self.id, word(self:Shared("level")), word(self:Shared("word")),
		word(self:Shared("gone")), word(self:Shared("no"))))
	TA.Log("TALK DONE")
end
