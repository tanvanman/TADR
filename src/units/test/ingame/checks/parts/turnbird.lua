-- checks/droneform.lua's drone: once in the air, on its way, it becomes another of its forms.
local script = Game.UnitScript{}
script.forms = { high = { unit = "@BIRD@" }, low = { unit = "@LOWB@" } }

function script:Create()
	while self.progress < 1 or self.layer ~= "air" do self:Sleep(0.1) end
	self:Sleep(1)
	self:Become("low")
end
return script
