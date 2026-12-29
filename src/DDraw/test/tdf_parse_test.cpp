// Test of TdfParse.h, alone and against the engine's own parser.
//
//   g++ -std=c++14 -O1 -g -fsanitize=address,undefined -fno-sanitize=alignment \
//       tdf_parse_test.cpp -o t && ASAN_OPTIONS=detect_leaks=0 ./t [seed] [rounds]
//       the fixed cases, then random text: no stray access, and nothing leaked
//   cl /EHsc /O2 tdf_parse_test.cpp /link /BASE:0x3C0000 /FIXED                 (32-bit)
//   t --engine TotalA.exe [--list FILE] [seed] [rounds]
//       the same texts, and every file FILE names (one path a line), through the parser in TotalA.exe
//       too: the trees must be the same, or both must refuse with the same words
//
// --engine copies the exe's sections where they belong, a range this program's own image holds free
// for them (nothing else keeps Windows from using it), and calls its parser there. Only its allocator,
// its frees and its fatal box are replaced, so the code that decides what a text means is the game's.

#ifdef _MSC_VER
#define _CRT_SECURE_NO_WARNINGS
#endif
#include "../OtaFile.h"
#include "../TdfParse.h"

#include <cstdio>
#include <cstdlib>
#include <random>
#include <string>

using namespace TdfParse;

static int g_failures = 0;
#define CHECK(c, ...) do { if (!(c)) { if (++g_failures <= 20) { std::printf("FAIL %s:%d: ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::puts(""); } } } while (0)

static long g_blocks = 0;
static void* TDF_PARSE_CALL Take(std::size_t n) { ++g_blocks; return std::malloc(n); }
static void TDF_PARSE_CALL Give(void* p) { if (p) { --g_blocks; std::free(p); } }
static char g_empty[8] = { 1, 0, 0, 0, 0 };
static const Memory g_memory = { Take, Take, Give, g_empty + 4 };
static const std::size_t kDepth = 0x100000 / kStackPerLevel;

// What the engine's destructor 0x4C42A0 frees.
static void Free(Section* s)
{
	Give(s->name);
	for (Section** c = s->sections; c != s->sectionsEnd; ++c) { Free(*c); Give(*c); }
	for (Pair* p = s->pairs; p != s->pairsEnd; ++p) { Detail::Release(g_memory, p->key); Detail::Release(g_memory, p->value); }
	Give(s->sections);
	Give(s->pairs);
}

static std::string Dump(const Section& s)
{
	char sum[16];
	std::snprintf(sum, sizeof(sum), "#%08x", s.checksum);
	std::string out = "[" + std::string(s.name) + sum + "|";
	for (Pair* p = s.pairs; p != s.pairsEnd; ++p) out += std::string(p->key) + "=" + p->value + ";";
	for (Section** c = s.sections; c != s.sectionsEnd; ++c) out += Dump(**c);
	return out + "]";
}

struct Outcome { std::string tree, error; };

static Outcome Ours(const std::string& text)
{
	Section root;
	const Result r = Parse(g_memory, &root, "root", text.c_str(), kDepth);
	Outcome o;
	if (r.error)
		o.error = std::string(r.error) + " - name = '" + r.section + "'";
	else
		o.tree = Dump(root);
	Free(&root);                               // what was read before an error is freed the same way
	return o;
}

#if defined(_WIN32) && !defined(_WIN64)
#include <windows.h>
#include <csetjmp>

// This program is linked at 0x3C0000 and its own sections, which come first, are under 0x40000 bytes,
// so this one covers every section of TotalA.exe, 0x401000..0x52DA58. MapEngine() makes sure.
#pragma section(".room", read, execute)
__declspec(allocate(".room")) static BYTE g_room[0x16E000];

static std::jmp_buf g_fatal;
static std::string g_fatalText;
static void __stdcall Fatal(const char* text) { g_fatalText = text; std::longjmp(g_fatal, 1); }
static void* __cdecl EngineTake(std::size_t n) { return std::malloc(n); }
static void __cdecl EngineGive(void* p) { std::free(p); }

static void Jump(DWORD at, const void* to)
{
	*reinterpret_cast<BYTE*>(at) = 0xE9;
	*reinterpret_cast<DWORD*>(at + 1) = reinterpret_cast<DWORD>(to) - (at + 5);
}

// A crash ends the run with its address, and waits for no debugger.
static LONG WINAPI Crashed(EXCEPTION_POINTERS* e)
{
	std::printf("CRASH %08lx at %p, address %08lx\n", e->ExceptionRecord->ExceptionCode, e->ExceptionRecord->ExceptionAddress,
		static_cast<unsigned long>(e->ExceptionRecord->NumberParameters > 1 ? e->ExceptionRecord->ExceptionInformation[1] : 0));
	std::fflush(stdout);
	TerminateProcess(GetCurrentProcess(), 3);
	return EXCEPTION_EXECUTE_HANDLER;
}

