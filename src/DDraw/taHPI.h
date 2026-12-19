#pragma once
class InlineSingleHook;
struct tagInlineX86StackBuffer;
typedef struct tagInlineX86StackBuffer * PInlineX86StackBuffer;

typedef void (__stdcall * _InitTAHPIAry)(void);
typedef char * (__stdcall * _readfile_HPI)(char *FilePath, unsigned int *ReadLen_Ptr);
// Signed: for a loose file 0x4BBD00 returns what the CRT's _filelength (0x4E79D0) does, which is -1
// for a file whose length cannot be read. Typed unsigned, that became 0xFFFFFFFF.
typedef int (__stdcall * _filelen_HPI)(OPENTAFILE *TAFILE);
typedef unsigned int (__stdcall * _filelength_HPI)(char *FilePath);
typedef int (__stdcall * _fclose_HPI)(OPENTAFILE *TAFile);
// Signed: 0x4BB7C0 returns the number of bytes read, or -1 when the read fails.
typedef int (__stdcall * _read_HPI) (OPENTAFILE * TAFile , void *DstBuf, int len);
typedef OPENTAFILE * (__stdcall * _fopen_HPI)(char *FilePath, char *Mode);


extern _fopen_HPI fopen_HPI;
extern _read_HPI read_HPI;
extern _fclose_HPI fclose_HPI;
extern _filelength_HPI filelength_HPI;
extern _filelen_HPI filelen_HPI;
extern _readfile_HPI readfile_HPI;//freeTAMem for free the rtn buf
extern _InitTAHPIAry InitTAHPIAry;

class _TAHPI
{
private:
	InlineSingleHook * TADontInit_ISH;
public:
	_TAHPI (BOOL Inited);
	~_TAHPI ();

	POPENTAFILE fopen(char *FilePath, char *Mode);
	int read ( POPENTAFILE TAFile , void *DstBuf, int len);
	int fclose (POPENTAFILE TAFile);
	int filelen (POPENTAFILE TAFILE);          // -1 when the length cannot be read
	unsigned int filelength (char *FilePath);
	char * readfile (char * FilePath, unsigned int *ReadLen_Ptr);
	void free_readfile ( char * mem_ptr);
};

int __stdcall TADontInit(PInlineX86StackBuffer X86StrackBuffer);

extern _TAHPI * TAHPI;

