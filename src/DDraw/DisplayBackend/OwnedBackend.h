#pragma once
#include <windows.h>
namespace OwnedBackend {
bool Attach(HMODULE module);
void Detach();
void ThreadEvent(DWORD reason);
void ConfigureDisplay(const char* iniPath);
HMODULE ModelGlProvider();
FARPROC Entry(const char* name);
}
