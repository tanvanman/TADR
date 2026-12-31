#include "ArchiveGuard.h"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <memory>
#include <new>
#include <string>

#include "EngineFiles.h"
#include "HpiFile.h"
#include "SitePatches.h"
#include "TellOnce.h"
#include "iddrawsurface.h"

namespace
{
	const StockRange kRelied[] = {
		// Less the five bytes at 0x4BB332 and at 0x4BB3A7, where ChallengeResponse notes the file and goes on.
		{ 0x004BB2E0u, 0x052u, 0xB9B1248Eu, "the opening of a file" },
		{ 0x004BB337u, 0x070u, 0x28F6511Bu, "the opening of a file" },
		{ 0x004BB3ACu, 0x12Eu, 0x8594132Au, "the opening of a file" },
		{ 0x004BB4E0u, 0x0C6u, 0x2A51101Bu, "the search of an archive for a file" },
		{ 0x004BB5D0u, 0x07Cu, 0x7E666AD2u, "the closing of a file" },
		{ 0x004BB710u, 0x087u, 0x688A23DDu, "the place in a file" },
		{ 0x004BB7C0u, 0x412u, 0xBD39DAD9u, "the reading of a file" },
		{ 0x004BBE50u, 0x195u, 0x59D1CDBEu, "the reading of a whole file" },
		{ 0x004BDD70u, 0x2FAu, 0xC98E1962u, "the opening of an archive" },
		{ 0x004D83B0u, 0x09Bu, 0xAC6031CAu, "the taking of memory" },
		{ 0x004D8E50u, 0x010u, 0x788F1600u, "the handler of missing memory" },
	};

	typedef DWORD (__cdecl *StreamReadFn)(void* out, DWORD size, DWORD count, TAStdioFile* stream);
	typedef int (__cdecl *StreamSeekFn)(TAStdioFile* stream, long at, int from);
	typedef long (__cdecl *LengthFn)(int handle);
	const StreamReadFn EngineStreamRead = reinterpret_cast<StreamReadFn>(0x004E5BC0u);
	const StreamSeekFn EngineStreamSeek = reinterpret_cast<StreamSeekFn>(0x004E7530u);
	const LengthFn EngineStreamLength = reinterpret_cast<LengthFn>(0x004E79D0u);   // the C library's _filelength

	SitePatches g_patches;

	DWORD Length(TAStdioFile* stream)
	{
		const long length = EngineStreamLength(stream->Handle);
		return length == -1 ? 0 : static_cast<DWORD>(length);
	}

	// Each archive and each file of one, the first time only: the engine opens them again and again, the
	// archives it has not got at every start of a level.
	void Damaged(const std::string& archive, const char* file, const char* what)
	{
		static TellOnce told;
		if (told.First(archive + "|" + file))
			IDDrawSurface::OutptFmtTxt("[ArchiveGuard] %.200s%s%.200s: %s", archive.c_str(), *file ? ", " : "", file, what);
	}

	// Null: the directory cannot be used. A block of the engine's, which frees it with the archive.
	BYTE* ReadDirectory(TAStdioFile* stream, const char* path)
	{
		BYTE header[HpiFile::kHeader] = {};
		EngineStreamSeek(stream, 0, SEEK_SET);
		EngineStreamRead(header, 1, sizeof(header), stream);
		const DWORD length = Length(stream);
		// A size past the end of the archive promises nothing that is there.
		const DWORD size = (std::min)(static_cast<DWORD>(LeBytes::Read32(header + HpiFile::kOffSize)), length);
		if (size < sizeof(header))
			return nullptr;

		BYTE* const block = static_cast<BYTE*>(AllocOrNull("HAPI directory", size + 1));
		if (!block)
			return nullptr;
		EngineStreamSeek(stream, 0, SEEK_SET);
		const DWORD got = EngineStreamRead(block, 1, size, stream);
		const BYTE key = HpiFile::Key(header[HpiFile::kOffKey]);
		if (got == size)
		{
			block[size] = 0;
			block[HpiFile::kOffKey] = key;                   // where every read of a file looks for it
			HpiFile::Unscramble(block + sizeof(header), size - sizeof(header), key, sizeof(header));
			try
			{
				HpiFile::Directory directory(block, size, reinterpret_cast<DWORD>(block), length);
				if (directory.Ready())
				{
					if (directory.dropped)
						Damaged(path, "", (std::to_string(directory.dropped) + " damaged entries left out").c_str());
					return block;
				}
			}
			catch (const std::bad_alloc&) {}
		}
		EngineFree(block);
		return nullptr;
	}

