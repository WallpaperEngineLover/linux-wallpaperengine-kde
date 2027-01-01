/*
 * Calls the 2.9 character sheet code of wallpaperui.dll (WE 2.9.74) directly, for probes/sheet_pack.py.
 *
 *   wine sheet_driver.exe <wallpaperui.dll> <request file>
 *
 * Request lines:
 *   pack <output png>                         run the packer (RVA 0x338C80) over the images given before it
 *   img <id> <image path> [<pivot x> <pivot y>]
 *   res <x> <y> <rx> <ry> <rw> <rh>           reservation fields +64..+84 of the last image
 *   depth <picture> <out.exr> <float 0|1>     the source depth generator (RVA 0x348AF0, depth_anything_v2_small)
 *   fill <mask png>                           adds a depth fill mask to the last image (+88)
 *   sdepth <src png> <source depth exr> <sheet png> <out exr>
 *                                             the sheet depth step (RVA 0x33CB20) over the images and placements of
 *                                             the last pack
 *   gen <file>                                the editor's 2.9 automatic weights (RVA 0x4F1F30) over a mesh: lines
 *                                             "bone <parent> <x> <y>", "vertex <x> <y> <island>", "tri <a> <b> <c>",
 *                                             "hint <bone> <x> <y>", "joint <parent> <child> <x> <y> <flag>" and
 *                                             its "seg <10 floats>", "carry <bone> <owner>" with its "pt <x> <y> <w>"
 *                                             (the +2016 list of a sheet update); prints "gw <vertex> <4 bones> <4
 *                                             weights>"
 *   joints <file>                             the joint weight segments (RVA 0x1A5660) of a sheet: "alpha <raw file> <w>
 *                                             <h>", then per call "call <child rect: src x y w h, dst x y> <parent rect>
 *                                             <pivot x y> <source w h> <origin x y> <padding> <background>"; prints
 *                                             "js <call> <ok> <parent> <child> <x> <y> <flag> <segments>" and "jsg <10>"
 *   locked <width> <height>                   the next pack uses a locked layout with the placements given by
 *   lp <id> <sx> <sy> <sw> <sh> <dx> <dy> <dw> <dh>
 *
 * The answer of "pack" is one line per placement: id, source x y w h, destination x y w h, the pivot and anchor
 * fields as raw words, then "error <text>".
 */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

typedef struct {
    union {
	char buf[16];
	char* ptr;
    } u;
    uint64_t size;
    uint64_t cap;
} MsString;

typedef struct {
    void* first;
    void* last;
    void* end;
} MsVector;

typedef struct {
    MsString id;
    MsString image;
    int32_t reservation[6];
    MsVector depthFillMasks;
    uint8_t hasPivot;
    uint8_t pad0[3];
    float pivot[2];
    uint8_t flag124;
    uint8_t pad1[3];
} SheetImage;

typedef char check_image[sizeof (SheetImage) == 128 ? 1 : -1];

static void setString (MsString* s, const char* text) {
    const size_t n = strlen (text);

    memset (s, 0, sizeof (*s));
    s->size = n;

    if (n < 16) {
	memcpy (s->u.buf, text, n);
	s->cap = 15;
    } else {
	s->u.ptr = (char*) HeapAlloc (GetProcessHeap (), HEAP_ZERO_MEMORY, n + 1);
	memcpy (s->u.ptr, text, n);
	s->cap = n;
    }
}

static const char* stringOf (const MsString* s) {
    return s->cap > 15 ? s->u.ptr : s->u.buf;
}

static LONG WINAPI crashed (EXCEPTION_POINTERS* info) {
    printf ("crash %08lx\n", info->ExceptionRecord->ExceptionCode);
    fflush (stdout);
    ExitProcess (3);
    return EXCEPTION_EXECUTE_HANDLER;
}

typedef struct {
    union {
	wchar_t buf[8];
	wchar_t* ptr;
    } u;
    uint64_t size;
    uint64_t cap;
} MsWString;

static void setWString (MsWString* s, const char* text) {
    const size_t n = strlen (text);

    memset (s, 0, sizeof (*s));
    s->size = n;

    if (n < 8) {
	for (size_t i = 0; i < n; i++) {
	    s->u.buf[i] = (wchar_t) (unsigned char) text[i];
	}
	s->cap = 7;
    } else {
	s->u.ptr = (wchar_t*) HeapAlloc (GetProcessHeap (), HEAP_ZERO_MEMORY, (n + 1) * sizeof (wchar_t));
	for (size_t i = 0; i < n; i++) {
	    s->u.ptr[i] = (wchar_t) (unsigned char) text[i];
	}
	s->cap = n;
    }
}

