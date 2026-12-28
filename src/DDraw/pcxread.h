#ifndef pcxreadH
#define pcxreadH

#include <windows.h>
#include <vector>
#include "oddraw.h"
//creates a direct draw surface from a PCX resource
LPDIRECTDRAWSURFACE CreateSurfPCXResource(WORD PCXNum, bool VidMem);

void RestoreFromPCX(WORD PCXNum, LPDIRECTDRAWSURFACE lpSurf);

void RestoreFromPCXFile(LPSTR FileName, LPDIRECTDRAWSURFACE lpSurf);

// False when the file cannot be opened. What cannot be read of it is left out.
bool ReadDiskFile(const char* path, std::vector<BYTE>& bytes);

#endif
