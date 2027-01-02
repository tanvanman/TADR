-- What every probe of this folder starts from: local probe = Game.Include("scripts/znprobe.lua")
-- A line "NET <key> own|copy <values>" of the game's log is what one machine has seen; netfuncs.py
-- holds the owner's machine's against the other one's.
local probe = {}

local function text(v)
	if type(v) == "number" then return v == math.floor(v) and math.abs(v) < 1e15 and ("%d"):format(v) or ("%.2f"):format(v) end
	return (tostring(v):gsub("^unit (%d+)$", "unit%1"))
end

function probe.note(self, key, ...)
	local words = { select("#", ...) == 0 and "yes" or nil }
	for i = 1, select("#", ...) do words[i] = text((select(i, ...))) end
	Game.Log(("NET %s %s %s"):format(key, self.mine and "own" or "copy", table.concat(words, " ")))
end

-- looks: key -> a function of the unit that gives what is to be written. refused: a function's name ->
-- a call of it, made on the copy alone. orders: name -> what both machines do when they are told.
function probe.on(script, looks, refused, orders)
	function script:Message(from, name, key, ...)
		if name == "do" then
			orders[key](self, ...)
		elseif name ~= "look" then
			if self.Told then self:Told(from, name, key, ...) end
		elseif key == "done" then
			probe.note(self, "done")
		elseif key == "refused" then
			if self.mine then return end
			for what, call in pairs(refused) do
				local ok, why = call(self, ...)
				probe.note(self, "no." .. what, ok, why)
			end
		else
			probe.note(self, key, looks[key](self, ...))
		end
	end
end

-- The owner's: both machines write down what they see, once what was sent before has arrived there.
function probe.look(self, key, ...)
	self:Sleep(0.7)
	self:Send(self, "look", key, ...)
	self:Sleep(0.7)
end

-- How much a unit changes in one of its steps, and whether it does: the engine moves a copy by a step
-- for each message that comes, two in one tick and none in the next, and sets it right now and then.
-- So it is the change a quarter of the changing ticks stay under, in the time that is given. The third
-- value is the change a tick on average, which messages that come in a bunch leave as it is, and which a
-- copy that turns on by itself and is set right again and again makes larger.
function probe.step(self, of, seconds)
	local all, count, sum = {}, math.floor(seconds * 30), 0
	for _ = 1, count do
		local by = of(self)
		sum = sum + by
		if by > 0.001 then all[#all + 1] = by end
		self:Sleep(1 / 30)
	end
	table.sort(all)
	return all[math.ceil(#all / 4)] or 0, #all / count, sum / count
end
function probe.speed(self) return math.sqrt(self.vx ^ 2 + self.vz ^ 2) end

-- Written down the first time alone.
function probe.once(self, key, ...)
	if self["_" .. key] then return end
	self["_" .. key] = true
	probe.note(self, key, ...)
end

-- Which of a unit and the one on its hardpoint is hurt in the seconds that follow.
function probe.hurt(self, key)
	local on = self:UnitOn("turret1")
	local hull, turret = self.health, on.health
	self:Sleep(3)
	local a, b = hull - self.health, turret - on.health
	probe.note(self, key, a > 0 and b > 0 and "both" or a > 0 and "hull" or b > 0 and "turret" or "none")
end

function probe.both(self, key, ...) self:Send(self, "do", key, ...) end
function probe.done(self) probe.look(self, "done") end

return probe
