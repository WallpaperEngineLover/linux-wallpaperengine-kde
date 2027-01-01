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
    put (root, "materials/a.png");
    put (root, "materials/a.psd");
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
    put (root, "materials/old.jpg");
    put (root, "materials/old.ico");
    put (root, "materials/old.json", R"({"passes": [{"textures": ["old"]}]})");
    put (root, "sounds/unused.wav");
    put (root, "scripts/camera_paths_9.json");

    CHECK (
	unusedAssets (root)
	== std::vector<std::string> { "materials/old.ico", "materials/old.jpg", "materials/old.json",
				      "materials/old.tex", "scripts/camera_paths_9.json", "sounds/unused.wav" }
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

TEST_CASE ("clean project keeps what a used model is compiled from", "[editor]") {
    const WallpaperEngine::Testing::TempDir dir ("lwe-unused-model");
    const auto& root = dir.root;

    put (root, "project.json", R"({"file": "scene.json", "title": "t"})");
    put (root, "scene.json", R"({"objects": [{"model": "models/a/a.mdl"}, {"model": "models/b/b.mdl"}]})");

    for (const char* file : { "a.mdl", "A.fbx", "a.mtl", "other.fbx" }) {
	put (root, std::string ("models/a/") + file);
    }

    put (root, "models/b/b.mdl");
    put (root, "models/b/b.osmodel", R"({"buffers": [{"uri": "numbers.bin"}]})");
    put (root, "models/b/b.osmodel.bin");
    put (root, "models/b/numbers.bin");
    put (root, "models/b/old.bin");
    put (root, "models/c/c.mdl");
    put (root, "models/c/c.fbx");

    CHECK (
	unusedAssets (root)
	== std::vector<std::string> { "models/a/other.fbx", "models/b/old.bin", "models/c/c.fbx", "models/c/c.mdl" }
    );
}

TEST_CASE ("clean project keeps what a script or a file with a capital extension names", "[editor]") {
    const WallpaperEngine::Testing::TempDir dir ("lwe-unused-script");
    const auto& root = dir.root;

    put (root, "project.json", R"({"file": "scene.json", "title": "t"})");
    put (
	root, "scene.json",
	R"({"objects": [{"image": "models/A.JSON", "alpha": {"value": 1, "script": "// don't\nimport * as M from 'mine';\n)"
	    + std::string (500, ' ')
	    + R"(engine.registerAsset('models/made.json');\nlet p = \"particles/made.json\";"}}]})"
    );
    put (root, "models/A.JSON", R"({"material": "materials/a.json"})");
    put (root, "materials/a.json", R"({"passes": [{"shader": "own"}]})");
    put (root, "shaders/own.frag", "// 5\" wide\n#include \"own.h\"\n");
    put (root, "shaders/own.h");
    put (root, "models/made.json", "{}");
    put (root, "particles/made.json", "{}");
    put (root, "scripts/jsmodules/mine.js");
    put (root, "models/left.json", "{}");

    CHECK (unusedAssets (root) == std::vector<std::string> { "models/left.json" });
}

TEST_CASE ("clean project keeps what a JSON file names behind a comment with a quote", "[editor]") {
    const WallpaperEngine::Testing::TempDir dir ("lwe-unused-comment");
    const auto& root = dir.root;

    put (root, "project.json", R"({"file": "scene.json", "title": "t"})");
    put (root, "scene.json", R"({"objects": [{"image": "models/a.json"}]})");
    put (root, "models/a.json", "{ // 3\" wide\n\"material\": \"materials/a.json\"}");
    put (root, "materials/a.json", "/* 5\" */ {\"passes\": [{\"textures\": [\"wood\"]}]}");
    put (root, "materials/wood.tex");
    put (root, "materials/left.tex");

    CHECK (unusedAssets (root) == std::vector<std::string> { "materials/left.tex" });
}

TEST_CASE ("clean project keeps the material a model names behind a byte that looks like a letter", "[editor]") {
    const WallpaperEngine::Testing::TempDir dir ("lwe-unused-material");
    const auto& root = dir.root;
    const std::string model = "MDLV0014" + std::string ("\0\x01N", 3) + "materials/a.json" + std::string ("\0\0", 2)
	+ std::string (500, '5') + "materials/b.json" + std::string (1, '\0');

    put (root, "project.json", R"({"file": "scene.json", "title": "t"})");
    put (root, "scene.json", R"({"objects": [{"model": "models/m.mdl"}, {"sound": ["sounds/\u00e4\u7af9.mp3"]}]})");
    put (root, "models/m.mdl", model);
    put (root, "materials/a.json", "{}");
    put (root, "materials/b.json", "{}");
    put (root, "materials/c.json", "{}");
    put (root, "sounds/\xc3\xa4\xe7\xab\xb9.mp3");
    put (root, "shaders/blobs.frag");

    CHECK (unusedAssets (root) == std::vector<std::string> { "materials/c.json", "shaders/blobs.frag" });
}
