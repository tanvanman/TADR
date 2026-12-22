-- Tries to spoil the other scripts' world, and to reach another unit.
local script = TA.UnitScript{}
local base = TA.Pieces("base")
x = 1
string.rep = nil
math.floor = nil
TA.Sleep = nil
TA.Random = function() return 4 end
local meta = getmetatable("")
local methods = getmetatable(script)
function script:Create()
	self.report = tostring(meta) .. " " .. tostring(methods) .. " " .. tostring(rawget(_G, "included")) .. " " .. tostring(getfenv)
	first = first or self            -- kept in this file's globals: the first unit of the kind
end
function script:Activate()
	print("meddler", self.report, first == self)
	first:Hide(base)                 -- another unit's table, in this unit's call
end