static bool MapEngine(const char* path)
{
	SetUnhandledExceptionFilter(Crashed);
	std::vector<BYTE> f;
	if (FILE* in = std::fopen(path, "rb"))
	{
		std::fseek(in, 0, SEEK_END); f.resize(std::ftell(in)); std::rewind(in);
		f.resize(std::fread(f.data(), 1, f.size(), in)); std::fclose(in);
	}
	if (f.size() < 0x1000)
		return false;
	const IMAGE_NT_HEADERS32* nt = reinterpret_cast<IMAGE_NT_HEADERS32*>(&f[reinterpret_cast<IMAGE_DOS_HEADER*>(&f[0])->e_lfanew]);
	BYTE* const base = reinterpret_cast<BYTE*>(nt->OptionalHeader.ImageBase);
	if (g_room > base + 0x1000 || g_room + sizeof(g_room) < base + nt->OptionalHeader.SizeOfImage)
		return false;
	DWORD old;
	if (!VirtualProtect(g_room, sizeof(g_room), PAGE_EXECUTE_READWRITE, &old))
		return false;
	std::memset(g_room, 0, sizeof(g_room));
	const IMAGE_SECTION_HEADER* s = IMAGE_FIRST_SECTION(nt);
	for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i)
		std::memcpy(base + s[i].VirtualAddress, &f[s[i].PointerToRawData], s[i].SizeOfRawData < s[i].Misc.VirtualSize
			? s[i].SizeOfRawData : s[i].Misc.VirtualSize);
	Jump(0x4D83C0, reinterpret_cast<void*>(&EngineTake));
	Jump(0x4E8890, reinterpret_cast<void*>(&EngineTake));
	Jump(0x4D85A0, reinterpret_cast<void*>(&EngineGive));
	Jump(0x4E8820, reinterpret_cast<void*>(&EngineGive));
	Jump(0x4B6290, reinterpret_cast<void*>(&Fatal));
	return true;
}

static void StripComments(std::string& text)
{
	text.push_back(0);
	reinterpret_cast<void(__stdcall*)(char*)>(0x4C33A0)(&text[0]);
	text.resize(std::strlen(text.c_str()));
}

static Outcome Engines(const std::string& text)
{
	static Section root;
	Outcome o;
	if (setjmp(g_fatal))
	{
		const std::string lead = "Parse error in .TDF File! ", tail = " from file F";
		o.error = g_fatalText;
		if (o.error.compare(0, lead.size(), lead) == 0) o.error.erase(0, lead.size());
		if (o.error.size() > tail.size()) o.error.resize(o.error.size() - tail.size());
		return o;
	}
	typedef void* (__fastcall *Constructor)(Section*, int, const char*, const char*, const char**, const char*);
	reinterpret_cast<Constructor>(0x4C3E40)(&root, 0, "root", text.c_str(), nullptr, "F");
	o.tree = Dump(root);
	reinterpret_cast<void(__fastcall*)(Section*)>(0x4C42A0)(&root);
	return o;
}

// And what the game will do: the engine's destructor on our tree, every block its own.
static void EngineFreesOurs(const std::string& text)
{
	static const Memory memory = { EngineTake, EngineTake, EngineGive, reinterpret_cast<char*>(0x50A77C) };
	Section root;
	const DWORD before = *reinterpret_cast<DWORD*>(0x50A778);
	if (Parse(memory, &root, "root", text.c_str(), kDepth).error)
		return;
	reinterpret_cast<void(__fastcall*)(Section*)>(0x4C42A0)(&root);
	CHECK(*reinterpret_cast<DWORD*>(0x50A778) == before, "the shared empty string's count moved");
	CHECK(!root.sections && !root.pairs, "the destructor left the arrays");
}
#endif

static bool g_engine = false;
static long g_compared = 0, g_refused = 0;

static Outcome Run(const std::string& text, const char* what)
{
	const Outcome ours = Ours(text);
#if defined(_WIN32) && !defined(_WIN64)
	if (g_engine)
	{
		const Outcome theirs = Engines(text);
		++g_compared;
		g_refused += !theirs.error.empty();
		CHECK(ours.tree == theirs.tree && ours.error == theirs.error, "%s differs\n  text   %.300s\n  ours   %.300s %s\n  engine %.300s %s",
			what, text.c_str(), ours.tree.c_str(), ours.error.c_str(), theirs.tree.c_str(), theirs.error.c_str());
		EngineFreesOurs(text);
	}
#endif
	(void)what;
	return ours;
}

