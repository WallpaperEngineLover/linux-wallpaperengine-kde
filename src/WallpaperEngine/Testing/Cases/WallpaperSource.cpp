#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <filesystem>
#include <fstream>
#include <unistd.h>

#include "TestSupport.h"
#include "WallpaperEngine/Editor/PackageWriter.h"
#include "WallpaperEngine/Editor/PathSafety.h"
#include "WallpaperEngine/Editor/WallpaperSource.h"

using namespace WallpaperEngine::Editor;
namespace fs = std::filesystem;
namespace WS = WallpaperEngine::Editor::WallpaperSource;

namespace {
using WallpaperEngine::Testing::readFile;
using WallpaperEngine::Testing::writeFile;

std::vector<uint8_t> bytesOf (const std::string& text) { return { text.begin (), text.end () }; }

struct Library : WallpaperEngine::Testing::TempDir {
    fs::path workspace;

    Library () : TempDir ("lwe-ws-test"), workspace (root / "workspace") {
	fs::create_directories (workspace);

	const auto item = root / "library" / "100";

	writeFile (
	    item / "project.json",
	    R"({"title": "Zebra", "type": "Scene", "file": "scene.json", "preview": "preview.jpg", })"
	);
	writeFile (item / "preview.jpg", "jpegbytes");
	writeFile (item / "notes.txt", "loose");
	writeFile (item / "shaders/blobsSM40/cache.dxs", "cache");
	{
	    const auto pkg = writePackage (
		{ { "scene.json", bytesOf (R"({"objects": []})") }, { "materials/a.json", bytesOf ("{}") } }
	    );

	    std::ofstream (item / "scene.pkg", std::ios::binary)
		.write (reinterpret_cast<const char*> (pkg.data ()), static_cast<std::streamsize> (pkg.size ()));
	}

	writeFile (
	    root / "library/700/project.json",
	    "{\n\t\"file\" : \"gifscene.json\",\n\t\"title\" : \"Gif\",\n\t\"type\" : \"scene\"\n}"
	);
	{
	    const auto pkg = writePackage ({ { "gifscene.json", bytesOf (R"({"objects": [1]})") } });

	    std::ofstream (root / "library/700/gifscene.pkg", std::ios::binary)
		.write (reinterpret_cast<const char*> (pkg.data ()), static_cast<std::streamsize> (pkg.size ()));
	}

	writeFile (root / "library/200/project.json", R"({"title": "Apple", "type": "video", "file": "a.mp4"})");
	writeFile (root / "library/300/project.json", R"({"title": "Mango", "type": "scene", "file": "scene.json"})");
	writeFile (root / "library/400/project.json", "this is not json");
	writeFile (root / "library/500/readme.txt", "no project.json");
    }
};
}

TEST_CASE ("a package reads back what the writer wrote and refuses what is not one", "[editor]") {
    const auto bytes = writePackage (
	{ { "scene.json", bytesOf ("{}") }, { "empty.txt", {} }, { "materials/a.json", bytesOf ("abc") } }
    );
    const auto files = readPackage (bytes);

    REQUIRE (files.size () == 3);
    CHECK (files[0].name == "scene.json");
    CHECK (files[0].data == bytesOf ("{}"));
    CHECK (files[1].data.empty ());
    CHECK (files[2].name == "materials/a.json");
    CHECK (files[2].data == bytesOf ("abc"));

    CHECK_THROWS_WITH (
	readPackage (bytesOf ("garbage that is long enough to look at")),
	Catch::Matchers::ContainsSubstring ("not a package")
    );
    CHECK_THROWS (readPackage ({}));
    CHECK_THROWS (readPackage (std::vector<uint8_t> (bytes.begin (), bytes.begin () + 20)));
    CHECK_THROWS_WITH (
	readPackage (std::vector<uint8_t> (bytes.begin (), bytes.end () - 2)),
	Catch::Matchers::ContainsSubstring ("past the end")
    );
}

