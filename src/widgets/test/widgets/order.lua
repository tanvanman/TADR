-- presses a button with no key or click behind it
local w = TA.Widget{ name = "Presses alone" }
function w:Update() TA.PressButton(TA.PanelButtons()[1]) end