static std::string Nested(std::size_t sections)
{
	std::string text;
	for (std::size_t i = 0; i < sections; ++i) text += "[a]{";
	return text + std::string(sections, '}');
}

static void Fixed()
{
	struct Case { const char* text; const char* pairs; const char* error; };
	static const Case cases[] = {
		{ "", "", nullptr }, { " \r\n\t", "", nullptr },
		{ "a=1;", "a=1;", nullptr }, { " a b = 1 2 ; ", "a b=1 2;", nullptr }, { "a=;=b;", "=b;a=;", nullptr },
		{ "b=2;a=1;", "a=1;b=2;", nullptr },
		{ "a=1;a=2;", "a=2;", nullptr },                     // the last one wins
		{ "a=1;A=2;", "A=2;a=1;", nullptr },                 // in front, and found first
		{ "a=1;A=2;a=3;", "a=3;A=2;a=1;", nullptr },
		{ "a=1;}b=2;", "a=1;", nullptr },                    // a '}' too many ends the file
		{ "a\n[b]=1;", "a\n[b]=1;", nullptr }, { "a=1=2;", "a=1=2;", nullptr }, { "a={;", "a={;", nullptr },
		{ "a", nullptr, kNoEquals }, { "a=1", nullptr, kNoSemicolon }, { "[a", nullptr, kNoBracket },
		{ "[a]", nullptr, kNoOpen }, { "[a]b{}", nullptr, kNoOpen }, { "[a]{", nullptr, kNoClose }, { "[a]{b=1;", nullptr, kNoClose },
	};
	for (const Case& c : cases)
	{
		const Outcome o = Run(c.text, "a fixed case");
		if (c.error)
			CHECK(o.error.compare(0, std::strlen(c.error), c.error) == 0, "'%s' gave '%s' %s", c.text, o.error.c_str(), o.tree.c_str());
		else
			CHECK(o.error.empty() && o.tree.substr(o.tree.find('|')) == "|" + std::string(c.pairs) + "]", "'%s' gave '%s' %s", c.text, o.tree.c_str(), o.error.c_str());
	}
	for (const char* text : { "[a]{}", "[a]{ }", "[ a b ]\r\n{\r\n\tx=1;\r\n}\r\n[a]{}[]{}", "[a]{[b]{c=1;}[b]{c=2;}d=3;}e=4;", "[a]b]{}", "[a]{}}[b]{}" })
		Run(text, "a fixed case");
	// As deep as the engine's stack goes; the engine itself is asked only for what it can do.
	CHECK(Ours(Nested(kDepth - 1)).error.empty(), "the deepest text the engine reads is refused");
	CHECK(Ours(Nested(kDepth)).error.compare(0, std::strlen(kTooDeep), kTooDeep) == 0, "a text too deep is not refused");
	CHECK(Ours(Nested(200000)).error.compare(0, std::strlen(kTooDeep), kTooDeep) == 0, "a text far too deep is not refused");
	Run(Nested(400), "400 levels");
	// A section name of any length is kept, and one in an error is only pointed at.
	const std::string longName(100000, 'n');
	CHECK(Run("[" + longName + "]{}", "a long name").error.empty(), "a long name is refused");
	CHECK(Ours("[" + longName + "]{x").error.size() > longName.size(), "a long name in an error");
}

static void Fuzz(unsigned seed, int rounds)
{
	std::mt19937 rng(seed);
	const auto pick = [&](unsigned n) { return static_cast<unsigned>(rng() % n); };
	static const char* const words[] = { "a", "A", "b", "ab", "aB", "unit", "Unit", "z z", "\xe9", "\xc9", "" };
	static const char* const bits[] = { " ", "\n", "\t", "\r\n", "[", "]", "{", "}", "=", ";", "a", "B", "/", "*", "//", "\x80", "}" };
	std::string text;
	const auto section = [&](const auto& self, int depth) -> void
	{
		for (unsigned n = pick(6); n; --n)
			if (depth < 5 && pick(3) == 0)
			{
				text += std::string("[") + words[pick(11)] + "]" + (pick(2) ? "\r\n\t" : "") + "{";
				self(self, depth + 1);
				text += "}";
			}
			else
				text += std::string(pick(2) ? "\r\n" : "") + words[pick(11)] + (pick(2) ? " =" : "=") + words[pick(11)] + ";";
	};
	for (int i = 0; i < rounds; ++i)
	{
		text.clear();
		if (i % 4)
			section(section, 0);
		for (unsigned n = i % 4 == 0 ? pick(30) : i % 4 == 1 ? 0 : 1 + pick(3); n; --n)
		{
			const std::size_t at = pick(static_cast<unsigned>(text.size()) + 1);
			if (pick(3) == 0 && at < text.size()) text.erase(at, 1 + pick(4));
			else text.insert(at, bits[pick(17)]);
		}
		Run(text, "a random text");
	}
}

