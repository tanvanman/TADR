#pragma once

#include "config.h"

#if TDF_GUARD_ENABLE

// gamedata\translate.tdf: the engine looks its own words up there (0x4C5740) and gets up to 254 characters,
// which many callers copy or print into less, and ten use as the format of a print. Here each of them gets
// as much as it has room for, and as a format only a text with the conversions of the original.
namespace TranslationGuard
{
	void Install();
	void Shutdown();
}

#endif
