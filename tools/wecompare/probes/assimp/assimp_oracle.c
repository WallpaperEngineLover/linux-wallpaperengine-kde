// assimp_oracle.exe <assimp dll> <model file> <flags hex> [name=int ...]: the original's Assimp (assimp-vc143-mt64.dll 5.3.0, the one
// resourcecompiler64 runs) imports the model with the given post processing flags and import properties and prints every mesh as text:
// per vertex position, normal, tangent, bitangent, texture coordinates 0 and 1 (floats with 9 digits, exact), per face its indices; then the
// bones of each mesh (name, offset matrix, weights), the node tree (name, matrix, mesh indices) and the animations (every key of every channel).
// resourcecompiler64 uses 0x2629A4B for .fbx (and the properties of sub_14009C210), 0x6629B4B for the other formats.
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { float x, y, z; } V3;
typedef const void* (*ImportFn) (const char*, unsigned, const void*, const void*);
typedef void* (*StoreFn) (void);
typedef void (*SetIntFn) (void*, const char*, int);
typedef void (*ReleaseFn) (const void*);

static void print3 (const V3* v) { printf (" %.9g %.9g %.9g", v->x, v->y, v->z); }

static void printMatrix (const float* m) {
    for (int i = 0; i < 16; i++) printf (" %.9g", m[i]);
}

static void printNode (const unsigned char* node, int depth) {
    unsigned children = *(const unsigned*) (node + 1104);
    const unsigned char* const* list = *(const unsigned char* const* const*) (node + 1112);
    unsigned meshes = *(const unsigned*) (node + 1120);
    const unsigned* meshList = *(const unsigned* const*) (node + 1128);

    printf ("node %d %s meshes", depth, (const char*) (node + 4));
    for (unsigned i = 0; i < meshes; i++) printf (" %u", meshList[i]);
    printf (" matrix");
    printMatrix ((const float*) (node + 1028));
    printf ("\n");
    for (unsigned i = 0; i < children; i++) printNode (list[i], depth + 1);
}