// OtaFile::Check: each limit at the last value the engine holds, and one past it.
static const char* CheckMap(const std::string& header, bool campaign = false)
{
	Section root;
	const Result r = Parse(g_memory, &root, "root", header.c_str(), kDepth);
	CHECK(!r.error, "a map's text: %s", r.error);
	const char* const why = OtaFile::Check(root, campaign);
	Free(&root);
	return why;
}

static void Maps()
{
	const auto map = [](const std::string& in) { return "[GlobalHeader]{" + in + "}"; };
	CHECK(CheckMap("") && CheckMap("[Header]{}"), "a map with no header passes");
	CHECK(!CheckMap(map("")) && !CheckMap("[globalheader]{}"), "an empty header is refused");
	CHECK(!CheckMap(map("memory=" + std::string(5000, 'm') + ";brief=" + std::string(5000, 'b') + ";")), "a text that is only cut is refused");
	for (const OtaFile::Objective& o : OtaFile::kObjectives)
	{
		const std::string fits(o.most, 'A'), tail = o.letters ? ",10,20,30" : "";
		CHECK(!CheckMap(map(std::string(o.key) + "=" + fits + tail + ";")), "%s: the longest name is refused", o.key);
		CHECK(CheckMap(map(std::string(o.key) + "=" + fits + "A" + tail + ";")), "%s: a name too long passes", o.key);
		CHECK(!CheckMap(map(std::string(o.key) + "=;")), "%s: an empty one is refused", o.key);
	}
	CHECK(!CheckMap(map("KillUnitType=ARMCOM" + std::string(100, '1') + ";")), "only the letters of a name count");
	CHECK(!CheckMap(map("minwindspeed=5;maxwindspeed=4;")), "a skirmish map is refused for its wind");
	CHECK(CheckMap(map("minwindspeed=5;maxwindspeed=4;"), true) && CheckMap(map("minwindspeed=1;maxwindspeed=4294967296;"), true), "a mission with no range of wind passes");
	CHECK(!CheckMap(map("minwindspeed=5;maxwindspeed=5;"), true) && !CheckMap(map("minwindspeed=5;maxwindspeed=3;"), true) && !CheckMap(map(""), true), "a mission is refused for its wind");
}

int main(int argc, char** argv)
{
	const char* exe = nullptr;
	const char* list = nullptr;
	unsigned seed = 1;
	int rounds = 200000, plain = 0;
	for (int i = 1; i < argc; ++i)
		if (!std::strcmp(argv[i], "--engine") && i + 1 < argc) exe = argv[++i];
		else if (!std::strcmp(argv[i], "--list") && i + 1 < argc) list = argv[++i];
		else (plain++ ? rounds = std::atoi(argv[i]) : static_cast<int>(seed = std::strtoul(argv[i], nullptr, 10)));
	if (exe || list)
	{
#if defined(_WIN32) && !defined(_WIN64)
		if (!exe || !MapEngine(exe)) { std::puts("the exe could not be mapped"); return 2; }
		g_engine = true;
#else
		std::puts("--engine needs the 32-bit Windows build");
		return 2;
#endif
	}
	Maps();
	Fixed();
	const long afterFixed = g_compared;
	Fuzz(seed, rounds);
	std::printf("%ld fixed and %ld random texts compared with the engine, %ld of them refused by it\n",
		afterFixed, g_compared - afterFixed, g_refused);
#if defined(_WIN32) && !defined(_WIN64)
	if (list)
	{
		long files = 0, refused = 0;
		char path[2048];
		FILE* in = std::fopen(list, "r");
		if (!in) { std::puts("no list"); return 2; }
		while (std::fgets(path, sizeof(path), in))
		{
			path[std::strcspn(path, "\r\n")] = 0;
			FILE* f = std::fopen(path, "rb");
			CHECK(f, "cannot open %s", path);
			if (!f) continue;
			std::string text;
			char part[65536];
			for (std::size_t n; (n = std::fread(part, 1, sizeof(part), f)) > 0;) text.append(part, n);
			std::fclose(f);
			StripComments(text);
			const Outcome o = Run(text, path);
			++files;
			if (!o.error.empty()) { ++refused; std::printf("refused by both: %s: %.200s\n", path, o.error.c_str()); }
		}
		std::fclose(in);
		std::printf("%ld files compared with the engine, %ld refused by both\n", files, refused);
	}
#endif
	std::printf(g_failures ? "%d FAILURES\n" : "all passed\n", g_failures);
	return g_failures != 0;
}
