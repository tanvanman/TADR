-- What every check file starts from: local check = Game.Include("scripts/zchecklib.lua")
-- A result is a line of the game's log, which abtest.py reads: "CHECK <name> ok" or
-- "CHECK <name> FAILED: <why>", and "CHECKS DONE" once the file has run all of its own.
--
-- A check file is a unit script. Its first comment lines tell abtest.py how to run it:
--   -- carrier: ARMSTUMP     the stock unit whose model, weapons and .cob it runs on (the default)
--   -- stimulus: attack      what the game does to the unit, as in cases.py (the default: nothing)
--                            `room` and `sky` give a unit that drives or flies room of its own, `guard` a builder that guards it
--                            `shore`, with sea: yes, puts it in deep water beside a gentle shore
--   -- fire: at_will         the unit's fire state (the default: hold)
--   -- reach: 450            for a unit that fires at will, its longest range: other tests' units are kept out of it
--   -- weapons: 8            the unit file's Weapon2 to Weapon8 are its Weapon1: left out of a build with three weapons a unit
--   -- seconds: 10           how long it needs, in seconds of play (the default)
--   -- cob: none             the type has no .cob: the Lua file alone (the default: the stock unit's .cob)
--   -- inert: yes            the file is not to load: the unit must stand through the game all the same
--   -- loaded: 4 <what>      the saved step loads the game again, where the file must pass 4 checks; <what> names them
--   -- sea: yes              the unit is made in deep water; the check is left out on a map with none
--   -- set: Builder=1 WorkerTime=600   lines of the unit file to change or add
--   -- menus: ARMSY          the stock unit whose build menu it gets (the carrier's own by default)
--   -- builds: ARMPT ARMSH   the types on its build list, which self:Build goes by; a piece it builds on is in script.hardpoints
--   -- then: unload 0 -120   a second order, given in the pause all second orders share (cases.py);
--                            `build ARMPT` clicks that button of its build menu, and the unit must build one;
--                            `queue ARMPT` clicks it and says nothing of what is built;
--                            `box 0` drags a selection box over the unit, which must take it and none it carries
--   -- part: GUN ARMSTUMP gun.lua   another type, made from that stock unit with checks/parts/gun.lua (`-`: its
--                            stock .cob alone; `none`: no script file; `cob:NAME`: that script of cases.parts in its place); @GUN@ is its name in this file, its headers and its parts
--                            lines of its unit file to change or add may follow: Builder=1 MaxDamage=4000
--   -- buttons: ARMSTUMP=@GUN@     that button of the build menu builds the other type
--   -- last: leave           a last order, 20 seconds in: the aircraft on the unit is sent away
--   -- expect: <pattern>     a line the unit must log besides its checks, such as an error it makes
--                            on purpose; any other line fails the file
local check = {}

local function said(name, passed, why)
	Game.Log("CHECK " .. name .. (passed and " ok" or " FAILED" .. (why ~= nil and ": " .. tostring(why) or "")))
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

-- what the unit has under construction on its pieces, and how many extensions it has
function check.builds(self)
	local found = {}
	for _, unit in ipairs(Game.Units{ host = self }) do if unit.progress < 1 then found[#found + 1] = unit end end
	return found
end

function check.extensions(self) return #Game.Units{ host = self, role = "extension" } end

-- the unit takes an order to move and a limit, and drives
function check.stance(self, says)
	local x, z = self.x, self.z
	local ok, why = self:SetSpeedLimit(0.5)
	check.ok(says .. ": a limit", ok, why)
	ok, why = self:GoTo(x + 120, z)
	check.ok(says .. ": GoTo", ok, why)
	check.ok(says .. ": it drives there", self:WaitUntil(function() return self:DistanceTo(x + 120, z) < 24 end, 7))
end

function check.done() Game.Log("CHECKS DONE") end

return check
