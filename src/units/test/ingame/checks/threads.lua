-- seconds: 12
-- expect: a unit can have 64 threads
-- Threads: started, stopped, signalled, restarted, and the waits that pace them.
local check = Game.Include("scripts/zchecklib.lua")
local script = Game.UnitScript{}
local base, flare, turret, barrel = Game.Pieces("base", "flare", "turret", "barrel")

function script:Counter(name, wait)
	while true do
		self[name] = (self[name] or 0) + 1
		self:Sleep(wait)
	end
end

function script:Again(n)
	self:Restart("again")
	while true do
		self.again = n
		self:Sleep(0.1)
	end
end

function script:Create()
	local t0 = Game.time
	self:Sleep(1)
	check.near("self:Sleep(1) is a second of play", Game.time - t0, 1, 0.04)
	t0 = Game.time
	self:Sleep(0)
	check.near("self:Sleep(0) is one game tick", Game.time - t0, 1 / 30, 0.005)
	check.eq("self:WaitUntil says its test came true", self:WaitUntil(function() return Game.time > t0 + 0.2 end, 5), true)
	check.eq("or that the time ran out", self:WaitUntil(function() return false end, 0.3), false)
	check.fails("a wait is 0 seconds or more", nil, self.Sleep, self, -1)

	local counter = self:Start(self.Counter, "a", 0.1)
	check.eq("Start gives the thread", type(counter), "thread")
	check.ok("a started thread is running", self:IsRunning(counter))
	self:Sleep(0.5)
	check.ok("it ran while this one slept", self.a and self.a >= 4 and self.a <= 6, self.a)
	self:Stop(counter)
	local at = self.a
	check.ok("a stopped thread is not running", not self:IsRunning(counter))
	self:Sleep(0.3)
	check.eq("and does nothing more", self.a, at)

	local short = self:Start(function(unit, a, b, c, d) unit.got = { a, b, c, d } end, "x", 2, nil, false)
	self:Sleep(0.1)
	check.ok("a thread gets its arguments, a nil among them", self.got and self.got[1] == "x" and self.got[2] == 2 and self.got[3] == nil and self.got[4] == false)
	check.ok("a thread that returned is not running", not self:IsRunning(short))
	check.fails("Start takes a function", nil, self.Start, self, "Counter")

	local listener = self:Start(function(unit)
		unit:Listen("go")
		unit:Start(unit.Counter, "child", 0.1)
		unit:Counter("heard", 0.1)
	end)
	local deaf = self:Start(self.Counter, "deaf", 0.1)
	self:Sleep(0.35)
	self:Signal("go")
	local heard, child, other = self.heard, self.child, self.deaf
	self:Sleep(0.35)
	check.ok("Signal ends a thread that listens for the tag", not self:IsRunning(listener) and self.heard == heard, self.heard)
	check.eq("and the threads it started after it listened", self.child, child)
	check.ok("and no other", self:IsRunning(deaf) and self.deaf > other)
	self:Stop(deaf)
	self:Listen("me")
	self:Signal("me")
	check.ok("Signal leaves the thread that calls it running", true)
	check.fails("a tag is any value but nil", nil, self.Signal, self, nil)

	local keeper = self:Start(function(unit)
		unit:Listen("go")
		unit:Listen("stay")
		unit:Unlisten("go")
		unit:Counter("kept", 0.1)
	end)
	local free = self:Start(function(unit)
		unit:Listen("go")
		unit:Listen("stay")
		unit:Start(unit.Counter, "freechild", 0.1)
		unit:Unlisten()
		unit:Counter("free", 0.1)
	end)
	self:Sleep(0.25)
	self:Signal("go")
	self:Sleep(0.25)
	local freechild = self.freechild
	check.ok("Unlisten(tag): the tag's signal no longer ends the thread", self:IsRunning(keeper))
	check.ok("Unlisten(): no signal ends the thread", self:IsRunning(free))
	self:Sleep(0.25)
	check.eq("a thread started before the Unlisten still listens", self.freechild, freechild)
	self:Signal("stay")
	self:Sleep(0.1)
	check.ok("a tag that was kept still ends the thread", not self:IsRunning(keeper))
	check.ok("and a thread that listens for nothing goes on", self:IsRunning(free))
	self:Stop(free)
	check.fails("Unlisten(nil) is an error: it does not mean every tag", "a tag is any value but nil", self.Unlisten, self, nil)

	local first = self:Start(self.Again, 1)
	self:Sleep(0.25)
	local second = self:Start(self.Again, 2)
	self:Sleep(0.25)
	check.ok("Restart ends the thread that ran before", not self:IsRunning(first))
	check.ok("and keeps the new one", self:IsRunning(second) and self.again == 2, self.again)
	self:Stop(second)

	local held = {}
	for i = 1, 70 do held[#held + 1] = self:Start(function() self:Sleep(30) end) end
	check.ok("a unit has 64 threads at most, this one among them", #held >= 60 and #held <= 63, #held)
	for _, thread in ipairs(held) do self:Stop(thread) end
	self:Sleep(0.1)
	local after = self:Start(function(unit) unit.afterLimit = true end)
	self:Sleep(0.1)
	check.ok("and room again once they are stopped", after ~= nil and self.afterLimit)

	local co = coroutine.create(function() self:Sleep(0.1) end)
	local resumed, why = coroutine.resume(co)
	check.ok("a wait works in a unit's thread, not in a coroutine of the script's own", not resumed, why)
	check.done()
end