int main (int argc, char** argv) {
    if (argc < 4) {
        fprintf (stderr, "usage: assimp_oracle <dll> <model> <flags hex> [name=int ...]\n");
        return 2;
    }

    HMODULE dll = LoadLibraryA (argv[1]);
    if (!dll) {
        fprintf (stderr, "cannot load %s (%lu)\n", argv[1], GetLastError ());
        return 1;
    }

    ImportFn import = (ImportFn) GetProcAddress (dll, "aiImportFileExWithProperties");
    StoreFn create = (StoreFn) GetProcAddress (dll, "aiCreatePropertyStore");
    SetIntFn setInt = (SetIntFn) GetProcAddress (dll, "aiSetImportPropertyInteger");
    ReleaseFn release = (ReleaseFn) GetProcAddress (dll, "aiReleaseImport");

    if (!import || !create || !setInt || !release) {
        fprintf (stderr, "missing exports\n");
        return 1;
    }

    void* store = create ();

    for (int i = 4; i < argc; i++) {
        char* equals = strchr (argv[i], '=');

        if (equals) {
            *equals = 0;
            setInt (store, argv[i], atoi (equals + 1));
        }
    }

    const unsigned char* scene = (const unsigned char*) import (argv[2], (unsigned) strtoul (argv[3], NULL, 16), NULL, store);

    if (!scene) {
        fprintf (stderr, "import failed\n");
        return 1;
    }

    unsigned count = *(const unsigned*) (scene + 16);
    const unsigned char* const* meshes = *(const unsigned char* const* const*) (scene + 24);

    printf ("meshes %u\n", count);

    for (unsigned m = 0; m < count; m++) {
        const unsigned char* mesh = meshes[m];
        unsigned vertices = *(const unsigned*) (mesh + 4);
        unsigned faces = *(const unsigned*) (mesh + 8);
        const V3* position = *(const V3* const*) (mesh + 16);
        const V3* normal = *(const V3* const*) (mesh + 24);
        const V3* tangent = *(const V3* const*) (mesh + 32);
        const V3* bitangent = *(const V3* const*) (mesh + 40);
        const V3* uv[2] = { *(const V3* const*) (mesh + 112), *(const V3* const*) (mesh + 120) };
        const unsigned char* face = *(const unsigned char* const*) (mesh + 208);
        unsigned bones = *(const unsigned*) (mesh + 216);
        unsigned material = *(const unsigned*) (mesh + 232);

        printf ("mesh %u vertices %u faces %u bones %u material %u\n", m, vertices, faces, bones, material);

        for (unsigned v = 0; v < vertices; v++) {
            printf ("v");
            print3 (position + v);
            if (normal) print3 (normal + v); else printf (" - - -");
            if (tangent) print3 (tangent + v); else printf (" - - -");
            if (bitangent) print3 (bitangent + v); else printf (" - - -");
            for (int c = 0; c < 2; c++) {
                if (uv[c]) print3 (uv[c] + v); else printf (" - - -");
            }
            printf ("\n");
        }

        for (unsigned f = 0; f < faces; f++) {
            unsigned n = *(const unsigned*) (face + f * 16);
            const unsigned* idx = *(const unsigned* const*) (face + f * 16 + 8);

            printf ("f");
            for (unsigned i = 0; i < n; i++) printf (" %u", idx[i]);
            printf ("\n");
        }
    }

    for (unsigned m = 0; m < count; m++) {
        const unsigned char* mesh = meshes[m];
        unsigned bones = *(const unsigned*) (mesh + 216);
        const unsigned char* const* list = *(const unsigned char* const* const*) (mesh + 224);

        for (unsigned b = 0; b < bones; b++) {
            const unsigned char* bone = list[b];
            unsigned weights = *(const unsigned*) (bone + 1028);
            const unsigned char* data = *(const unsigned char* const*) (bone + 1048);

            printf ("bone %u %s weights %u offset", m, (const char*) (bone + 4), weights);
            printMatrix ((const float*) (bone + 1056));
            printf ("\n");
            for (unsigned w = 0; w < weights; w++) {
                printf ("w %u %.9g\n", *(const unsigned*) (data + w * 8), *(const float*) (data + w * 8 + 4));
            }
        }
    }

    for (unsigned m = 0; m < count; m++) {
        const unsigned char* mesh = meshes[m];
        unsigned vertices = *(const unsigned*) (mesh + 4);
        unsigned animMeshes = *(const unsigned*) (mesh + 1264);
        const unsigned char* const* alist = *(const unsigned char* const* const*) (mesh + 1272);

        printf ("meshname %u %s\n", m, (const char*) (mesh + 240));

        for (unsigned a = 0; a < animMeshes; a++) {
            const unsigned char* am = alist[a];
            const V3* position = *(const V3* const*) (am + 1032);
            const V3* normal = *(const V3* const*) (am + 1040);

            printf ("animmesh %u %u %s vertices %u weight %.9g\n", m, a, (const char*) (am + 4), *(const unsigned*) (am + 1192), *(const float*) (am + 1196));
            for (unsigned v = 0; v < vertices; v++) {
                printf ("av");
                if (position) print3 (position + v); else printf (" - - -");
                if (normal) print3 (normal + v); else printf (" - - -");
                printf ("\n");
            }
        }
    }

    const unsigned char* root = *(const unsigned char* const*) (scene + 8);

    if (root) printNode (root, 0);

    unsigned animations = *(const unsigned*) (scene + 48);
    const unsigned char* const* alist = *(const unsigned char* const* const*) (scene + 56);

    for (unsigned a = 0; a < animations; a++) {
        const unsigned char* anim = alist[a];
        unsigned channels = *(const unsigned*) (anim + 1048);
        const unsigned char* const* clist = *(const unsigned char* const* const*) (anim + 1056);

        printf ("anim %s duration %.9g tps %.9g channels %u\n", (const char*) (anim + 4), *(const double*) (anim + 1032),
                *(const double*) (anim + 1040), channels);
        unsigned morphs = *(const unsigned*) (anim + 1080);
        const unsigned char* const* mlist = *(const unsigned char* const* const*) (anim + 1088);

        for (unsigned c = 0; c < morphs; c++) {
            const unsigned char* chan = mlist[c];
            unsigned keys = *(const unsigned*) (chan + 1028);
            const unsigned char* kl = *(const unsigned char* const*) (chan + 1032);

            printf ("morph %s keys %u\n", (const char*) (chan + 4), keys);
            for (unsigned k = 0; k < keys; k++) {
                const unsigned char* key = kl + k * 32;
                unsigned n = *(const unsigned*) (key + 24);
                const unsigned* values = *(const unsigned* const*) (key + 8);
                const double* weights = *(const double* const*) (key + 16);

                printf ("mk %.9g", *(const double*) key);
                for (unsigned i = 0; i < n; i++) printf (" %u:%.9g", values[i], weights[i]);
                printf ("\n");
            }
        }

        for (unsigned c = 0; c < channels; c++) {
            const unsigned char* chan = clist[c];
            unsigned np = *(const unsigned*) (chan + 1028), nr = *(const unsigned*) (chan + 1040), ns = *(const unsigned*) (chan + 1056);
            const unsigned char* pk = *(const unsigned char* const*) (chan + 1032);
            const unsigned char* rk = *(const unsigned char* const*) (chan + 1048);
            const unsigned char* sk = *(const unsigned char* const*) (chan + 1064);

            printf ("channel %s pos %u rot %u scale %u pre %d post %d\n", (const char*) (chan + 4), np, nr, ns, *(const int*) (chan + 1072),
                    *(const int*) (chan + 1076));
            for (unsigned k = 0; k < np; k++) {
                const float* v = (const float*) (pk + k * 24 + 8);
                printf ("p %.9g %.9g %.9g %.9g\n", *(const double*) (pk + k * 24), v[0], v[1], v[2]);
            }
            for (unsigned k = 0; k < nr; k++) {
                const float* v = (const float*) (rk + k * 24 + 8);
                printf ("r %.9g %.9g %.9g %.9g %.9g\n", *(const double*) (rk + k * 24), v[0], v[1], v[2], v[3]);
            }
            for (unsigned k = 0; k < ns; k++) {
                const float* v = (const float*) (sk + k * 24 + 8);
                printf ("s %.9g %.9g %.9g %.9g\n", *(const double*) (sk + k * 24), v[0], v[1], v[2]);
            }
        }
    }

    release (scene);
    return 0;
}
