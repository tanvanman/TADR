-- presses a button with no key or click behind it
local w = Game.Widget{ name = "Presses alone" }
function w:Update() Game.PanelButtons()[1]:Press() end
