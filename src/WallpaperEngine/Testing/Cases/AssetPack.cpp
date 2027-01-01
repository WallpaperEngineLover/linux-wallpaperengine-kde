#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <unistd.h>

#include "TestSupport.h"
#include "WallpaperEngine/Editor/AssetPack.h"
#include "WallpaperEngine/Editor/ProjectStorage.h"

using namespace WallpaperEngine::Editor;
namespace fs = std::filesystem;
using json = nlohmann::json;

namespace {
struct Scratch : WallpaperEngine::Testing::TempDir {
    Scratch () : TempDir ("lwe-assetpack-test") { }

    void file (const std::string& relative, const std::string& text) const {
	WallpaperEngine::Testing::writeFile (root / relative, text);
    }
};

json sceneWithTree () {
    return json::parse (R"({
	"objects": [
	    {"id": 3, "name": "Flare", "image": "models/flare.json", "origin": "0 0 0"},
	    {"id": 4, "name": "Child", "particle": "particles/spark.json", "parent": 3},
	    {"id": 5, "name": "Other", "image": "models/other.json"},
	    {"id": 6, "name": "Grand", "text": "hi", "parent": 4, "effects": [{"id": 9, "file": "effects/tint/effect.json", "passes": [{"id": 10}]}]}
	]})");
}
}

TEST_CASE ("the layers of a scene and what hangs below them", "[editor]") {
    const json scene = sceneWithTree ();
    const auto all = AssetPack::layers (scene);

    REQUIRE (all.size () == 4);
    CHECK (all[0].kind == "image");
    CHECK (all[1].kind == "particle");
    CHECK (all[1].parent == 3);
    CHECK (all[3].kind == "text");

    CHECK (AssetPack::withDescendants (scene, { 3 }) == std::vector<int> { 3, 4, 6 });
    CHECK (AssetPack::withDescendants (scene, { 4 }) == std::vector<int> { 4, 6 });
    CHECK (AssetPack::withDescendants (scene, { 5, 6 }) == std::vector<int> { 5, 6 });
    CHECK (AssetPack::withDescendants (scene, {}).empty ());
}

TEST_CASE ("shared layers are written as an asset item and read back", "[editor]") {
    Scratch scratch;

    scratch.file ("project/models/flare.json", R"({"material": "materials/flare.json"})");
    scratch.file ("project/materials/flare.json", R"({"passes": [{"textures": ["flare"]}]})");
    scratch.file ("project/materials/flare.tex", "TEX");
    scratch.file ("project/particles/spark.json", R"({"material": "materials/particle/spark.json"})");
    scratch.file ("project/materials/particle/spark.json", R"({"passes": [{"textures": ["particle/spark"]}]})");
    scratch.file ("project/materials/particle/spark.tex", "TEX");
    scratch.file ("project/models/other.json", R"({"material": "materials/other.json"})");
    scratch.file ("project/materials/other.json", "{}");
    scratch.file ("project/preview.jpg", "JPG");
    scratch.file ("picture.jpg", "JPEG");

    AssetPack::Request request;

    request.project = scratch.root / "project";
    request.layers = { 3 };
    request.title = "Flare pack";
    request.description = "a flare";
    request.tags = { "Fire" };
    request.preview = scratch.root / "picture.jpg";

    const fs::path out = AssetPack::folderFor (scratch.root, request.title);
    const auto result = AssetPack::write (sceneWithTree (), request, out);

    REQUIRE (result.ok);
    CHECK (out == scratch.root / ".assets" / "Flare pack");
    CHECK (fs::exists (out / "contents/models/flare.json"));
    CHECK (fs::exists (out / "contents/materials/flare.tex"));
    CHECK (fs::exists (out / "contents/particles/spark.json"));
    CHECK (fs::exists (out / "contents/materials/particle/spark.tex"));
    CHECK_FALSE (fs::exists (out / "contents/models/other.json"));
    CHECK (fs::exists (out / "preview.jpg"));

    const auto pack = AssetPack::read (out);

    REQUIRE (pack.has_value ());
    CHECK (pack->title == "Flare pack");
    CHECK (pack->kind == "assets");
    CHECK_FALSE (pack->variants);
    CHECK (pack->objects.size () == 3);

    const auto top = AssetPack::topLevel (*pack);

    REQUIRE (top.size () == 1);
    CHECK (top[0].name == "Flare");

    const auto taken = AssetPack::take (*pack, {});

    REQUIRE (taken.objects.size () == 3);
    CHECK_FALSE (taken.objects[0].contains ("id"));
    CHECK (taken.parents == std::vector<int> { -1, 0, 1 });
    CHECK (taken.oldIds == std::vector<int> { 3, 4, 6 });
    CHECK_FALSE (taken.objects[2]["effects"][0].contains ("id"));
    CHECK_FALSE (taken.objects[2]["effects"][0]["passes"][0].contains ("id"));

    bool sawTexture = false;

    for (const auto& [name, source] : taken.files) {
	sawTexture = sawTexture || (name == "materials/flare.tex" && fs::exists (source));
    }

    CHECK (sawTexture);

    {
	auto project = json::parse (std::ifstream (out / "project.json"));

	project["workshopid"] = "4242";
	std::ofstream (out / "project.json") << project.dump ();
    }

    const auto before = std::distance (fs::directory_iterator (out.parent_path ()), fs::directory_iterator ());

    REQUIRE (AssetPack::write (sceneWithTree (), request, out).ok);
    CHECK (AssetPack::read (out)->workshopId == "4242");

    // a folder is no preview picture: the share fails and the earlier one stays whole
    request.preview = scratch.root;
    CHECK_FALSE (AssetPack::write (sceneWithTree (), request, out).ok);
    REQUIRE (AssetPack::read (out).has_value ());
    CHECK (AssetPack::read (out)->workshopId == "4242");
    CHECK (fs::exists (out / "contents/particles/spark.json"));
    CHECK (std::distance (fs::directory_iterator (out.parent_path ()), fs::directory_iterator ()) == before);
}