typedef struct {
    MsWString source;
    MsWString output;
    MsString unknown;
    int32_t blur;
    int32_t field100;
    int32_t field104;
    uint8_t normalize;
    uint8_t invert;
    uint8_t asFloat;
    uint8_t pad[1];
} DepthJob;

typedef char check_depth[sizeof (DepthJob) == 112 ? 1 : -1];

typedef uint64_t (*DepthFn) (DepthJob*, void*);

typedef struct {
    MsString id;
    int32_t source[4];
    int32_t destination[4];
    uint8_t rest[32];
} SheetPlacement;

typedef char check_placement[sizeof (SheetPlacement) == 96 ? 1 : -1];

typedef struct {
    uint32_t width;
    uint32_t height;
    MsVector placements;
} LockedLayout;

static SheetPlacement g_locked[256];
static int g_lockedCount;
static LockedLayout g_layout;
static int g_useLocked;

typedef uint64_t (*SheetDepthFn) (MsVector*, MsWString*, MsWString*, MsWString*, MsVector*, MsString*, MsString*);

static MsString g_fills[256][8];

typedef uint64_t (*PackFn) (MsVector*, MsString*, MsVector*, void*, MsString*, MsVector*);

static SheetImage g_images[256];
static int g_count;
static int g_lastCount;

static void toWindows (const char* path, char* out, size_t size) {
    if (path[0] == '/') {
	snprintf (out, size, "Z:%s", path);
    } else {
	snprintf (out, size, "%s", path);
    }

    for (char* c = out; *c; c++) {
	if (*c == '/') {
	    *c = '\\';
	}
    }
}

static MsVector g_placements;

static void runPack (HMODULE dll, const char* output) {
    PackFn pack = (PackFn) ((char*) dll + 0x338C80);
    MsVector images = { g_images, g_images + g_count, g_images + g_count };
    MsVector extra = { 0 };
    MsString out, error;
    char win[MAX_PATH];

    toWindows (output, win, sizeof (win));
    setString (&out, win);
    setString (&error, "");

    g_layout.placements.first = g_locked;
    g_layout.placements.last = g_locked + g_lockedCount;
    g_layout.placements.end = g_locked + g_lockedCount;

    MsVector placements = { 0 };
    const uint64_t ok = pack (&images, &out, &placements, g_useLocked ? &g_layout : NULL, &error, &extra);

    g_placements = placements;

    printf ("result %d\n", (int) (ok & 0xff));

    for (char* p = (char*) placements.first; p < (char*) placements.last; p += 96) {
	const int32_t* words = (const int32_t*) (p + 32);

	printf ("placement %s", stringOf ((const MsString*) p));
	for (int i = 0; i < 16; i++) {
	    printf (" %d", words[i]);
	}
	printf (" |");
	for (int i = 8; i < 16; i++) {
	    float f;
	    memcpy (&f, &words[i], 4);
	    printf (" %.9g", f);
	}
	printf ("\n");
    }

    printf ("extra %d\n", (int) (((char*) extra.last - (char*) extra.first)));
    printf ("error %s\n", stringOf (&error));
    fflush (stdout);
}

/* the puppet editor object of wallpaperui 2.9.74 as the weight generator reads it */
typedef struct {
    float m[16];
} Mat4;

static float g_boneX[256], g_boneY[256];
static int g_boneCount;
static HMODULE g_dll;

typedef void (*ResizeFn) (MsVector*, uint64_t);

/* stands in for sub_1804C7860 (bone world matrices from the scene): identity with the joint as translation */
static void* fakeBoneMatrices (void* object, MsVector* block) {
    ResizeFn resize = (ResizeFn) ((char*) g_dll + 0x44B770);

    (void) object;
    resize (block, (uint64_t) g_boneCount);

    Mat4* m = (Mat4*) block->first;

    for (int i = 0; i < g_boneCount; i++) {
	memset (&m[i], 0, sizeof (Mat4));
	m[i].m[0] = m[i].m[5] = m[i].m[10] = m[i].m[15] = 1.0f;
	m[i].m[12] = g_boneX[i];
	m[i].m[13] = g_boneY[i];
    }

    return block;
}