	bool __stdcall OpenDirectory(HPIArchive* archive)
	{
		archive->Directory = ReadDirectory(archive->Stream, archive->Path);
		if (!archive->Directory)
			Damaged(archive->Path, "", "its directory is damaged, and it is not opened");
		return archive->Directory != nullptr;
	}

	// For 0x4BDEF4, the header and the trailer being an archive's: ebp the archive, ebx its stream. What
	// follows there reads the directory and makes pointers of its offsets, up to 0x4BDFDD; 0x4BDED6 gives up.
	const DWORD g_opened = 0x004BDFDDu, g_notOpened = 0x004BDED6u;
	__declspec(naked) void OpenDirectoryStub()
	{
		__asm
		{
			push  ebp
			call  OpenDirectory
			test  al, al
			jz    damaged
			jmp   dword ptr [g_opened]
		damaged:
			jmp   dword ptr [g_notOpened]
		}
	}

	// What the opening of a file answers when it found it in an archive: the file, or null.
	OPENTAFILE* __stdcall Opened(OPENTAFILE* file)
	{
		const HPIStoredFile& stored = *file->Stored;
		if (!stored.Packed)
			return file;
		const DWORD pieces = HpiFile::Pieces(stored.Size);
		if (HpiFile::Whole(reinterpret_cast<const std::uint32_t*>(file->PieceSizes), pieces, stored.DataOffset + pieces * 4, Length(file->Archive->Stream)))
			return file;
		Damaged(file->Archive->Path, file->FilePath, "the table of its pieces is damaged, and it counts as missing");
		fclose_HPI(file);
		return nullptr;
	}
	__declspec(naked) void OpenedStub()         // for 0x4BB4BF, the end of 0x4BB2E0: ebp the file
	{
		__asm
		{
			push  ebp
			call  Opened
			pop   edi
			pop   esi
			pop   ebp
			pop   ebx
			ret   8
		}
	}

	// The piece `index` of a file, unpacked into a block of the engine's, which its seek and its close free.
	// Null, with `why`, when it is damaged.
	BYTE* ReadPiece(const OPENTAFILE& file, int index, const char*& why)
	{
		HPIArchive& archive = *file.Archive;
		const int pieces = HpiFile::Pieces(file.Stored->Size);
		DWORD at = file.Stored->DataOffset + pieces * 4;
		for (int i = 0; i < index; ++i)
			at += file.PieceSizes[i];
		const DWORD size = file.PieceSizes[index];

		const std::unique_ptr<BYTE[]> packed(new (std::nothrow) BYTE[size]);
		why = "there is no memory for it";
		if (!packed)
			return nullptr;
		EngineStreamSeek(archive.Stream, at, SEEK_SET);
		const DWORD got = EngineStreamRead(packed.get(), 1, size, archive.Stream);
		archive.Position = at + got;
		why = "the archive ends before it";
		if (got != size)
			return nullptr;
		HpiFile::Unscramble(packed.get(), size, archive.Directory[HpiFile::kOffKey], at);
		BYTE* const out = static_cast<BYTE*>(EngineAlloc("HAPI piece", HpiFile::kPiece));
		why = HpiFile::Unpack(out, packed.get(), size);
		if (!why)
			return out;
		EngineFree(out);
		return nullptr;
	}

