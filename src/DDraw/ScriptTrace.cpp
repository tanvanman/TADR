#include "ScriptTrace.h"
#if defined(TADR_DEBUG_PIPE) && COB_INTERPRETER_ENABLE
#include <stdarg.h>
#include <stdio.h>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include "oddraw.h"
#include "CobVm.h"
#include "tamem.h"
#include "tafunctions.h"

bool ScriptTrace::g_on = false;

namespace
{
	const int kPieceWords = 7;

	FILE* s_file = nullptr;
	int s_tick = -1;
	std::unordered_map<const unsigned char*, std::vector<int32_t>> s_poses;     // by script object: its pieces at its last tick
	std::unordered_set<const unsigned char*> s_named;                           // those whose U line is written

	Object3doStruct* ModelOf(const unsigned char* cob)
	{
		return *reinterpret_cast<Object3doStruct* const*>(cob + CobVm::kModel);
	}

	// The unit's index in the engine's array; -1 for a script object with no unit yet.
	int UnitOf(const unsigned char* cob)
	{
		const Object3doStruct* model = ModelOf(cob);
		return model && model->ThisUnit ? (int)model->ThisUnit->UnitInGameIndex : -1;
	}

	// `tick unit `, after the unit's type at its first line.
	void Head(const unsigned char* cob)
	{
		const int tick = (*TAmainStruct_PtrPtr)->GameTime, unit = UnitOf(cob);
		if (unit >= 0 && s_named.insert(cob).second)
		{
			const UnitDefStruct* type = ModelOf(cob)->ThisUnit->UnitType;
			fprintf(s_file, "%d %d U %.31s\n", tick, unit, type ? type->UnitName : "");
		}
		fprintf(s_file, "%d %d ", tick, unit);
	}
}

std::string ScriptTrace::Command(const std::string& verb, const std::string& file)
{
	if (verb == "stop")
	{
		g_on = false;
		if (s_file)
			fclose(s_file);
		s_file = nullptr;
		s_poses.clear();
		s_named.clear();
		return "OK stopped";
	}
	if (verb != "start" || file.empty() || file.find("..") != std::string::npos || file.find_first_of(":/\\") != std::string::npos)
		return "ERR script_trace start <file in the game folder> | script_trace stop";
	if (s_file)
		fclose(s_file);
	s_poses.clear();
	s_named.clear();
	if (fopen_s(&s_file, file.c_str(), "wb")) s_file = NULL;
	if (!s_file)
		return "ERR cannot write " + file;
	setvbuf(s_file, nullptr, _IOFBF, 1 << 16);
	g_on = true;
	return "OK tracing";
}

void ScriptTrace::Line(const unsigned char* cob, const char* format, ...)
{
	if (!s_file)
		return;
	Head(cob);
	va_list args;
	va_start(args, format);
	vfprintf(s_file, format, args);
	va_end(args);
	fputc('\n', s_file);
}

void ScriptTrace::Pose(const unsigned char* cob)
{
	Object3doStruct* model = ModelOf(cob);
	if (!s_file || !model || !model->ThisUnit)
		return;
	const int pieces = model->NumParts;
	std::vector<int32_t>& was = s_poses[cob];
	const bool first = was.size() != (size_t)pieces * kPieceWords;
	if (first)
		was.assign((size_t)pieces * kPieceWords, 0);
	const PrimitiveStruct* p = reinterpret_cast<const PrimitiveStruct*>(reinterpret_cast<const unsigned char*>(model) + sizeof(Object3doStruct));
	for (int i = 0; i < pieces; ++i, ++p)
	{
		const int32_t now[kPieceWords] = { p->XPos, p->ZPos, p->YPos, p->XTurn, p->ZTurn, p->YTurn, p->Flags & (PrimitiveShown | PrimitiveCached | PrimitiveShaded) };
		int32_t* old = &was[(size_t)i * kPieceWords];
		if (!first && !memcmp(old, now, sizeof now))
			continue;
		memcpy(old, now, sizeof now);
		Head(cob);
		fprintf(s_file, "P %d %d %d %d %d %d %d %d\n", i, now[0], now[1], now[2], now[3], now[4], now[5], now[6]);
	}
	const int tick = (*TAmainStruct_PtrPtr)->GameTime;
	if (tick != s_tick && !(tick & 0x1F))       // a crash loses a second of lines at most
		fflush(s_file);
	s_tick = tick;
}

void ScriptTrace::Gone(const unsigned char* cob)
{
	if (!s_named.count(cob))
		return;
	Line(cob, "Z");
	s_named.erase(cob);
	s_poses.erase(cob);
}

// `D where value`: where is the callback's place in the unit's own record, which tells a weapon's
// aim from another's (each weapon slot holds its own: docs/engine-map/units.md), or -1 outside it.
void ScriptTrace::Done(const unsigned char* cob, unsigned callback, int value)
{
	const Object3doStruct* model = ModelOf(cob);
	const unsigned unit = model ? reinterpret_cast<unsigned>(model->ThisUnit) : 0;
	const int where = unit && callback >= unit && callback < unit + sizeof(UnitStruct) ? (int)(callback - unit) : -1;
	Line(cob, "D %d %d", where, value);
}
#endif