static void* heapZero (size_t n) { return HeapAlloc (GetProcessHeap (), HEAP_ZERO_MEMORY, n ? n : 1); }

static void runGen (const char* path) {
    FILE* f = fopen (path, "r");
    char line[512];
    int boneParent[256];
    float vx[65536], vy[65536];
    long long island[65536];
    int vertexCount = 0, triCount = 0, hintCount = 0;
    static int tris[200000][3];
    static uint64_t hintBone[256];
    static float hintX[256], hintY[256];
    static int jointParent[64], jointChild[64], jointFlag[64], jointSegs[64];
    static float jointX[64], jointY[64];
    static float segs[64][4096][10];
    int jointCount = 0;
    static int carryBone[64], carryOwner[64], carryCount[64];
    static float carryPoints[64][2048][3];
    int carries = 0;

    g_boneCount = 0;

    while (f && fgets (line, sizeof (line), f)) {
	int a, b, c;
	float x, y, isl_f;
	long long isl;

	if (sscanf (line, "bone %d %f %f", &a, &x, &y) == 3) {
	    boneParent[g_boneCount] = a;
	    g_boneX[g_boneCount] = x;
	    g_boneY[g_boneCount++] = y;
	} else if (sscanf (line, "vertex %f %f %lld", &x, &y, &isl) == 3) {
	    vx[vertexCount] = x;
	    vy[vertexCount] = y;
	    island[vertexCount++] = isl;
	} else if (sscanf (line, "tri %d %d %d", &a, &b, &c) == 3) {
	    tris[triCount][0] = a;
	    tris[triCount][1] = b;
	    tris[triCount++][2] = c;
	} else if (sscanf (line, "joint %d %d %f %f %d", &a, &b, &x, &y, &c) == 5) {
	    jointParent[jointCount] = a;
	    jointChild[jointCount] = b;
	    jointX[jointCount] = x;
	    jointY[jointCount] = y;
	    jointFlag[jointCount] = c;
	    jointSegs[jointCount++] = 0;
	} else if (sscanf (line, "carry %d %d", &a, &b) == 2) {
	    carryBone[carries] = a;
	    carryOwner[carries] = b;
	    carryCount[carries++] = 0;
	} else if (sscanf (line, "pt %f %f %f", &x, &y, &isl_f) == 3 && carries > 0) {
	    float* p = carryPoints[carries - 1][carryCount[carries - 1]++];

	    p[0] = x;
	    p[1] = y;
	    p[2] = isl_f;
	} else if (strncmp (line, "seg ", 4) == 0 && jointCount > 0) {
	    float* g = segs[jointCount - 1][jointSegs[jointCount - 1]++];

	    sscanf (line + 4, "%f %f %f %f %f %f %f %f %f %f", &g[0], &g[1], &g[2], &g[3], &g[4], &g[5], &g[6], &g[7],
		    &g[8], &g[9]);
	} else if (sscanf (line, "hint %d %f %f", &a, &x, &y) == 3) {
	    hintBone[hintCount] = (uint64_t) a + 1;
	    hintX[hintCount] = x;
	    hintY[hintCount++] = y;
	}
    }

    if (f) {
	fclose (f);
    }

    char* object = (char*) heapZero (8192);
    char* bones = (char*) heapZero ((size_t) g_boneCount * 384);
    char* vertices = (char*) heapZero ((size_t) vertexCount * 176);
    char* triangles = (char*) heapZero ((size_t) triCount * 32);
    char* hints = (char*) heapZero ((size_t) hintCount * 16);

    for (int i = 0; i < g_boneCount; i++) {
	*(int*) (bones + 384 * i + 104) = boneParent[i];
	*(uint64_t*) (bones + 384 * i + 296) = (uint64_t) i + 1;
    }

    for (int i = 0; i < vertexCount; i++) {
	*(float*) (vertices + 176 * i + 44) = vx[i];
	*(float*) (vertices + 176 * i + 48) = vy[i];
	*(long long*) (vertices + 176 * i + 152) = island[i];
    }

    for (int i = 0; i < triCount; i++) {
	uint32_t* idx = (uint32_t*) heapZero (12);

	idx[0] = (uint32_t) tris[i][0];
	idx[1] = (uint32_t) tris[i][1];
	idx[2] = (uint32_t) tris[i][2];
	*(uint32_t**) (triangles + 32 * i) = idx;
	*(uint32_t**) (triangles + 32 * i + 8) = idx + 3;
	*(uint32_t**) (triangles + 32 * i + 16) = idx + 3;
    }

    for (int i = 0; i < hintCount; i++) {
	*(uint64_t*) (hints + 16 * i) = hintBone[i];
	*(float*) (hints + 16 * i + 8) = hintX[i];
	*(float*) (hints + 16 * i + 12) = hintY[i];
    }

#define VEC(off, base, n, size)                                                                                       \
    do {                                                                                                               \
	*(char**) (object + (off)) = (base);                                                                           \
	*(char**) (object + (off) + 8) = (base) + (size_t) (n) * (size);                                              \
	*(char**) (object + (off) + 16) = (base) + (size_t) (n) * (size);                                             \
    } while (0)

    char* joints = (char*) heapZero ((size_t) jointCount * 56);

    for (int i = 0; i < jointCount; i++) {
	char* j = joints + 56 * i;
	char* list = (char*) heapZero ((size_t) jointSegs[i] * 40);

	*(uint64_t*) j = (uint64_t) jointParent[i] + 1;
	*(uint64_t*) (j + 8) = (uint64_t) jointChild[i] + 1;
	*(float*) (j + 16) = jointX[i];
	*(float*) (j + 20) = jointY[i];
	*(uint8_t*) (j + 24) = (uint8_t) jointFlag[i];
	memcpy (list, segs[i], (size_t) jointSegs[i] * 40);
	*(char**) (j + 32) = list;
	*(char**) (j + 40) = list + (size_t) jointSegs[i] * 40;
	*(char**) (j + 48) = list + (size_t) jointSegs[i] * 40;
    }

    VEC (1968, joints, jointCount, 56);

    char* carryList = (char*) heapZero ((size_t) carries * 40);

    for (int i = 0; i < carries; i++) {
	char* e = carryList + 40 * i;
	char* pts = (char*) heapZero ((size_t) carryCount[i] * 12);

	*(uint64_t*) e = (uint64_t) carryBone[i] + 1;
	*(uint64_t*) (e + 8) = (uint64_t) carryOwner[i] + 1;
	memcpy (pts, carryPoints[i], (size_t) carryCount[i] * 12);
	*(char**) (e + 16) = pts;
	*(char**) (e + 24) = pts + (size_t) carryCount[i] * 12;
	*(char**) (e + 32) = pts + (size_t) carryCount[i] * 12;
    }

    VEC (2016, carryList, carries, 40);
    VEC (1944, bones, g_boneCount, 384);
    VEC (1992, hints, hintCount, 16);
    VEC (2088, vertices, vertexCount, 176);
    VEC (2200, triangles, triCount, 32);

    /* the detour: mov rax, fakeBoneMatrices; jmp rax */
    unsigned char* target = (unsigned char*) g_dll + 0x4C7860;
    DWORD old;
    void* to = (void*) fakeBoneMatrices;

    VirtualProtect (target, 12, PAGE_EXECUTE_READWRITE, &old);
    target[0] = 0x48;
    target[1] = 0xB8;
    memcpy (target + 2, &to, 8);
    target[10] = 0xFF;
    target[11] = 0xE0;
    VirtualProtect (target, 12, old, &old);

    typedef void (*GenFn) (char*, char);
    GenFn gen = (GenFn) ((char*) g_dll + 0x4F1F30);

    gen (object, 0);

    for (int i = 0; i < vertexCount; i++) {
	const char* v = *(char**) (object + 2088) + 176 * i;
	const uint32_t* b = (const uint32_t*) (v + 136);
	const float* w = (const float*) (v + 96);

	printf ("gw %d %u %u %u %u %.7g %.7g %.7g %.7g\n", i, b[0], b[1], b[2], b[3], w[0], w[1], w[2], w[3]);
    }

    fflush (stdout);
}

