-- self:Call, COB's call-script (host_test.c, Caller).
local script = Game.UnitScript{}

local function child(self, n)
	print("child " .. n)
	self:Sleep(0)
	print("child end " .. n)
end

function script:Create()
	print("before")
	self:Call(child, 1)
	print("after")
	self:Start(function(self)
		self:Sleep(0)
		self:Signal("stop")
		print("signalled")
	end)
	self:Call(function(self)
		self:Unlisten()
		self:Listen("stop")
		self:Sleep(10)
		print("never")
	end)
	print("woken")
end

function script:Activate()
	print("asked")
end

function script:AimFromPrimary()
	print("refused", pcall(self.Call, self, child, 2))
end