TEST_CASE ("wallpapers are listed by title with what keeps them from being edited", "[editor]") {
    const Library library;
    const auto items = WS::listWallpapers (library.root / "library");

    REQUIRE (items.size () == 4);
    CHECK (items[0].title == "Apple");
    CHECK_FALSE (items[0].editable);
    CHECK_THAT (items[0].reason, Catch::Matchers::ContainsSubstring ("video"));
    CHECK (items[1].title == "Gif");
    CHECK (items[1].editable);
    CHECK (items[2].title == "Mango");
    CHECK_FALSE (items[2].editable);
    CHECK (items[2].reason == "no scene.json or scene package");
    CHECK (items[3].title == "Zebra");
    CHECK (items[3].id == "100");
    CHECK (items[3].type == "scene");
    CHECK (items[3].editable);
    CHECK (items[3].preview == library.root / "library/100/preview.jpg");
    CHECK (WS::describe (library.root / "library/500").id.empty ());
}

TEST_CASE ("the working copy of a read-only Workshop folder can be edited", "[editor]") {
    const Library library;

    for (const auto& entry : fs::recursive_directory_iterator (library.root / "library/100")) {
	if (entry.is_regular_file ()) {
	    fs::permissions (entry.path (), fs::perms::owner_read, fs::perm_options::replace);
	}
    }

    const auto copy = WS::createWorkingCopy (WS::describe (library.root / "library/100"), library.workspace);

    for (const auto& entry : fs::recursive_directory_iterator (copy)) {
	if (entry.is_regular_file ()) {
	    CHECK ((fs::status (entry.path ()).permissions () & fs::perms::owner_write) != fs::perms::none);
	}
    }

    writeFile (copy / "project.json", "{}");

    for (const auto& entry : fs::recursive_directory_iterator (library.root / "library/100")) {
	if (entry.is_regular_file ()) {
	    fs::permissions (entry.path (), fs::perms::owner_read | fs::perms::owner_write, fs::perm_options::replace);
	}
    }
}

TEST_CASE ("a working copy unpacks the package next to the loose files and leaves the original alone", "[editor]") {
    const Library library;
    const auto item = WS::describe (library.root / "library/100");
    const auto copy = WS::createWorkingCopy (item, library.workspace);

    CHECK (copy == library.workspace / "100");
    CHECK (readFile (copy / "scene.json") == R"({"objects": []})");
    CHECK (readFile (copy / "materials/a.json") == "{}");
    CHECK (readFile (copy / "preview.jpg") == "jpegbytes");
    CHECK (readFile (copy / "notes.txt") == "loose");
    CHECK (readFile (copy / "project.json").find ("Zebra") != std::string::npos);
    CHECK_FALSE (fs::exists (copy / "scene.pkg"));
    CHECK_FALSE (fs::exists (copy / "shaders/blobsSM40"));
    CHECK (fs::exists (copy / ".lwe-origin"));
    CHECK_FALSE (fs::exists (library.workspace / ".100.partial"));

    CHECK (fs::exists (library.root / "library/100/scene.pkg"));
    CHECK_FALSE (fs::exists (library.root / "library/100/scene.json"));

    writeFile (copy / "mine.txt", "edit");
    CHECK_THROWS_WITH (
	WS::createWorkingCopy (item, library.workspace), Catch::Matchers::ContainsSubstring ("already a working copy")
    );
    WS::createWorkingCopy (item, library.workspace, true);
    CHECK_FALSE (fs::exists (copy / "mine.txt"));

    CHECK_THROWS_WITH (
	WS::createWorkingCopy (WS::describe (library.root / "library/200"), library.workspace),
	Catch::Matchers::ContainsSubstring ("video")
    );
}

TEST_CASE ("a scene file under another name is renamed in the working copy", "[editor]") {
    const Library library;
    const auto copy = WS::createWorkingCopy (WS::describe (library.root / "library/700"), library.workspace);

    CHECK (readFile (copy / "scene.json") == R"({"objects": [1]})");
    CHECK_FALSE (fs::exists (copy / "gifscene.json"));
    CHECK (
	readFile (copy / "project.json")
	== "{\n\t\"file\" : \"scene.json\",\n\t\"title\" : \"Gif\",\n\t\"type\" : \"scene\"\n}"
    );
    CHECK (WS::describe (copy).editable);
    CHECK (readFile (library.root / "library/700/project.json").find ("gifscene.json") != std::string::npos);
}

