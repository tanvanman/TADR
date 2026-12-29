// Offline test of PaletteFile.h: what the engine copies from a palette or colour table is never more than the file,
// and is the file's own bytes when it is whole.
//
//   g++ -std=c++14 -O1 -g -fsanitize=address,undefined palette_file_test.cpp -o t && ./t [seed] [rounds]
//   cl /EHsc /O2 palette_file_test.cpp
//   ./t --files FILE...     each a real .PAL, .ALP, .SHD or .LHT: whole, and the same bytes as the engine copies
//
// The file is in a block of its own size, as the engine's read gives it (0x4BBE50), so that ASan sees a read past it.

#include "../PaletteFile.h"

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <memory>
#include <random>
#include <string>
#include <vector>

typedef std::vector<std::uint8_t> Bytes;

static int g_failures = 0;
#define CHECK(c, ...) do { if (!(c)) { ++g_failures; std::printf("FAIL %s:%d: ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::puts(""); } } while (0)

static void One(const Bytes& file, std::size_t size, std::mt19937& r)
{
	std::unique_ptr<std::uint8_t[]> read(new std::uint8_t[file.size() ? file.size() : 1]);
	if (!file.empty()) std::memcpy(read.get(), file.data(), file.size());
	Bytes fallback(size);
	for (auto& b : fallback) b = static_cast<std::uint8_t>(r());
	Bytes table = fallback;
	const bool whole = PaletteFile::Overlay(read.get(), file.size(), table.data(), size);
	CHECK(whole == (file.size() >= size), "whole %d for %zu of %zu", whole, file.size(), size);
	const std::size_t taken = (std::min)(file.size(), size);
	CHECK(!taken || std::memcmp(table.data(), file.data(), taken) == 0, "the file's bytes are not first");
	CHECK(std::memcmp(table.data() + taken, fallback.data() + taken, size - taken) == 0, "the rest is not the game's own");
}

static Bytes ReadFile(const char* path)
{
	std::ifstream in(path, std::ios::binary);
	return Bytes(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

static std::size_t SizeOf(const std::string& path)
{
	std::string ext = path.substr(path.rfind('.') + 1);
	for (auto& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
	if (ext == "pal") return PaletteFile::kPalette;
	if (ext == "alp") return PaletteFile::kAlpha;
	if (ext == "shd") return PaletteFile::kShade;
	if (ext == "lht") return PaletteFile::kLight;
	return 0;
}

static int RunFiles(int count, char** paths)
{
	std::mt19937 r(1);
	for (int i = 0; i < count; ++i)
	{
		const std::size_t size = SizeOf(paths[i]);
		if (!size) { std::printf("%s: not a palette or table, skipped\n", paths[i]); continue; }
		const Bytes f = ReadFile(paths[i]);
		Bytes table(size, 0xCD);
		const bool whole = PaletteFile::Overlay(f.data(), f.size(), table.data(), size);
		CHECK(whole && std::memcmp(table.data(), f.data(), size) == 0, "%s: not the engine's bytes", paths[i]);
		One(f, size, r);
		std::printf("%s: %zu bytes, %s\n", paths[i], f.size(), whole ? "whole, unchanged" : "SHORT");
	}
	std::printf("%s\n", g_failures ? "FAILED" : "all passed");
	return g_failures ? 1 : 0;
}

int main(int argc, char** argv)
{
	if (argc > 1 && !std::strcmp(argv[1], "--files")) return RunFiles(argc - 2, argv + 2);
	const unsigned seed = argc > 1 ? static_cast<unsigned>(std::strtoul(argv[1], nullptr, 10)) : 1u;
	const int rounds = argc > 2 ? std::atoi(argv[2]) : 20000;
	std::mt19937 r(seed);
	const std::size_t sizes[] = { PaletteFile::kPalette, PaletteFile::kAlpha, PaletteFile::kShade, PaletteFile::kLight };
	for (int i = 0; i < rounds && g_failures < 20; ++i)
	{
		const std::size_t size = sizes[r() % 4];
		const std::size_t length = r() % 4 == 0 ? size + r() % 64 : r() % 3 == 0 ? size : r() % size;
		Bytes f(length);
		for (auto& b : f) b = static_cast<std::uint8_t>(r());
		One(f, size, r);
	}
	std::printf("seed %u, %d rounds: %s\n", seed, rounds, g_failures ? "FAILED" : "all passed");
	return g_failures ? 1 : 0;
}
