// tadrpipe: a line relay between stdin/stdout and tdraw's debug pipe (\\.\pipe\tadr-debug).
//
// Built only for developer builds that define TADR_DEBUG_PIPE. Each line read from stdin is sent to
// the pipe, and the one-line reply is written to stdout and flushed. It exists so that a client
// which cannot open a Windows named pipe itself -- a script on the Linux side of Wine, say -- can
// run `wine tadrpipe.exe` in the game's prefix and talk to the pipe through its standard streams.
//
//   tadrpipe [connect-timeout-seconds [pipe-name]]
//     the timeout defaults to 60 s (the pipe exists once tdraw has started); the name to
//     TADR_PIPE_NAME, else tadr-debug -- the name tdraw serves under the same rule
//
// Exit codes: 0 stdin closed, 2 could not connect, 3 the pipe closed.

#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace
{
	char kPipeName[128] = "\\\\.\\pipe\\tadr-debug";

	HANDLE Connect(DWORD timeoutMs)
	{
		const DWORD deadline = GetTickCount() + timeoutMs;
		for (;;)
		{
			HANDLE pipe = CreateFileA(kPipeName, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
			if (pipe != INVALID_HANDLE_VALUE)
				return pipe;
			if (static_cast<LONG>(GetTickCount() - deadline) >= 0)
				return INVALID_HANDLE_VALUE;
			if (GetLastError() == ERROR_PIPE_BUSY)
				WaitNamedPipeA(kPipeName, 1000);
			else
				Sleep(250);
		}
	}

	// One reply line from the pipe, without its newline. False when the pipe closed.
	bool ReadReply(HANDLE pipe, std::string& pending, std::string& line)
	{
		for (;;)
		{
			const size_t nl = pending.find('\n');
			if (nl != std::string::npos)
			{
				line.assign(pending, 0, nl);
				pending.erase(0, nl + 1);
				return true;
			}
			char buf[4096];
			DWORD got = 0;
			if (!ReadFile(pipe, buf, sizeof(buf), &got, nullptr) || got == 0)
				return false;
			pending.append(buf, got);
		}
	}
}

int main(int argc, char** argv)
{
	const DWORD timeoutMs = static_cast<DWORD>((argc > 1 ? std::atoi(argv[1]) : 60) * 1000);
	char env[96];
	DWORD n = GetEnvironmentVariableA("TADR_PIPE_NAME", env, sizeof(env));
	const char* name = argc > 2 ? argv[2] : (n && n < sizeof(env) ? env : nullptr);
	if (name)
		_snprintf_s(kPipeName, sizeof(kPipeName), _TRUNCATE, "\\\\.\\pipe\\%s", name);
	HANDLE pipe = Connect(timeoutMs);
	if (pipe == INVALID_HANDLE_VALUE)
	{
		std::fprintf(stderr, "tadrpipe: no %s after %lu ms (error %lu)\n", kPipeName, timeoutMs, GetLastError());
		return 2;
	}
	std::fputs("OK connected\n", stdout);
	std::fflush(stdout);

	std::string pending, reply;
	char line[4096];
	while (std::fgets(line, sizeof(line), stdin))
	{
		size_t n = std::strcspn(line, "\r\n");
		line[n] = '\n';
		DWORD written = 0;
		if (!WriteFile(pipe, line, static_cast<DWORD>(n + 1), &written, nullptr) || !ReadReply(pipe, pending, reply))
		{
			std::fputs("ERR pipe closed\n", stdout);
			std::fflush(stdout);
			CloseHandle(pipe);
			return 3;
		}
		std::fputs(reply.c_str(), stdout);
		std::fputc('\n', stdout);
		std::fflush(stdout);
	}
	CloseHandle(pipe);
	return 0;
}
