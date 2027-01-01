/*
 * Calls the depth map mesher of wallpaperui.dll (WE 2.9.74) directly, for probes/ground_mesh.py.
 *
 *   wine ground_driver.exe <wallpaperui.dll> <request file>
 *
 * Request lines:
 *   mesh <raw rgba file> <width> <height> <first depth> <most faces> <nearness 0|1> <answer file>
 *                                             RVA 0x38BDB0: rain and snow use 8 2048 0, the reactive fog 1 8192 1
 *   fog <width> <height> <distance> <answer file>
 *                                             RVA 0x3D35A0 over the last mesh: the ground the fog lies on. The points and
 *                                             triangles between its steps go to <answer file>.1 and up, see STEPS
 *   weather <picture file> <answer file>      RVA 0x1AAA10: the script lists of rain and snow, as text
 *   relief <depth file> <width> <height> <picture file> <png file>
 *                                             RVA 0x1ABCD0: everything the fog gets, of which the relief picture is kept
 *
 * Answers: "ok <0|1>", "samples <n>" with x y depth a line, "triangles <n>" with a b c a line; fog adds "slivers <n>"
 * (triangle numbers) and "away <n>" (one float a sample).
 */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    char* first;
    char* last;
    char* end;
} MsVector;

typedef struct {
    uint32_t width, height;
    MsVector levels;
} Picture;

typedef struct {
    MsVector bytes;
    uint64_t unknown;
} Level;

typedef char (*MeshFn) (Picture*, unsigned, int, int, MsVector*, MsVector*);
typedef void* (*WeatherFn) (void*, void*);
typedef struct {
    wchar_t* text;
    uint64_t unused, size, capacity;
} WideString;

typedef void* (*ReliefFn) (void*, WideString*, uint64_t, double, WideString*, WideString*);
typedef char (*FogFn) (MsVector*, MsVector*, double*, int, MsVector*, MsVector*, MsVector*, MsVector*);

static char* base;
static char stepFile[600];
static int step;

static void dump (const MsVector* points, const MsVector* corners) {
    char name[640];

    sprintf (name, "%s.%d", stepFile, ++step);

    FILE* out = fopen (name, "w");

    for (const double* p = (const double*) points->first; (const char*) p < points->last; p += 3) {
	fprintf (out, "%.17g %.17g %.17g\n", p[0], p[1], p[2]);
    }

    for (const int* t = (const int*) corners->first; (const char*) t < corners->last; t += 3) {
	fprintf (out, "%d %d %d\n", t[0], t[1], t[2]);
    }

    fclose (out);
}

static void weld (MsVector* points, MsVector* corners, double aspect) {
    dump (points, corners);
    ((void (*) (MsVector*, MsVector*, double)) (base + 0x3CDBA0)) (points, corners, aspect);
    dump (points, corners);
}

static void bridge (void* work) {
    ((void (*) (void*)) (base + 0x3D0310)) (work);
    dump (((MsVector**) work)[0], ((MsVector**) work)[1]);
}

static void trim (MsVector* points, MsVector* corners, void* twins, double aspect, double* lens) {
    ((void (*) (MsVector*, MsVector*, void*, double, double*)) (base + 0x3DAF90)) (points, corners, twins, aspect, lens);
    dump (points, corners);
}

static void patch (MsVector* points, MsVector* corners, void* border, int most) {
    dump (points, corners);
    ((void (*) (MsVector*, MsVector*, void*, int)) (base + 0x3DDED0)) (points, corners, border, most);
    dump (points, corners);
}

static void remesh (MsVector* points, MsVector* corners, double* lens) {
    ((void (*) (MsVector*, MsVector*, double*)) (base + 0x3EFF30)) (points, corners, lens);
    dump (points, corners);
}

static const struct {
    unsigned call;
    void* instead;
} STEPS[] = { { 0x3D3FA4, weld },  { 0x3D412C, bridge }, { 0x3DFA18, trim },
	      { 0x3DFFFF, patch }, { 0x3D4263, remesh } };