static void runJoints (const char* path) {
    FILE* f = fopen (path, "r");
    char line[1024];
    MsVector alpha = { 0 };
    unsigned w = 0, h = 0;
    int call = 0;
    typedef char (*JointFn) (char*, MsVector*, unsigned, unsigned, unsigned, unsigned, float*, int, char*, MsString*);
    JointFn build = (JointFn) ((char*) g_dll + 0x1A5660);

    while (f && fgets (line, sizeof (line), f)) {
	char raw[512];
	int r[12], src[2], padding, background;
	float pivot[2], origin[2];

	if (sscanf (line, "alpha %511s %u %u", raw, &w, &h) == 3) {
	    char win[MAX_PATH];
	    FILE* in;

	    toWindows (raw, win, sizeof (win));
	    in = fopen (win, "rb");
	    alpha.first = (char*) heapZero ((size_t) w * h);
	    alpha.last = alpha.end = alpha.first + (size_t) w * h;

	    if (in) {
		fread (alpha.first, 1, (size_t) w * h, in);
		fclose (in);
	    }
	} else if (sscanf (line, "call %d %d %d %d %d %d %d %d %d %d %d %d %f %f %d %d %f %f %d %d", &r[0], &r[1], &r[2],
			   &r[3], &r[4], &r[5], &r[6], &r[7], &r[8], &r[9], &r[10], &r[11], &pivot[0], &pivot[1], &src[0],
			   &src[1], &origin[0], &origin[1], &padding, &background)
		   == 20) {
	    char* job = (char*) heapZero (80);
	    char* out = (char*) heapZero (56);
	    MsString error;

	    memcpy (job, r, sizeof (r));
	    *(float*) (job + 48) = pivot[0];
	    *(float*) (job + 52) = pivot[1];
	    *(uint64_t*) (job + 56) = 101;
	    *(uint64_t*) (job + 64) = 202;
	    *(uint8_t*) (job + 72) = (uint8_t) background;
	    memset (&error, 0, sizeof (error));
	    setString (&error, "");

	    const char ok = build (job, &alpha, w, h, (unsigned) src[0], (unsigned) src[1], origin, padding, out, &error);
	    const float* first = *(float**) (out + 32);
	    const float* last = *(float**) (out + 40);
	    const int count = first ? (int) ((last - first) / 10) : 0;

	    printf ("js %d %d %llu %llu %.9g %.9g %d %d\n", call, ok, (unsigned long long) *(uint64_t*) out,
		    (unsigned long long) *(uint64_t*) (out + 8), *(float*) (out + 16), *(float*) (out + 20),
		    *(uint8_t*) (out + 24), count);

	    for (int i = 0; i < count; i++) {
		const float* g = first + 10 * i;

		printf ("jsg %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g\n", g[0], g[1], g[2], g[3], g[4], g[5],
			g[6], g[7], g[8], g[9]);
	    }

	    call++;
	}
    }

    if (f) {
	fclose (f);
    }

    fflush (stdout);
}

