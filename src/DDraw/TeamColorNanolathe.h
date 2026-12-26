#pragma once

struct _Position_Dword;
typedef _Position_Dword Position_Dword;

namespace TeamColorNanolathe {
	void Install();
	void Shutdown();
	bool IsEnabled();
	unsigned char MapNanoframeColor(unsigned char playerColor, unsigned char stockColor);
	unsigned char ResolveNanolathePlayerColor(const Position_Dword* source);
	unsigned ReserveStreamCursor(unsigned char playerColor, unsigned count);
	unsigned char StreamColorAt(unsigned char playerColor, unsigned index);
}
