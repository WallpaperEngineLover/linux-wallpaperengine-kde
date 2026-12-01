// voronoi_oracle.exe <dll> <bounds x0 y0 x1 y1 (ints)> < "n\nx y\n..." : calls the original's CreateVoronoiFacets (wallpaper64 uses it for the glass shatter mesh)
// and prints per facet the site it reports and the corners it returns, in the order it returns them
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>

typedef int (*CreateFn) (const int* bounds, int count, const float* sites, int* facetCount, int** cornerCounts, float*** corners, float** siteOut);

int main (int argc, char** argv) {
    if (argc < 6) {
        fprintf (stderr, "usage: voronoi_oracle <dll> x0 y0 x1 y1 < sites\n");
        return 2;
    }

    HMODULE dll = LoadLibraryA (argv[1]);
    if (!dll) {
        fprintf (stderr, "cannot load %s (%lu)\n", argv[1], GetLastError ());
        return 1;
    }

    CreateFn create = (CreateFn) GetProcAddress (dll, "CreateVoronoiFacets");
    if (!create) {
        fprintf (stderr, "no CreateVoronoiFacets\n");
        return 1;
    }

    int bounds[4] = { atoi (argv[2]), atoi (argv[3]), atoi (argv[4]), atoi (argv[5]) };
    int n;
    if (scanf ("%d", &n) != 1) {
        return 1;
    }

    float* sites = malloc (sizeof (float) * 2 * n);
    for (int i = 0; i < n; i++) {
        if (scanf ("%f %f", &sites[2 * i], &sites[2 * i + 1]) != 2) {
            return 1;
        }
    }

    int facets = 0;
    int* counts = NULL;
    float** corners = NULL;
    float* siteOut = NULL;
    int result = create (bounds, n, sites, &facets, &counts, &corners, &siteOut);

    printf ("result %d facets %d\n", result, facets);
    for (int i = 0; i < facets; i++) {
        printf ("facet %d site %.9g %.9g corners %d\n", i, siteOut[2 * i], siteOut[2 * i + 1], counts[i]);
        for (int k = 0; k < counts[i]; k++) {
            printf ("  %.9g %.9g\n", corners[i][2 * k], corners[i][2 * k + 1]);
        }
    }

    return 0;
}
