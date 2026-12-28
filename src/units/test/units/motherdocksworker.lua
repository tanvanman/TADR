local script = Game.UnitScript{}
script.hardpoints = {
	pad1 = { holds = "drone", takes = "tank", range = 100 },
	pad2 = { holds = "drone", takes = { "plane", "TANK" }, range = 200 },
}
return script
