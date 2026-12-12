// freeimage_oracle.exe <FreeImage64.dll> <picture> <out> : loads a picture the way wallpaper64 does for a picture
// wallpaper (resourceutil64: FreeImage_GetFileType, FreeImage_Load with flags 10 = JPEG_ACCURATE | JPEG_EXIFROTATE,
// FreeImage_ConvertTo32Bits) and writes "width height\n" and the pixels top row first as B G R A bytes
#include <windows.h>
#include <stdio.h>

typedef int (*GetFileTypeFn) (const char*, int);
typedef void* (*LoadFn) (int, const char*, int);
typedef void* (*BitmapFn) (void*);
typedef unsigned (*SizeFn) (void*);
typedef unsigned char* (*BitsFn) (void*);
typedef unsigned char* (*ScanLineFn) (void*, int);

int main (int argc, char** argv) {
    if (argc < 4) {
        fprintf (stderr, "usage: freeimage_oracle <FreeImage64.dll> <picture> <out>\n");
        return 2;
    }

    HMODULE dll = LoadLibraryA (argv[1]);
    if (!dll) {
        fprintf (stderr, "cannot load %s (%lu)\n", argv[1], GetLastError ());
        return 1;
    }

    GetFileTypeFn getFileType = (GetFileTypeFn) GetProcAddress (dll, "FreeImage_GetFileType");
    LoadFn load = (LoadFn) GetProcAddress (dll, "FreeImage_Load");
    BitmapFn to32 = (BitmapFn) GetProcAddress (dll, "FreeImage_ConvertTo32Bits");
    SizeFn width = (SizeFn) GetProcAddress (dll, "FreeImage_GetWidth");
    SizeFn height = (SizeFn) GetProcAddress (dll, "FreeImage_GetHeight");
    ScanLineFn scanLine = (ScanLineFn) GetProcAddress (dll, "FreeImage_GetScanLine");

    if (!getFileType || !load || !to32 || !width || !height || !scanLine) {
        fprintf (stderr, "missing exports\n");
        return 1;
    }

    int type = getFileType (argv[2], 0);
    void* dib = type < 0 ? NULL : load (type, argv[2], 10);
    void* dib32 = dib ? to32 (dib) : NULL;

    if (!dib32) {
        fprintf (stderr, "cannot decode %s (type %d)\n", argv[2], type);
        return 1;
    }

    unsigned w = width (dib32), h = height (dib32);
    FILE* out = fopen (argv[3], "wb");
    fprintf (out, "%u %u\n", w, h);

    // FreeImage keeps the bottom row first
    for (int row = (int) h - 1; row >= 0; row--) {
        fwrite (scanLine (dib32, row), 1, (size_t) w * 4, out);
    }

    fclose (out);
    return 0;
}
