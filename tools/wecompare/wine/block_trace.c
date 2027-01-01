/* Which basic blocks a run of the real resourcecompiler64.exe reaches: a breakpoint on every block start, taken out
 * again when it is hit once, so a run is about as fast as without.
 *
 *   block_trace.exe <blocks.txt> <out.txt> <exe> <args...>
 *
 * blocks.txt: "<function> <start> <end>" in hex per line, addresses for the image base 140000000. The starts reached
 * are appended to out.txt. Built by we_compile.sh (WE_COMPILE_TRACE):
 *   python3 -m ziglang cc -target x86_64-windows-gnu -O2 -municode -o block_trace.exe block_trace.c
 */
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>
#include <windows.h>

#define IMAGE 0x140000000ULL

static unsigned char* original;
static unsigned char* armed;
static size_t span;

int wmain (int argc, wchar_t** argv) {
    static unsigned long long starts[400000];
    size_t count = 0;
    unsigned long long function, start, end;

    if (argc < 4) {
	return 2;
    }

    FILE* list = _wfopen (argv[1], L"r");
    if (list == NULL) {
	fwprintf (stderr, L"cannot read %ls\n", argv[1]);
	return 2;
    }
    while (count < 400000 && fscanf (list, "%llx %llx %llx", &function, &start, &end) == 3) {
	starts[count++] = start - IMAGE;
	if (start - IMAGE + 1 > span) {
	    span = start - IMAGE + 1;
	}
    }
    fclose (list);

    FILE* out = _wfopen (argv[2], L"a");
    if (count == 0 || out == NULL) {
	fwprintf (stderr, L"no blocks in %ls or cannot write %ls\n", argv[1], argv[2]);
	return 2;
    }

    static wchar_t line[32768];
    for (int i = 3; i < argc; i++) {
	wcscat (line, i > 3 ? L" \"" : L"\"");
	wcscat (line, argv[i]);
	wcscat (line, L"\"");
    }

    STARTUPINFOW startup = { .cb = sizeof (startup) };
    PROCESS_INFORMATION process;
    if (!CreateProcessW (NULL, line, NULL, NULL, TRUE, DEBUG_ONLY_THIS_PROCESS, NULL, NULL, &startup, &process)) {
	fwprintf (stderr, L"cannot start %ls\n", argv[3]);
	return 2;
    }

    unsigned char* base = NULL;
    original = malloc (span);
    armed = calloc (span, 1);
    DWORD code = 0;

    for (;;) {
	DEBUG_EVENT event;
	/* a compiler that waits for something that never comes */
	if (!WaitForDebugEvent (&event, 12000)) {
	    fprintf (stderr, "block_trace: stalled, compiler ended\n");
	    TerminateProcess (process.hProcess, 9);
	    code = 9;
	    break;
	}
	DWORD answer = DBG_CONTINUE;

	if (event.dwDebugEventCode == CREATE_PROCESS_DEBUG_EVENT) {
	    base = event.u.CreateProcessInfo.lpBaseOfImage;
	    SIZE_T done;
	    DWORD old;
	    ReadProcessMemory (process.hProcess, base, original, span, &done);
	    unsigned char* copy = malloc (span);
	    memcpy (copy, original, span);
	    for (size_t i = 0; i < count; i++) {
		copy[starts[i]] = 0xCC;
		armed[starts[i]] = 1;
	    }
	    VirtualProtectEx (process.hProcess, base + 0x1000, span - 0x1000, PAGE_EXECUTE_READWRITE, &old);
	    WriteProcessMemory (process.hProcess, base + 0x1000, copy + 0x1000, span - 0x1000, &done);
	    FlushInstructionCache (process.hProcess, base, span);
	    free (copy);
	    CloseHandle (event.u.CreateProcessInfo.hFile);
	} else if (event.dwDebugEventCode == EXCEPTION_DEBUG_EVENT) {
	    const EXCEPTION_RECORD* record = &event.u.Exception.ExceptionRecord;
	    const size_t at = (size_t)((unsigned char*)record->ExceptionAddress - base);

	    if (record->ExceptionCode == EXCEPTION_BREAKPOINT && at < span && armed[at]) {
		SIZE_T done;
		CONTEXT context = { .ContextFlags = CONTEXT_CONTROL };
		HANDLE thread = OpenThread (THREAD_ALL_ACCESS, FALSE, event.dwThreadId);
		if (armed[at] == 1) {
		    armed[at] = 2;
		    WriteProcessMemory (process.hProcess, base + at, original + at, 1, &done);
		    FlushInstructionCache (process.hProcess, base + at, 1);
		    fprintf (out, "%llx\n", at + IMAGE);
		}
		GetThreadContext (thread, &context);
		context.Rip = (DWORD64)(base + at);
		SetThreadContext (thread, &context);
		CloseHandle (thread);
	    } else if (record->ExceptionCode != EXCEPTION_BREAKPOINT) {
		answer = DBG_EXCEPTION_NOT_HANDLED;
	    }
	} else if (event.dwDebugEventCode == EXIT_PROCESS_DEBUG_EVENT) {
	    code = event.u.ExitProcess.dwExitCode;
	    ContinueDebugEvent (event.dwProcessId, event.dwThreadId, DBG_CONTINUE);
	    break;
	}

	ContinueDebugEvent (event.dwProcessId, event.dwThreadId, answer);
    }

    fclose (out);
    return (int)code;
}
