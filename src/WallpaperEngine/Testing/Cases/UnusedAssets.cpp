#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <unistd.h>

#include "TestSupport.h"
#include "WallpaperEngine/Editor/UnusedAssets.h"

using namespace WallpaperEngine::Editor;

namespace {
void put (const std::filesystem::path& root, const std::string& path, const std::string& text = "x") {
    WallpaperEngine::Testing::writeFile (root / path, text);
}
}

TEST_CASE ("clean project lists the files nothing uses", "[editor]") {
    const WallpaperEngine::Testing::TempDir dir ("lwe-unused");
    const auto& root = dir.root;

    put (root, "project.json", R"({"file": "scene.json", "title": "t"})");
    put (root, "preview.jpg");
    put (
	root, "scene.json",
	R"({"objects": [{"image": "models/a.json", "name": "a"}, {"particle": "particles/p.json"}, {"sound": ["sounds/s.mp3"]}]})"
    );
    put (root, "models/a.json", R"({"material": "materials/a.json"})");
    put (root, "materials/a.json", R"({"passes": [{"shader": "genericimage2", "textures": ["a", "util/white"]}]})");
    put (root, "materials/a.tex");
    put (root, "materials/a.tex-json", "{}");
    put (root, "materials/util/white.tex");
    put (root, "shaders/genericimage2.frag", "#include \"common.h\"\n");
    put (root, "shaders/genericimage2.vert");
    put (root, "shaders/common.h");
    put (root, "shaders/blobsSM40/x.dxs");
    put (
	root, "particles/p.json",
	R"({"material": "materials/particle/halo.json", "children": [{"name": "particles/child.json"}]})"
    );
    put (root, "particles/child.json", "{}");
    put (root, "materials/particle/halo.json", R"({"passes": [{"textures": ["particle/halo"]}]})");
    put (root, "materials/particle/halo.tex");
    put (root, "sounds/s.mp3");
    put (root, "materials/old.tex");
    put (root, "materials/old.json", R"({"passes": [{"textures": ["old"]}]})");
    put (root, "sounds/unused.wav");
    put (root, "scripts/camera_paths_9.json");

    CHECK (
	unusedAssets (root)
	== std::vector<std::string> { "materials/old.json", "materials/old.tex", "scripts/camera_paths_9.json",
				      "sounds/unused.wav" }
    );
}

TEST_CASE ("clean project keeps every file whose name differs from a used one only in case", "[editor]") {
    const WallpaperEngine::Testing::TempDir dir ("lwe-unused-case");
    const auto& root = dir.root;

    put (root, "project.json", R"({"file": "scene.json", "title": "t"})");
    put (root, "scene.json", R"({"objects": [{"sound": ["sounds/Boom.mp3"]}]})");
    put (root, "sounds/Boom.mp3");
    put (root, "sounds/boom.mp3");
    put (root, "sounds/other.mp3");

    CHECK (unusedAssets (root) == std::vector<std::string> { "sounds/other.mp3" });
}
