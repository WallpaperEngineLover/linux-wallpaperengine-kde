#include <catch2/catch_test_macros.hpp>

#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>

#include "WallpaperEngine/Data/Assets/Package.h"
#include "WallpaperEngine/Data/Parsers/PackageParser.h"
#include "WallpaperEngine/Data/Utils/FileIo.h"
#include "WallpaperEngine/Editor/ByteOut.h"
#include "WallpaperEngine/Editor/PackageWriter.h"

using namespace WallpaperEngine;
using namespace WallpaperEngine::Editor;

namespace {
Data::Assets::PackageUniquePtr parsePackage (const std::vector<uint8_t>& bytes) {
    return Data::Parsers::PackageParser::parse (
	std::make_shared<std::stringstream> (std::string (bytes.begin (), bytes.end ()))
    );
}

PackedFile file (const std::string& name, const std::string& text) {
    return { name, std::vector<uint8_t> (text.begin (), text.end ()) };
}

std::string read (const Data::Assets::Package& package, const Data::Assets::FileEntry& entry) {
    std::string out (entry.length, '\0');

    package.file->base ().clear ();
    package.file->base ().seekg (package.baseOffset + entry.offset);
    package.file->next (out.data (), out.size ());

    return out;
}
}

TEST_CASE ("a written package is read back by the engine's parser", "[editor]") {
    const auto bytes
	= writePackage ({ file ("scene.json", "{}"), file ("materials/a.json", "abc"), file ("empty.txt", "") });

    REQUIRE (std::memcmp (bytes.data () + 4, "PKGV0024", 8) == 0);

    const auto package = parsePackage (bytes);

    REQUIRE (package != nullptr);
    REQUIRE (package->files.size () == 3);
    CHECK (package->files[0]->filename == "scene.json");
    CHECK (package->files[1]->filename == "materials/a.json");
    CHECK (package->files[1]->offset == 2);
    CHECK (package->files[2]->length == 0);
    CHECK (read (*package, *package->files[1]) == "abc");
}

TEST_CASE ("package names are cleaned up and repeats dropped", "[editor]") {
    const auto package = parsePackage (writePackage (
	{ file ("models\\\\a.json", "1"), file ("models//a.json", "2"), file ("models/a.json", "3"), file ("b", "4") }
    ));

    REQUIRE (package->files.size () == 2);
    CHECK (package->files[0]->filename == "models/a.json");
    CHECK (read (*package, *package->files[0]) == "1");
    CHECK (packedName ("a\\\\b//c") == "a/b/c");
}

TEST_CASE ("a package whose entries all point at one block is refused", "[editor]") {
    const auto entries = [] (const uint32_t secondOffset) {
	std::vector<uint8_t> bytes;

	put32 (bytes, 8);
	bytes.insert (bytes.end (), { 'P', 'K', 'G', 'V', '0', '0', '2', '4' });
	put32 (bytes, 2);

	for (const char name : { 'a', 'b' }) {
	    put32 (bytes, 1);
	    bytes.push_back (static_cast<uint8_t> (name));
	    put32 (bytes, name == 'a' ? 0 : secondOffset);
	    put32 (bytes, 100);
	}

	bytes.insert (bytes.end (), secondOffset == 0 ? 100 : 200, 0x41);

	return bytes;
    };

    CHECK (readPackage (entries (100)).size () == 2);
    CHECK_THROWS (readPackage (entries (0)));
}

TEST_CASE ("an empty package is refused", "[editor]") { CHECK_THROWS (writePackage ({})); }

TEST_CASE ("repacking the library's packages gives the same bytes", "[.editorpkg]") {
    const char* dir = std::getenv ("LWE_EDITOR_PKG_DIR");

    if (dir == nullptr) {
	SKIP ("LWE_EDITOR_PKG_DIR is not set");
    }

    int checked = 0;
    std::string failures;

    for (const auto& entry : std::filesystem::recursive_directory_iterator (
	     dir, std::filesystem::directory_options::follow_directory_symlink
	 )) {
	if (!entry.is_regular_file () || entry.path ().extension () != ".pkg") {
	    continue;
	}

	const std::vector<uint8_t> original = WallpaperEngine::Data::Utils::readBytes (entry.path ());
	const auto package = parsePackage (original);
	std::vector<PackedFile> files;

	for (const auto& item : package->files) {
	    const std::string data = read (*package, *item);

	    files.push_back ({ item->filename, std::vector<uint8_t> (data.begin (), data.end ()) });
	}

	const std::string version (reinterpret_cast<const char*> (original.data ()) + 4, original[0]);

	checked++;

	if (writePackage (files, version, false) != original) {
	    failures += entry.path ().string () + "\n";
	}
    }

    INFO (failures);
    REQUIRE (checked > 0);
    REQUIRE (failures.empty ());
}

TEST_CASE ("a wallpaper's package has the models without what they are compiled from", "[editor]") {
    const auto bytes = [] (const std::string& text) { return std::vector<uint8_t> (text.begin (), text.end ()); };
    const auto packed = readPackage (writeProjectPackage (
	{ { "materials/models/a/a.json", bytes (R"({"passes": []})") },
	  { "models/a/a.fbx", bytes ("fbx") },
	  { "models/a/a.json", bytes (R"({"normals": true})") },
	  { "models/a/a.mdl", bytes ("mdl") },
	  { "models/b/b.json", bytes (R"({"tangentspace": true})") },
	  { "models/b/b.mdl", bytes ("mdl") },
	  { "models/b/b.osmodel", bytes ("{}") },
	  { "models/b/b.osmodel.bin", bytes ("bin") },
	  { "models/c.json", bytes (R"({"material": "materials/c.json"})") },
	  { "models/c.obj", bytes ("obj") },
	  { "scene.json", bytes ("{}") },
	  { "scripts/data.bin", bytes ("own") } }
    ));
    std::vector<std::string> names;

    names.reserve (packed.size ());
    for (const auto& file : packed) {
	names.push_back (file.name);
    }

    CHECK (
	names
	== std::vector<std::string> { "materials/models/a/a.json", "models/a/a.mdl", "models/b/b.mdl", "models/c.json",
				      "scene.json", "scripts/data.bin" }
    );
}
