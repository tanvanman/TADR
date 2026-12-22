-- What every check file starts from: local check = TA.Include("scripts/zchecklib.lua")
-- A result is a line of the game's log, which abtest.py reads: "CHECK <name> ok" or
-- "CHECK <name> FAILED: <why>", and "CHECKS DONE" once the file has run all of its own.
--
-- A check file is a unit script. Its first comment lines tell abtest.py how to run it:
--   -- carrier: ARMSTUMP     the stock unit whose model, weapons and .cob it runs on (the default)
--   -- stimulus: attack      what the game does to the unit, as in cases.py (the default: nothing)
--   -- seconds: 10           how long it needs, in seconds of play (the default)
--   -- expect: <pattern>     a line the unit must log besides its checks, such as an error it makes
--                            on purpose; any other line fails the file
local check = {}

local function said(name, passed, why)
	TA.Log("CHECK " .. name .. (passed and " ok" or " FAILED" .. (why ~= nil and ": " .. tostring(why) or "")))
end

function check.ok(name, condition, why) said(name, condition and true or false, why) end

function check.eq(name, got, want)
	said(name, got == want, "got " .. tostring(got) .. ", expected " .. tostring(want))
end

function check.near(name, got, want, by)
	said(name, type(got) == "number" and math.abs(got - want) <= by, "got " .. tostring(got) .. ", expected " .. want .. " within " .. by)
end

-- for angles: 350 is near -10
function check.turned(name, got, want, by)
	local off = type(got) == "number" and math.abs((got - want + 180) % 360 - 180)
	said(name, off and off <= by, "got " .. tostring(got) .. ", expected " .. want .. " within " .. by)
end

-- fn(...) must fail, with a text that holds `part` if one is given
function check.fails(name, part, fn, ...)
	local passed, why = pcall(fn, ...)
	said(name, not passed and type(why) == "string" and (not part or why:find(part, 1, true) ~= nil), passed and "it worked" or why)
end

function check.done() TA.Log("CHECKS DONE") end

return check