static void watchSteps (void) {
    char* stubs = NULL;
    DWORD old;

    for (char* at = base - 0x10000; stubs == NULL && at > base - 0x70000000; at -= 0x100000) {
	stubs = VirtualAlloc (at, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    }

    for (size_t i = 0; stubs != NULL && i < sizeof (STEPS) / sizeof (STEPS[0]); i++, stubs += 16) {
	char* call = base + STEPS[i].call;
	const int distance = (int) (stubs - (call + 5));

	memcpy (stubs, "\x48\xb8", 2);
	memcpy (stubs + 2, &STEPS[i].instead, 8);
	memcpy (stubs + 10, "\xff\xe0", 2);
	VirtualProtect (call, 5, PAGE_EXECUTE_READWRITE, &old);
	memcpy (call + 1, &distance, 4);
    }
}

static WideString wideOf (const char* path, wchar_t* room) {
    const WideString made = { room, 0, MultiByteToWideChar (CP_UTF8, 0, path, -1, room, 512) - 1, 511 };

    return made;
}

static LONG WINAPI crashed (EXCEPTION_POINTERS* info) {
    printf (
	"crash %08lx at %p\n", info->ExceptionRecord->ExceptionCode,
	(void*) ((char*) info->ExceptionRecord->ExceptionAddress - (char*) GetModuleHandleA ("wallpaperui.dll"))
    );
    fflush (stdout);
    ExitProcess (3);
    return EXCEPTION_EXECUTE_HANDLER;
}

static void writeMesh (FILE* out, int ok, const MsVector* samples, const MsVector* triangles) {
    const int* s = (const int*) samples->first;
    const uint16_t* t = (const uint16_t*) triangles->first;
    const size_t ns = (samples->last - samples->first) / 12, nt = (triangles->last - triangles->first) / 6;

    fprintf (out, "ok %d\nsamples %u\n", ok, (unsigned) ns);

    for (size_t i = 0; i < ns; i++) {
	fprintf (out, "%d %d %d\n", s[i * 3], s[i * 3 + 1], s[i * 3 + 2]);
    }

    fprintf (out, "triangles %u\n", (unsigned) nt);

    for (size_t i = 0; i < nt; i++) {
	fprintf (out, "%u %u %u\n", t[i * 3], t[i * 3 + 1], t[i * 3 + 2]);
    }
}

int main (int argc, char** argv) {
    char line[2048], path[512], answer[512], picturePath[512];
    MsVector samples = { 0 }, triangles = { 0 };

    if (argc < 3) {
	return 2;
    }

    SetErrorMode (SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    AddVectoredExceptionHandler (0, crashed);

    char folder[512];

    strcpy (folder, argv[1]);
    *strrchr (folder, '\\') = 0;
    SetDllDirectoryA (folder);

    char* dll = (char*) LoadLibraryExA (argv[1], NULL, LOAD_WITH_ALTERED_SEARCH_PATH);

    if (dll == NULL) {
	printf ("no dll %lu\n", GetLastError ());
	return 1;
    }

    base = dll;
    watchSteps ();

    const MeshFn mesh = (MeshFn) (dll + 0x38BDB0);
    const FogFn fog = (FogFn) (dll + 0x3D35A0);
    const WeatherFn weather = (WeatherFn) (dll + 0x1AAA10);
    FILE* in = fopen (argv[2], "r");

    while (in != NULL && fgets (line, sizeof (line), in) != NULL) {
	unsigned width, height, first;
	int faces, nearness;
	double lens[3];

	if (sscanf (line, "mesh %511s %u %u %u %d %d %511s", path, &width, &height, &first, &faces, &nearness, answer) == 7) {
	    const size_t size = (size_t) width * height * 4;
	    char* bytes = malloc (size);
	    FILE* raw = fopen (path, "rb");

	    if (raw == NULL || fread (bytes, 1, size, raw) != size) {
		printf ("cannot read %s\n", path);
		return 1;
	    }

	    fclose (raw);

	    Level level = { { bytes, bytes + size, bytes + size }, 0 };
	    Picture picture = { width, height, { (char*) &level, (char*) (&level + 1), (char*) (&level + 1) } };

	    memset (&samples, 0, sizeof (samples));
	    memset (&triangles, 0, sizeof (triangles));

	    const int ok = mesh (&picture, first, faces, nearness, &samples, &triangles) != 0;
	    FILE* out = fopen (answer, "w");

	    writeMesh (out, ok, &samples, &triangles);
	    fclose (out);
	    free (bytes);
	} else if (sscanf (line, "fog %lf %lf %lf %511s", &lens[0], &lens[1], &lens[2], answer) == 4) {
	    MsVector made = { 0 }, faceList = { 0 }, slivers = { 0 }, away = { 0 };
	    strcpy (stepFile, answer);
	    step = 0;

	    const int ok = fog (&samples, &triangles, lens, 0x2000, &made, &faceList, &slivers, &away) != 0;
	    FILE* out = fopen (answer, "w");
	    const double* p = (const double*) made.first;
	    const size_t points = (made.last - made.first) / 24;

	    fprintf (out, "ok %d\nsamples %u\n", ok, (unsigned) points);

	    for (size_t i = 0; i < points; i++) {
		fprintf (out, "%.17g %.17g %.17g\n", p[i * 3], p[i * 3 + 1], p[i * 3 + 2]);
	    }

	    const uint16_t* t = (const uint16_t*) faceList.first;
	    const size_t faceCount = (faceList.last - faceList.first) / 6;

	    fprintf (out, "triangles %u\n", (unsigned) faceCount);

	    for (size_t i = 0; i < faceCount; i++) {
		fprintf (out, "%u %u %u\n", t[i * 3], t[i * 3 + 1], t[i * 3 + 2]);
	    }

	    fprintf (out, "slivers %u\n", (unsigned) ((slivers.last - slivers.first) / 2));

	    for (uint16_t* f = (uint16_t*) slivers.first; (char*) f < slivers.last; f++) {
		fprintf (out, "%u\n", *f);
	    }

	    fprintf (out, "away %u\n", (unsigned) ((away.last - away.first) / 4));

	    for (float* f = (float*) away.first; (char*) f < away.last; f++) {
		fprintf (out, "%.9g\n", *f);
	    }

	    fclose (out);
	} else if (sscanf (line, "weather %511s %511s", path, answer) == 2) {
	    // std::wstring in, std::optional<std::string> out
	    wchar_t wide[512];
	    struct {
		wchar_t* text;
		uint64_t unused, size, capacity;
	    } name = { wide, 0, 0, 511 };
	    union {
		char inside[16];
		struct {
		    char* text;
		    uint64_t unused, size, capacity;
		    char present;
		} text_;
	    } made = { 0 };

	    name.size = MultiByteToWideChar (CP_UTF8, 0, path, -1, wide, 512) - 1;
	    weather (&made, &name);

	    FILE* out = fopen (answer, "wb");

	    if (made.text_.present) {
		fwrite (made.text_.capacity > 15 ? made.text_.text : made.inside, 1, made.text_.size, out);
	    }

	    fclose (out);
	} else if (sscanf (line, "relief %511s %u %u %511s %511s", path, &width, &height, picturePath, answer) == 5) {
	    static wchar_t rooms[3][512];
	    WideString depth = wideOf (path, rooms[0]), picture = wideOf (picturePath, rooms[1]), to = wideOf (answer, rooms[2]);
	    char script[64] = { 0 };

	    strcpy (stepFile, answer);
	    step = 0;
	    ((ReliefFn) (dll + 0x1ABCD0)) (script, &depth, width | (uint64_t) height << 32, 50.0, &picture, &to);
	}
    }

    printf ("done\n");
    fflush (stdout);
    ExitProcess (0);
}
