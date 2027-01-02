-- see signal: true false in1 -> self:Start self:IsRunning self:Listen self:Signal self:Sleep
-- see unlisten: kept -> self:Unlisten
-- see restart: r2 -> self:Restart
-- see stop: true false -> self:Stop
-- see call: a b c -> self:Call
-- see wait: true false -> self:WaitUntil
-- see done: yes
-- Threads run on every machine for its own copy, and come to the same there.
local probe = Game.Include("scripts/znprobe.lua")
local script = Game.UnitScript{}
local orders = {}

function orders.run(self)
	local said = {}
	local function say(word) said[#said + 1] = word end
	local function all() local words = table.concat(said, " ") said = {} return words end
	local one = self:Start(function(self, n) self:Listen("x") say("in" .. n) self:Sleep(9) say("never") end, 1)
	self:Sleep(0.1)
	local was = self:IsRunning(one)
	self:Signal("x")
	self:Sleep(0.1)
	probe.note(self, "signal", was, self:IsRunning(one), all())
	self:Start(function(self) self:Listen("x") self:Unlisten("x") self:Sleep(0.3) say("kept") end)
	self:Sleep(0.1)
	self:Signal("x")
	self:Sleep(0.5)
	probe.note(self, "unlisten", all())
	local function again(self, n) self:Restart("r") self:Sleep(0.2) say("r" .. n) end
	self:Start(again, 1)
	self:Sleep(0.1)                 -- which of two threads started in one turn runs first goes by the free places, and the owner's unit has one more thread
	self:Start(again, 2)
	self:Sleep(0.5)
	probe.note(self, "restart", all())
	one = self:Start(function(self) self:Sleep(9) end)
	self:Sleep(0.1)
	was = self:IsRunning(one)
	self:Stop(one)
	self:Sleep(0.1)
	probe.note(self, "stop", was, self:IsRunning(one))
	say("a")
	self:Call(function(self) self:Sleep(0.2) say("b") end)
	say("c")
	probe.note(self, "call", all())
	local t = Game.time
	local yes = self:WaitUntil(function() return Game.time > t + 0.3 end, 2)
	probe.note(self, "wait", yes, self:WaitUntil(function() return false end, 0.3))
end
probe.on(script, {}, {}, orders)

function script:Became()
	self:Sleep(1)
	if not self.mine then return end
	probe.both(self, "run")
	self:Sleep(5)
	probe.done(self)
end
return script
