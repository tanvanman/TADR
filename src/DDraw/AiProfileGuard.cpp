#include "config.h"

#if TDF_GUARD_ENABLE

#include "AiProfileGuard.h"

#include <cstring>
#include <string>
#include <vector>

#include "SitePatches.h"
#include "iddrawsurface.h"
#include "tamem.h"

namespace
{
	const StockRange kRelied[] = {
		{ 0x004B7440u, 0x0A2u, 0x3CCCD9E4u, "the words of a command" },
		{ 0x004B7A30u, 0x08Du, 0x9386144Cu, "the commands of a text" },
		{ 0x004177E0u, 0x0ABu, 0xC682AFBDu, "Include" },
		{ 0x004179B7u, 0x09Eu, 0xB56EB8A4u, "the file an unknown command names" },
		{ 0x00464921u, 0x024u, 0xA542A944u, "the reading of an AI profile" },
	};

	const size_t kMostText = 0x7E;            // +0x50..+0xCD; the last word's end may come after (0x4B74C3)
	const size_t kMostFile = 60;              // of 0x417890: up to the return address

	typedef int (__cdecl *IsSpaceFn)(int c);
	typedef void (__thiscall *ArgumentsFn)(CommandWords* words, CommandWords* of);
	typedef int (__stdcall *RunFn)(CommandWords* words, DWORD kinds);
	const IsSpaceFn EngineIsSpace = reinterpret_cast<IsSpaceFn>(0x004E4CF0u);
	const ArgumentsFn EngineArguments = reinterpret_cast<ArgumentsFn>(0x004B74F0u);
	const RunFn EngineRun = reinterpret_cast<RunFn>(0x004B7900u);

	SitePatches g_patches;

	// For 0x4B7440.
	void __fastcall Split(CommandWords* words, int, const char* at, const char* end)
	{
		if (!end)
			end = at + std::strlen(at);
		words->Count = 0;
		char* out = words->Text;
		const char* const last = words->Text + kMostText;
		while (at != end)
		{
			while (at != end && EngineIsSpace(*at)) ++at;
			if (at == end || *at == '#')
				return;
			if (words->Count < static_cast<int>(_countof(words->Word)))
				words->Word[words->Count++] = out;
			for (; at != end && !EngineIsSpace(*at) && *at != '#'; ++at)
			{
				if (out >= last)              // the engine goes no further, and does not return
				{
					*out = 0;
					return;
				}
				*out++ = *at;
			}
			*out++ = 0;
		}
	}

	// The files being run: each by the word that named it, which a line inside must not name again. Include
	// names one by itself, not by the word after it (0x4177ED).
	std::vector<std::string> g_running;

	bool Endless(const CommandWords& words, std::string& names)
	{
		if (!words.Count)
			return false;
		names = words.Word[0];
		if (_stricmp(names.c_str(), "DebugBreak") == 0 || _stricmp(names.c_str(), "ReloadAIProfiles") == 0)
			return true;
		for (const std::string& each : g_running)
			if (_stricmp(each.c_str(), names.c_str()) == 0)
				return true;
		return false;
	}

	// For 0x4B7A30.
	int __stdcall RunText(const char* text, int length, CommandWords* of, DWORD kinds)
	{
		int ran = 0;
		const char* const end = text + length;
		for (const char* at = text; at < end;)
		{
			const char* const newline = static_cast<const char*>(std::memchr(at, '\n', end - at));
			const char* const stop = newline ? newline : end;
			CommandWords words;
			words.Count = 0;
			Split(&words, 0, at, stop);
			EngineArguments(&words, of);
			std::string names;
			if (Endless(words, names))
				IDDrawSurface::OutptFmtTxt("[AiProfileGuard] '%.40s' is passed over: it would never end", words.Word[0]);
			else
			{
				g_running.push_back(names);
				ran |= EngineRun(&words, kinds);
				g_running.pop_back();
			}
			at = stop + 1;
		}
		return ran;
	}

}

namespace AiProfileGuard
{
	void Install()
	{
		if (!g_patches.Ready("[AiProfileGuard]", kRelied, "a damaged AI profile"))
			return;
		g_patches.Jump(0x004B7440u, &Split);
		g_patches.Jump(0x004B7A30u, &RunText);
		g_patches.Call(0x004179CFu, &PrintInto<kMostFile>);      // "debugdat\\%s.txt" of a word nobody knows
		if (!g_patches.Placed("[AiProfileGuard]"))
			return;
		IDDrawSurface::OutptFmtTxt("[AiProfileGuard] installed: a damaged AI profile does no harm (0x4B7440, 0x4B7A30)");
	}

	void Shutdown() { g_patches.Remove(); }
}

#endif