TEST_CASE ("an asset pack can be taken one layer at a time", "[editor]") {
    Scratch scratch;

    scratch.file (
	"pack/project.json", R"({"category": "Asset", "file": "assets.json", "title": "T", "variantsenabled": true})"
    );
    scratch.file (
	"pack/assets.json",
	R"({"objects": [{"id": 8, "name": "A", "image": "models/a.json"}, {"id": 9, "name": "B", "image": "models/b.json"}, {"id": 10, "name": "B child", "parent": 9}]})"
    );
    scratch.file ("pack/contents/models/a.json", "{}");
    scratch.file ("pack/contents/models/b.json", "{}");

    const auto pack = AssetPack::read (scratch.root / "pack");

    REQUIRE (pack.has_value ());
    CHECK (pack->variants);
    CHECK (AssetPack::topLevel (*pack).size () == 2);

    const auto taken = AssetPack::take (*pack, { 9 });

    REQUIRE (taken.objects.size () == 2);
    CHECK (taken.oldIds == std::vector<int> { 9, 10 });
    CHECK (taken.parents == std::vector<int> { -1, 0 });
    REQUIRE (taken.files.size () == 1);
    CHECK (taken.files[0].first == "models/b.json");
}

TEST_CASE ("the layers of an asset pack keep the order they are drawn in", "[editor]") {
    Scratch scratch;

    scratch.file ("pack/project.json", R"({"category": "Asset", "file": "assets.json", "title": "T"})");
    // a shadow is drawn before the layer it hangs on; the last three hang on each other
    scratch.file (
	"pack/assets.json",
	R"({"objects": [{"id": 5, "name": "Shadow", "parent": 9}, {"id": 7, "name": "Deep", "parent": 5}, {"id": 9, "name": "Tree"},
	{"id": 11, "parent": 12}, {"id": 12, "parent": 11}, {"id": 13, "parent": 12}]})"
    );

    const auto pack = AssetPack::read (scratch.root / "pack");

    REQUIRE (pack.has_value ());

    const auto taken = AssetPack::take (*pack, {});

    CHECK (taken.oldIds == std::vector<int> { 5, 7, 9, 11, 12, 13 });
    CHECK (taken.parents == std::vector<int> { 2, 0, -1, -1, -1, -1 });
    CHECK (AssetPack::take (*pack, { 9 }).oldIds == std::vector<int> { 5, 7, 9 });
}

