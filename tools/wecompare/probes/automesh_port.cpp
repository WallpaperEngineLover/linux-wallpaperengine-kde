// The port's counterpart of automesh_ref.cpp: automesh_port <alpha.pgm> <subdivision> <padding> <holes 0|1> prints the triangles one per line.
//   g++ -O2 -std=c++20 -ffp-contract=off -I src/WallpaperEngine/Editor tools/wecompare/probes/automesh_port.cpp src/WallpaperEngine/Editor/AutoMesh.cpp -o automesh_port
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include "AutoMesh.h"

int main (int argc, char** argv) {
    std::ifstream f (argv[1], std::ios::binary);
    std::string magic;
    int w, h, mx;
    f >> magic >> w >> h >> mx;
    f.get ();
    std::vector<uint8_t> alpha (static_cast<size_t> (w) * h);
    f.read (reinterpret_cast<char*> (alpha.data ()), static_cast<std::streamsize> (alpha.size ()));
    WallpaperEngine::Editor::AutoMeshOptions options;
    options.subdivision = std::atoi (argv[2]);
    options.padding = std::atoi (argv[3]);
    options.holes = std::atoi (argv[4]) != 0;
    for (const auto& t : WallpaperEngine::Editor::autoMeshTriangles (alpha.data (), w, h, options)) {
	std::printf ("%.9g %.9g %.9g %.9g %.9g %.9g\n", t[0], t[1], t[2], t[3], t[4], t[5]);
    }
    return 0;
}
