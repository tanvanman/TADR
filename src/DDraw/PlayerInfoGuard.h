#pragma once

// What other players tell about themselves in the battle room and later -- name, colour, side, unit limit,
// unit list -- and the number of a sound they ask to be played, checked against what the engine has room for
// before it is used (PlayerInfoRules.h). What a player honestly sends goes through as it came; a value the
// engine cannot use is left out, and the log says so once for each kind.
//
// Display and crash safety only, so there is no switch. Who may send what is not looked at here.
namespace PlayerInfoGuard
{
	void Install();
	void Shutdown();
}
