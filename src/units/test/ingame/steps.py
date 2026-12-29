"""The reload test: one unit type whose Lua file abtest.py rewrites while the game runs, typing
`+units reload` in the chat after each change, as someone writing a script would.

The type's .cob turns the turret to COB_MARK in Create, so the trace shows which script the unit
ran. Each later version of the Lua file says what it did in the game's log (Game.Log), and a step
passes when the log holds every line it expects and none it forbids.
"""
TYPE = "ZR00"
BASE = "ARMSTUMP"
FORM = "ZR01"                   # another unit file of the same model, for script.forms
COB_MARK = 1111                 # the turret's turn about y, in COB's units, when the .cob's Create ran

HEAD = '''local script = Game.UnitScript{}
local base, flare, turret, barrel = Game.Pieces("base", "flare", "turret", "barrel")
'''

# What is there when the program starts: it does not compile, so the type's units run the .cob.
BROKEN_AT_START = HEAD + '''
function script:Create(
	self:Turn(turret, "y", 45)
end
'''

STEPS = [
    {
        "name": "a file that does not compile leaves the unit on its COB script",
        "at_start": True,
        "expect": [rf"scripts.{TYPE}\.lua failed", rf"^{TYPE}: .*{TYPE}\.lua:\d+:"],
        "cob_ran": True,
    },
    {
        "name": "the file corrected and reloaded: the unit passes to Lua and starts at Create",
        "lua": HEAD + '''
function script:Create()
	self.kept = 42
	self.beats = 0
	Game.Log("STEP two Create")
	self:Start(self.Beat)
end
function script:Beat()
	while true do
		self:Sleep(0.5)
		self.beats = self.beats + 1
	end
end
''',
        "expect": [r"STEP two Create$"],
    },
    {
        "name": "a reload with script:Reloaded keeps what the unit held in self, and its Create is not run again",
        "lua": HEAD + '''
function script:Create() Game.Log("STEP three Create") end
function script:Reloaded()
	Game.Log("STEP three Reload kept " .. tostring(self.kept) .. " threads " .. (self.beats and "counted" or "lost"))
	self:Start(self.Beat)
end
function script:Beat()
	for beat = 1, 1000 do
		self:Sleep(0.5)
		Game.Log("STEP three beat " .. beat)
	end
end
''',
        "expect": [r"STEP three Reload kept 42 threads counted$", r"STEP three beat 2$"],
        "forbid": [r"STEP three Create"],
    },
    {
        "name": "an error in the new file's thread is logged and the unit's other threads go on",
        "lua": HEAD + '''
function script:Reloaded()
	self:Start(self.Faulty)
	self:Start(self.Beat)
end
function script:Faulty()
	self:Sleep(0.2)
	local nothing
	Game.Log("STEP four before")
	nothing.field = 1
	Game.Log("STEP four after")
end
function script:Beat()
	for beat = 1, 1000 do
		self:Sleep(0.5)
		Game.Log("STEP four beat " .. beat)
	end
end
''',
        "expect": [r"STEP four before$", r"attempt to index", r"STEP four beat 2$"],
        "forbid": [r"STEP four after", r"STEP three beat"],
        "new_from": r"STEP four",
    },
    {
        "name": "a reload of a file that does not compile changes nothing: the units go on as they were",
        "lua": HEAD + '''
function script:Reloaded()
	Game.Log("STEP five Reload"
end
''',
        "expect": [rf"^{TYPE}: .*{TYPE}\.lua:\d+:", r"STEP four beat \d+$"],
        "forbid": [r"STEP five"],
        "beats_after_error": r"STEP four beat \d+$",
    },
    {
        "name": "a reload without script:Reloaded starts the unit again at Create, with an empty self",
        "lua": HEAD + '''
function script:Create()
	Game.Log("STEP six Create kept " .. tostring(self.kept))
end
''',
        "expect": [r"STEP six Create kept nil$"],
        "forbid": [r"STEP four beat"],
        "new_from": r"STEP six",
        "settle": 1.5,
    },
    {
        "name": "a reload gives a script its forms, and the unit changes to one",
        "lua": HEAD + f'''
script.forms = {{ one = {{ unit = "{TYPE}" }}, two = {{ unit = "{FORM}" }} }}
function script:Create()
	self.kept = 7
	self:Become("two")
	self:Sleep(0.1)
	Game.Log("STEP seven is " .. self.name)
end
''',
        "expect": [rf"STEP seven is {FORM}$"],
    },
    {
        "name": "a reload reaches a unit in another form, once, and it changes back",
        "lua": HEAD + f'''
script.forms = {{ one = {{ unit = "{TYPE}" }}, two = {{ unit = "{FORM}" }} }}
function script:Create() Game.Log("STEP eight Create") end
function script:Reloaded()
	self.times = (self.times or 0) + 1
	Game.Log("STEP eight Reloaded " .. self.times .. " kept " .. tostring(self.kept) .. " is " .. self.name)
	self:Sleep(0.5)
	self:Become("one")
	self:Sleep(0.1)
	Game.Log("STEP eight again " .. self.name)
end
''',
        "expect": [rf"STEP eight Reloaded 1 kept 7 is {FORM}$", rf"STEP eight again {TYPE}$"],
        "forbid": [r"STEP eight Create", r"STEP eight Reloaded 2"],
        "settle": 1,
    },
]