int main (int argc, char** argv) {
    if (argc < 3) {
	fprintf (stderr, "usage: sheet_driver.exe <wallpaperui.dll> <request file>\n");
	return 2;
    }

    SetErrorMode (SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    SetUnhandledExceptionFilter (crashed);

    char dir[MAX_PATH];
    snprintf (dir, sizeof (dir), "%s", argv[1]);
    char* slash = strrchr (dir, '\\');
    if (!slash) {
	slash = strrchr (dir, '/');
    }
    if (slash) {
	*slash = 0;
	SetDllDirectoryA (dir);
    }

    HMODULE dll = LoadLibraryA (argv[1]);

    g_dll = dll;

    if (!dll) {
	fprintf (stderr, "LoadLibrary failed %lu\n", GetLastError ());
	return 1;
    }

    FILE* request = fopen (argv[2], "r");

    if (!request) {
	fprintf (stderr, "cannot open %s\n", argv[2]);
	return 1;
    }

    char line[4096];

    while (fgets (line, sizeof (line), request)) {
	char a[1024], b[1024], c[1024], d[1024];
	float px, py;
	int r[6];
	int px4[2];

	if (sscanf (line, "img %1023s %1023s %f %f", a, b, &px, &py) == 4) {
	    char win[MAX_PATH];
	    SheetImage* image = &g_images[g_count++];

	    memset (image, 0, sizeof (*image));
	    setString (&image->id, a);
	    toWindows (b, win, sizeof (win));
	    setString (&image->image, win);
	    image->flag124 = 1;
	    image->hasPivot = 1;
	    image->pivot[0] = px;
	    image->pivot[1] = py;
	} else if (sscanf (line, "img %1023s %1023s", a, b) == 2) {
	    char win[MAX_PATH];
	    SheetImage* image = &g_images[g_count++];

	    memset (image, 0, sizeof (*image));
	    setString (&image->id, a);
	    toWindows (b, win, sizeof (win));
	    setString (&image->image, win);
	    image->flag124 = 1;
	} else if (sscanf (line, "res %d %d %d %d %d %d", &r[0], &r[1], &r[2], &r[3], &r[4], &r[5]) == 6 && g_count > 0) {
	    memcpy (g_images[g_count - 1].reservation, r, sizeof (r));
	} else if (sscanf (line, "joints %1023s", a) == 1) {
	    char win[MAX_PATH];

	    toWindows (a, win, sizeof (win));
	    runJoints (win);
	} else if (sscanf (line, "gen %1023s", a) == 1) {
	    char win[MAX_PATH];

	    toWindows (a, win, sizeof (win));
	    runGen (win);
	} else if (sscanf (line, "fill %1023s", a) == 1 && g_count > 0) {
	    SheetImage* image = &g_images[g_count - 1];
	    MsString* list = g_fills[g_count - 1];
	    const int n = (int) (((char*) image->depthFillMasks.last - (char*) image->depthFillMasks.first) / sizeof (MsString));
	    char win[MAX_PATH];

	    toWindows (a, win, sizeof (win));
	    setString (&list[n], win);
	    image->depthFillMasks.first = list;
	    image->depthFillMasks.last = list + n + 1;
	    image->depthFillMasks.end = list + 8;
	} else if (sscanf (line, "sdepth %1023s %1023s %1023s %1023s", a, b, c, d) == 4) {
	    SheetDepthFn sheetDepth = (SheetDepthFn) ((char*) dll + 0x33CB20);
	    MsVector images = { g_images, g_images + g_lastCount, g_images + g_lastCount };
	    MsWString src, source, sheet;
	    MsString out, error;
	    char win[MAX_PATH];

	    toWindows (a, win, sizeof (win));
	    setWString (&src, win);
	    toWindows (b, win, sizeof (win));
	    setWString (&source, win);
	    toWindows (c, win, sizeof (win));
	    setWString (&sheet, win);
	    toWindows (d, win, sizeof (win));
	    setString (&out, win);
	    setString (&error, "");
	    printf ("sdepth %d\n", (int) (sheetDepth (&images, &src, &source, &sheet, &g_placements, &out, &error) & 0xff));
	    printf ("error %s\n", stringOf (&error));
	    fflush (stdout);
	} else if (sscanf (line, "depth %1023s %1023s %d", a, b, &r[0]) == 3) {
	    DepthFn depth = (DepthFn) ((char*) dll + 0x348AF0);
	    DepthJob job;
	    uint8_t callback[64];
	    char win[MAX_PATH];

	    memset (&job, 0, sizeof (job));
	    memset (callback, 0, sizeof (callback));
	    toWindows (a, win, sizeof (win));
	    setWString (&job.source, win);
	    toWindows (b, win, sizeof (win));
	    setWString (&job.output, win);
	    setString (&job.unknown, "");
	    job.blur = 1;
	    job.normalize = 1;
	    job.asFloat = (uint8_t) r[0];
	    printf ("depth %d\n", (int) (depth (&job, callback) & 0xffffffff));
	    fflush (stdout);
	} else if (sscanf (line, "locked %d %d", &r[0], &r[1]) == 2) {
	    g_useLocked = 1;
	    g_lockedCount = 0;
	    g_layout.width = (uint32_t) r[0];
	    g_layout.height = (uint32_t) r[1];
	} else if (sscanf (line, "lp %1023s %d %d %d %d %d %d %d %d", a, &r[0], &r[1], &r[2], &r[3], &r[4], &r[5], &px4[0], &px4[1]) == 9) {
	    SheetPlacement* p = &g_locked[g_lockedCount++];

	    memset (p, 0, sizeof (*p));
	    setString (&p->id, a);
	    memcpy (p->source, r, 4 * sizeof (int));
	    p->destination[0] = r[4];
	    p->destination[1] = r[5];
	    p->destination[2] = px4[0];
	    p->destination[3] = px4[1];
	} else if (sscanf (line, "pack %1023s", a) == 1) {
	    runPack (dll, a);
	    g_lastCount = g_count;
	    g_count = 0;
	    g_useLocked = 0;
	    g_lockedCount = 0;
	}
    }

    fclose (request);

    return 0;
}
