#include "config.h"
#include "HudIni.h"

#if LUA_WIDGETS_ENABLE

#include "oddraw.h"
#include <stdio.h>
#include <string.h>

static const char* Path()
{
	static char path[MAX_PATH];
	if (!path[0])
	{
		GetModuleFileNameA(NULL, path, MAX_PATH - 8);
		char* slash = strrchr(path, '\\');
		strcpy_s(slash ? slash + 1 : path, 8, "hud.ini");
	}
	return path;
}

bool HudIni::Read(const char* section, const char* key, char* out, unsigned size)
{
	static const char missing[] = "\x01";
	GetPrivateProfileStringA(section, key, missing, out, size, Path());
	if (strcmp(out, missing))
		return true;
	out[0] = 0;
	return false;
}

void HudIni::Write(const char* section, const char* key, const char* value)
{
	// quoted, or the spaces at its ends are lost on the way back
	char quoted[1200];
	_snprintf_s(quoted, sizeof quoted, _TRUNCATE, "\"%s\"", value);
	WritePrivateProfileStringA(section, key, quoted, Path());
}

#endif