TEST_CASE ("a package that names a file outside its folder makes no working copy", "[editor]") {
    const Library library;
    const auto pkg = writePackage ({ { "scene.json", bytesOf ("{}") }, { "../evil.txt", bytesOf ("x") } });

    writeFile (
	library.root / "library/600/project.json", R"({"title": "Evil", "type": "scene", "file": "scene.json"})"
    );
    std::ofstream (library.root / "library/600/scene.pkg", std::ios::binary)
	.write (reinterpret_cast<const char*> (pkg.data ()), static_cast<std::streamsize> (pkg.size ()));

    CHECK_THROWS_WITH (
	WS::createWorkingCopy (WS::describe (library.root / "library/600"), library.workspace),
	Catch::Matchers::ContainsSubstring ("leaves its folder")
    );
    CHECK_FALSE (fs::exists (library.workspace / "600"));
    CHECK_FALSE (fs::exists (library.workspace / ".600.partial"));
    CHECK_FALSE (fs::exists (library.root / "evil.txt"));
}

TEST_CASE ("new projects get a folder named after them", "[editor]") {
    const Library library;

    CHECK (WS::newProjectPath ("My Cool Wallpaper!", library.workspace) == library.workspace / "My-Cool-Wallpaper");
    CHECK (WS::newProjectPath ("???", library.workspace) == library.workspace / "wallpaper");

    fs::create_directories (library.workspace / "My-Cool-Wallpaper");
    fs::create_directories (library.workspace / "My-Cool-Wallpaper-2");
    CHECK (WS::newProjectPath ("My Cool Wallpaper", library.workspace) == library.workspace / "My-Cool-Wallpaper-3");
}

TEST_CASE ("a project folder is exported as a wallpaper folder", "[editor]") {
    const Library library;
    const auto copy = WS::createWorkingCopy (WS::describe (library.root / "library/100"), library.workspace);

    writeFile (copy / "scene.json", R"({"objects": [], "edited": true})");
    writeFile (copy / "models/new.json", "{}");

    const auto out = library.root / "out";

    WS::exportWallpaper (copy, out);

    CHECK (readFile (out / "project.json") == readFile (copy / "project.json"));
    CHECK (readFile (out / "preview.jpg") == "jpegbytes");
    CHECK_FALSE (fs::exists (out / ".lwe-origin"));

    const auto bytes = readFile (out / "scene.pkg");
    const auto files = readPackage (std::vector<uint8_t> (bytes.begin (), bytes.end ()));
    std::vector<std::string> names;

    names.reserve (files.size ());
    for (const auto& file : files) {
	names.push_back (file.name);
    }

    CHECK (names == std::vector<std::string> { "materials/a.json", "models/new.json", "notes.txt", "scene.json" });

    for (const auto& file : files) {
	if (file.name == "scene.json") {
	    CHECK (std::string (file.data.begin (), file.data.end ()).find ("edited") != std::string::npos);
	}
    }

    const auto back = WS::describe (out);

    CHECK (back.editable);
    CHECK (back.title == "Zebra");

    fs::remove (copy / "scene.json");
    CHECK_THROWS_WITH (
	WS::exportWallpaper (copy, library.root / "out2"), Catch::Matchers::ContainsSubstring ("no scene.json")
    );
}

TEST_CASE ("only a path that leaves its folder is refused, not one with two dots in a name", "[editor]") {
    CHECK (staysInside ("sounds/45 Wandering - The Glowing Sea, Pt..mp3"));
    CHECK (staysInside ("a/b/c.json"));
    CHECK (staysInside ("a..b/c"));
    CHECK_FALSE (staysInside (""));
    CHECK_FALSE (staysInside ("/etc/passwd"));
    CHECK_FALSE (staysInside ("../evil"));
    CHECK_FALSE (staysInside ("a/../../evil"));
    CHECK_FALSE (staysInside (".."));
    CHECK (plainName ("a..b"));
    CHECK_FALSE (plainName (".."));
    CHECK_FALSE (plainName ("a/b"));
    CHECK_FALSE (plainName (""));
}
