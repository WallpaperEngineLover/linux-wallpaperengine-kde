/*
 * Plays the editor's side of resourcecompiler64 -foregroundSeparation (WE 2.9): two named pipes, the compiler reads
 * \\.\pipe\<name> and writes \\.\pipe\<name>Client, 1024 byte packets (int id, int part, int length, 1012 bytes of
 * text; part 0 whole, 1 first, 2 middle, 3 last). Id 1 carries a JSON request, the compiler answers with id 3, id 4
 * ends it. Each line of the request file is one request; every answer is printed on its own line.
 *
 *   wine fgsep_driver.exe <compiler dir> <requests file> [wait for N extra answers per request]
 */
#include <windows.h>
#include <stdio.h>
#include <string.h>

#define PACKET 1024
#define PAYLOAD (PACKET - 12)

static HANDLE g_out, g_in;

static int sendMessage (int id, const char* text, int length) {
    char packet[PACKET];
    int done = 0;

    do {
	const int part = length - done > PAYLOAD ? PAYLOAD : length - done;
	int kind = 0;
	DWORD written = 0;

	if (length > PAYLOAD) {
	    kind = done == 0 ? 1 : (done + part >= length ? 3 : 2);
	}

	memset (packet, 0, sizeof (packet));
	memcpy (packet, &id, 4);
	memcpy (packet + 4, &kind, 4);
	memcpy (packet + 8, &part, 4);
	memcpy (packet + 12, text + done, part);

	if (!WriteFile (g_out, packet, PACKET, &written, NULL) || written != PACKET) {
	    return 0;
	}

	done += part;
    } while (done < length);

    return 1;
}

static int readAnswer (char* into, int size, DWORD timeout) {
    char packet[PACKET];
    int used = 0;
    const DWORD until = GetTickCount () + timeout;

    for (;;) {
	DWORD available = 0, got = 0;

	if (!PeekNamedPipe (g_in, NULL, 0, NULL, &available, NULL)) {
	    return -1;
	}

	if (available == 0) {
	    if (GetTickCount () > until) {
		return -1;
	    }

	    Sleep (10);
	    continue;
	}

	if (!ReadFile (g_in, packet, PACKET, &got, NULL) || got != PACKET) {
	    return -1;
	}

	int id, kind, length;

	memcpy (&id, packet, 4);
	memcpy (&kind, packet + 4, 4);
	memcpy (&length, packet + 8, 4);

	if (length < 0 || length > PAYLOAD || used + length >= size) {
	    return -1;
	}

	memcpy (into + used, packet + 12, length);
	used += length;

	if (kind == 0 || kind == 3) {
	    into[used] = 0;
	    return id;
	}
    }
}

int wmain (int argc, wchar_t** argv) {
    if (argc < 3) {
	fprintf (stderr, "usage: fgsep_driver <compiler dir> <requests> [extra answers]\n");
	return 2;
    }

    const int extra = argc > 3 ? _wtoi (argv[3]) : 0;
    wchar_t name[64], pipeName[128], clientName[128], command[512];

    swprintf (name, 64, L"lwefgsep%lu", GetCurrentProcessId ());
    swprintf (pipeName, 128, L"\\\\.\\pipe\\%ls", name);
    swprintf (clientName, 128, L"\\\\.\\pipe\\%lsClient", name);

    g_out = CreateNamedPipeW (
	pipeName, PIPE_ACCESS_OUTBOUND, PIPE_TYPE_MESSAGE | PIPE_WAIT, 1, 1 << 20, 1 << 20, 0, NULL
    );
    g_in = CreateNamedPipeW (
	clientName, PIPE_ACCESS_INBOUND, PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_WAIT, 1, 1 << 20, 1 << 20, 0,
	NULL
    );

    if (g_out == INVALID_HANDLE_VALUE || g_in == INVALID_HANDLE_VALUE) {
	fprintf (stderr, "pipes: %lu\n", GetLastError ());
	return 1;
    }

    swprintf (
	command, 512, L"\"%ls\\resourcecompiler64.exe\" -foregroundSeparation -parentprocess %lu -messagehandler %ls",
	argv[1], GetCurrentProcessId (), name
    );

    STARTUPINFOW startup = { sizeof (startup) };
    PROCESS_INFORMATION process;

    if (!CreateProcessW (NULL, command, NULL, NULL, FALSE, 0, NULL, argv[1], &startup, &process)) {
	fprintf (stderr, "start: %lu\n", GetLastError ());
	return 1;
    }

    ConnectNamedPipe (g_out, NULL);
    ConnectNamedPipe (g_in, NULL);

    FILE* requests = _wfopen (argv[2], L"rb");

    if (!requests) {
	fprintf (stderr, "no request file\n");
	return 1;
    }

    static char line[1 << 20], answer[1 << 20];
    int failed = 0;

    while (fgets (line, sizeof (line), requests)) {
	int length = (int) strlen (line);

	while (length > 0 && (line[length - 1] == '\n' || line[length - 1] == '\r')) {
	    line[--length] = 0;
	}

	if (length == 0) {
	    continue;
	}

	if (!sendMessage (1, line, length)) {
	    fprintf (stderr, "send failed\n");
	    failed = 1;
	    break;
	}

	int wanted = 1 + extra;

	while (wanted > 0) {
	    const int id = readAnswer (answer, sizeof (answer), 300000);

	    if (id < 0) {
		printf ("timeout\n");
		failed = 1;
		break;
	    }

	    printf ("%d %s\n", id, answer);
	    fflush (stdout);

	    if (strstr (answer, "\"inpaintingPending\" : true") || strstr (answer, "\"inpaintingPending\":true")) {
		wanted++;
	    }

	    wanted--;
	}
    }

    fclose (requests);
    sendMessage (4, "", 0);
    WaitForSingleObject (process.hProcess, 10000);
    TerminateProcess (process.hProcess, 0);
    return failed;
}