	// For 0x4BBF3C, the room for a whole file; without it the file counts as missing (0x4BBF52). Two bytes more than
	// it has: at the end of a compressed picture the engine reads the length of one more row (0x4CC575).
	void* __cdecl FileRoom(const char* tag, DWORD bytes) { return AllocOrNull(tag, bytes + 2); }

	// 0x4BB7C0: how many bytes were read, -1 when none could be.
	int __stdcall Read(OPENTAFILE* file, BYTE* out, int wanted)
	{
		if (!out)                                    // from FileRoom
		{
			const char* const what = "there is no memory for the whole of it, and it counts as missing";
			file->Archive ? Damaged(file->Archive->Path, file->FilePath, what) : Damaged(file->FilePath, "", what);
			return -1;
		}
		if (!file->Archive)
			return EngineStreamRead(out, 1, wanted, file->Loose);
		const HPIStoredFile& stored = *file->Stored;
		// A place before the file or past its end, and a read of nothing, which the engine goes round 65536 times.
		if (file->Position < 0 || file->Position >= stored.Size || wanted <= 0)
			return 0;
		wanted = (std::min)(wanted, stored.Size - file->Position);

		if (!stored.Packed)
		{
			HPIArchive& archive = *file->Archive;
			const DWORD at = stored.DataOffset + file->Position;
			if (at != archive.Position)
				EngineStreamSeek(archive.Stream, at, SEEK_SET);
			const int got = EngineStreamRead(out, 1, wanted, archive.Stream);
			HpiFile::Unscramble(out, got, archive.Directory[HpiFile::kOffKey], at);
			file->Position += got;
			archive.Position = at + got;
			return got;
		}

		for (int done = 0; done < wanted; )
		{
			if (!file->Piece)
			{
				const char* why;
				const int index = file->Position / HpiFile::kPiece;
				file->Piece = ReadPiece(*file, index, why);
				if (!file->Piece)
				{
					Damaged(file->Archive->Path, file->FilePath, ("its piece " + std::to_string(index) + " cannot be read: " + why).c_str());
					std::memset(out, 0, wanted);             // not every caller looks at the -1
					return -1;
				}
			}
			const int from = file->Position % HpiFile::kPiece;
			const int count = (std::min)(wanted - done, static_cast<int>(HpiFile::kPiece) - from);
			std::memcpy(out + done, file->Piece + from, count);
			done += count;
			// Frees the piece when the next one is another.
			EngineSeek(file, file->Position + count);
		}
		return wanted;
	}
}

// The directory the open leaves in memory (tamem.h's HPI types) is the file's, as this guard checks it.
static_assert(sizeof(HPIDirectoryEntry) == HpiFile::kEntry && sizeof(HPIDirectory) == HpiFile::kFolder
	&& offsetof(HPIDirectoryBlock, Root) == HpiFile::kOffRoot && sizeof(HPIStoredFile) == HpiFile::kFile,
	"the directory as the archive guard checks it");

namespace ArchiveGuard
{
	void Install()
	{
		if (!g_patches.Ready("[ArchiveGuard]", kRelied, "a damaged archive"))
			return;
		g_patches.Jump(0x004BDEF4u, &OpenDirectoryStub);
		g_patches.Jump(0x004BB4BFu, &OpenedStub);
		g_patches.Jump(0x004BB7C0u, &Read);
		g_patches.Call(0x004BBF3Cu, &FileRoom);
		if (!g_patches.Placed("[ArchiveGuard]"))
			return;
		IDDrawSurface::OutptFmtTxt("[ArchiveGuard] installed: archives are checked as they are opened and unpacked (0x4BB4BF, 0x4BB7C0, 0x4BBF3C, 0x4BDEF4)");
	}

	void Shutdown() { g_patches.Remove(); }
}
