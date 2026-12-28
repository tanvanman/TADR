#include "oddraw.h"
#include "pcxread.h"
#include "PcxFile.h"
#include "iddrawsurface.h"

#include <cstring>
#include <new>
#include <stdexcept>

extern HINSTANCE HInstance;

namespace
{
	struct Picture
	{
		int width, height;
		std::vector<BYTE> pixels;       // black from where the file ends early
	};

	bool Read(const BYTE* file, size_t length, Picture& picture)
	{
		PcxFile::Size size;
		if (!PcxFile::Fits(file, length, size))
			return false;
		picture.width = size.width;
		picture.height = size.height;
		try
		{
			picture.pixels.resize(static_cast<size_t>(size.width) * size.height);
		}
		catch (const std::bad_alloc&)   // a picture too large to hold
		{
			return false;
		}
		PcxFile::Pixels(file, length, size, false, picture.pixels.data());
		return true;
	}

	bool ReadResource(WORD number, Picture& picture)
	{
		const HRSRC found = FindResource(HInstance, MAKEINTRESOURCE(number), RT_RCDATA);
		const HGLOBAL loaded = found ? LoadResource(HInstance, found) : NULL;
		const void* const file = loaded ? LockResource(loaded) : NULL;
		if (file && Read(static_cast<const BYTE*>(file), SizeofResource(HInstance, found), picture))
			return true;
		IDDrawSurface::OutptFmtTxt("PCX resource %u cannot be read", number);
		return false;
	}

	// As much of the picture as the surface has room for.
	void Copy(const Picture& picture, LPDIRECTDRAWSURFACE surface)
	{
		DDSURFACEDESC ddsd;
		DDRAW_INIT_STRUCT(ddsd);
		if (!surface || DD_OK != surface->Lock(NULL, &ddsd, DDLOCK_SURFACEMEMORYPTR | DDLOCK_WAIT, NULL))
			return;
		const size_t width = min(static_cast<DWORD>(picture.width), ddsd.dwWidth);
		const size_t height = min(static_cast<DWORD>(picture.height), ddsd.dwHeight);
		for (size_t i = 0; i < height; i++)
			memcpy(static_cast<BYTE*>(ddsd.lpSurface) + i * ddsd.lPitch, &picture.pixels[i * picture.width], width);
		surface->Unlock(NULL);
	}
}

bool ReadDiskFile(const char* path, std::vector<BYTE>& bytes)
{
	const HANDLE file = CreateFileA(path, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
	if (INVALID_HANDLE_VALUE == file)
		return false;
	const DWORD size = GetFileSize(file, NULL);
	DWORD got = 0;
	bytes.clear();
	if (INVALID_FILE_SIZE != size && size)
	{
		try
		{
			bytes.resize(size);
		}
		catch (const std::exception&)   // a file too large to hold: read as empty
		{
			CloseHandle(file);
			return true;
		}
		if (!ReadFile(file, bytes.data(), size, &got, NULL))
			got = 0;
		bytes.resize(got);
	}
	CloseHandle(file);
	return true;
}

LPDIRECTDRAWSURFACE CreateSurfPCXResource(WORD PCXNum, bool VidMem)
{
	Picture picture;
	if (!ReadResource(PCXNum, picture))
		return NULL;

	DDSURFACEDESC ddsd;
	DDRAW_INIT_STRUCT(ddsd);
	ddsd.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT;
	if(VidMem)
		ddsd.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_VIDEOMEMORY;
	else
		ddsd.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN| DDSCAPS_SYSTEMMEMORY;
	ddsd.dwWidth = picture.width;
	ddsd.dwHeight = picture.height;

	LPDIRECTDRAWSURFACE RetSurf;
	if( DD_OK!=((LPDIRECTDRAW)LocalShare->TADirectDraw)->CreateSurface(&ddsd, &RetSurf, NULL))
	{
		return NULL;
	}
	Copy(picture, RetSurf);
	return RetSurf;
}

//loads the PCX picture onto an existing surface
void RestoreFromPCX(WORD PCXNum, LPDIRECTDRAWSURFACE lpSurf)
{
	Picture picture;
	if (ReadResource(PCXNum, picture))
		Copy(picture, lpSurf);
}

void RestoreFromPCXFile(LPSTR FileName, LPDIRECTDRAWSURFACE lpSurf)
{
	std::vector<BYTE> file;
	Picture picture;
	if (ReadDiskFile(FileName, file) && Read(file.data(), file.size(), picture))
		Copy(picture, lpSurf);
	else
		IDDrawSurface::OutptFmtTxt("%.200s is not a PCX picture that can be read", FileName);
}
