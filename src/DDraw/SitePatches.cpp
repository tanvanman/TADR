#include "SitePatches.h"

#include <cstring>

#include "hook/hook.h"
#include "iddrawsurface.h"

SitePatches::SitePatches() {}
SitePatches::~SitePatches() {}

bool SitePatches::Ready(const char* tag, const StockRange* relied, size_t count, const char* risk) const
{
	if (Any())
		return false;
	const StockRange* const changed = FirstNotStock(relied, count);
	if (changed)
		IDDrawSurface::OutptFmtTxt("%s DISABLED: %s is not the stock code; %s can still crash the game", tag, changed->what, risk);
	return !changed;
}

void SitePatches::Write(DWORD at, const BYTE* bytes, DWORD length)
{
	m_hooks.push_back(std::make_unique<SingleHook>(at, length, INLINE_UNPROTECTEVINMENT, const_cast<LPBYTE>(bytes)));
	FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<LPCVOID>(at), length);
	if (std::memcmp(reinterpret_cast<const void*>(at), bytes, length) != 0)
		m_failed = at;
}

void SitePatches::Branch(BYTE opcode, DWORD at, const void* to, DWORD length)
{
	std::vector<BYTE> bytes(length, 0x90);
	bytes[0] = opcode;
	const DWORD relative = reinterpret_cast<DWORD>(to) - (at + 5);
	std::memcpy(&bytes[1], &relative, sizeof(relative));
	Write(at, bytes.data(), length);
}

void SitePatches::Call(DWORD at, const void* to, DWORD length) { Branch(0xE8, at, to, length); }
void SitePatches::Jump(DWORD at, const void* to) { Branch(0xE9, at, to, 5); }

bool SitePatches::Placed(const char* tag)
{
	if (!m_failed)
		return true;
	IDDrawSurface::OutptFmtTxt("%s DISABLED: 0x%X could not be written", tag, m_failed);
	Remove();
	return false;
}

void SitePatches::Remove()
{
	m_hooks.clear();
	m_failed = 0;
}