TEST_CASE ("only asset items are packs, and they are found in a content folder", "[editor]") {
    Scratch scratch;

    scratch.file ("content/1/project.json", R"({"type": "scene", "file": "scene.json", "title": "wallpaper"})");
    scratch.file ("content/2/project.json", R"({"category": "Asset", "file": "assets.json", "title": "B pack"})");
    scratch.file ("content/2/assets.json", R"({"objects": []})");
    scratch.file ("content/3/project.json", R"({"category": "Asset", "file": "script.json", "title": "A script"})");
    scratch.file ("content/3/script.json", R"({"script": "export function update(v) { return v; }", "type": "Vec3"})");
    scratch.file ("content/4/project.json", R"({"category": "Asset", "file": "../x.json", "title": "bad"})");
    scratch.file ("content/5/project.json", R"({"category": "Asset", "file": "assets.json", "title": "deep"})");
    scratch.file (
	"content/5/assets.json",
	R"({"objects": [{"id": 1, "x": )" + std::string (100000, '[') + std::string (100000, ']') + "}]}"
    );

    const auto packs = AssetPack::find ({ scratch.root / "content" });

    REQUIRE (packs.size () == 2);
    CHECK (packs[0].title == "A script");
    CHECK (packs[0].kind == "script");
    CHECK (packs[0].scriptType == "Vec3");
    CHECK (packs[1].title == "B pack");
    CHECK (packs[1].kind == "assets");
}

TEST_CASE ("sharing needs a title and something to share", "[editor]") {
    Scratch scratch;
    AssetPack::Request request;

    request.project = scratch.root;
    CHECK_FALSE (AssetPack::write (sceneWithTree (), request, scratch.root / "o").ok);

    request.title = "x";
    CHECK_FALSE (AssetPack::write (sceneWithTree (), request, scratch.root / "o").ok);

    request.layers = { 99 };
    CHECK_FALSE (AssetPack::write (sceneWithTree (), request, scratch.root / "o").ok);

    request.layers.clear ();
    request.script = "export function update(v) { return v; }";
    request.scriptType = "Vec3";
    REQUIRE (AssetPack::write ({}, request, scratch.root / "script").ok);

    const auto pack = AssetPack::read (scratch.root / "script");

    REQUIRE (pack.has_value ());
    CHECK (pack->kind == "script");
    CHECK (pack->script == request.script);

    request.script.clear ();
    request.effect = "effects/missing/effect.json";
    CHECK_FALSE (AssetPack::write ({}, request, scratch.root / "effect").ok);
}

TEST_CASE ("a project's script stores are kept apart and can be cleaned", "[editor]") {
    Scratch scratch;
    const fs::path a = ProjectStorage::folderFor (scratch.root / "stores", "/w/one");
    const fs::path b = ProjectStorage::folderFor (scratch.root / "stores", "/w/two");

    CHECK (a != b);
    CHECK (a == ProjectStorage::folderFor (scratch.root / "stores", "/w/one"));
    CHECK (ProjectStorage::identityFor ("/w/one") == "/w/one/scene.json");
    CHECK_FALSE (ProjectStorage::hasData (a));

    fs::create_directories (a);
    std::ofstream (a / "empty.bin", std::ios::binary) << "LSBK0001" << std::string (4, '\0');
    CHECK_FALSE (ProjectStorage::hasData (a));

    std::ofstream (a / "full.bin", std::ios::binary) << "LSBK0001" << std::string (4, '\1') << "entry";
    std::ofstream (a / "note.txt") << "kept";
    CHECK (ProjectStorage::hasData (a));
    CHECK (ProjectStorage::clean (a) == 2);
    CHECK_FALSE (ProjectStorage::hasData (a));
    CHECK (fs::exists (a / "note.txt"));
    CHECK (ProjectStorage::clean (b) == 0);
}

TEST_CASE ("a layer shared without the one it hangs on is a pack of its own", "[editor]") {
    Scratch scratch;
    AssetPack::Request request;

    request.project = scratch.root / "project";
    request.title = "Child";
    request.layers = { 4, 5 };
    request.variants = true;
    REQUIRE (AssetPack::write (sceneWithTree (), request, scratch.root / "pack").ok);

    auto pack = AssetPack::read (scratch.root / "pack");

    REQUIRE (pack.has_value ());
    REQUIRE (pack->objects.size () == 3);
    CHECK_FALSE (pack->objects[0].contains ("parent"));
    CHECK (pack->objects[2]["parent"] == 4);
    CHECK (AssetPack::topLevel (*pack).size () == 2);

    pack->objects[0]["parent"] = 3;
    CHECK (AssetPack::topLevel (*pack).size () == 2);

    pack->objects[0]["parent"] = 6;

    const auto taken = AssetPack::take (*pack, {});

    REQUIRE (taken.objects.size () == 3);
    CHECK_FALSE (taken.objects[2]["effects"][0].contains ("id"));
}
