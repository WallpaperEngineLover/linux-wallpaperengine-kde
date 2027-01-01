#include <catch2/catch_test_macros.hpp>

#include <cstdlib>
#include <filesystem>

#include <unistd.h>

#include "TestSupport.h"
#include "WallpaperEngine/Data/Utils/AtomicFile.h"
#include "WallpaperEngine/Data/Utils/WordChar.h"
#include "WallpaperEngine/Desktop/SessionType.h"
#include "WallpaperEngine/Editor/ByteOut.h"
#include "WallpaperEngine/Editor/FileIo.h"
#include "WallpaperEngine/Editor/SpacedFloats.h"
#include "WallpaperEngine/FileSystem/ScopedFileLock.h"
#include "WallpaperEngine/FileSystem/StateDirectory.h"

namespace fs = std::filesystem;
using namespace WallpaperEngine;
using Testing::readFile;
using Testing::writeFile;

namespace {
struct Folder : Testing::TempDir {
    Folder () : TempDir ("lwe-helpers-test") { }
};

size_t filesIn (const fs::path& folder) {
    size_t count = 0;

    for (const auto& entry : fs::directory_iterator (folder)) {
	(void)entry;
	count++;
    }

    return count;
}
}

TEST_CASE ("writeFileAtomic joins the chunks, replaces the file and leaves nothing behind", "[helpers]") {
    Folder folder;
    const auto target = folder.root / "data.bin";

    REQUIRE (Data::Utils::writeFileAtomic (target, { "ab", "cd", "", "ef" }));
    CHECK (readFile (target) == "abcdef");

    REQUIRE (Data::Utils::writeFileAtomic (target, std::string_view ("new")));
    CHECK (readFile (target) == "new");
    CHECK (filesIn (folder.root) == 1);
}

TEST_CASE ("writeFileAtomic writes a file with the longest name there is", "[helpers]") {
    Folder folder;
    const auto target = folder.root / std::string (255, 'n');

    REQUIRE (Data::Utils::writeFileAtomic (target, std::string_view ("first")));
    REQUIRE (Data::Utils::writeFileAtomic (target, std::string_view ("second")));
    CHECK (readFile (target) == "second");
    CHECK (filesIn (folder.root) == 1);
}

TEST_CASE ("writeFileAtomic fails without touching anything when the folder is missing", "[helpers]") {
    Folder folder;

    CHECK_FALSE (Data::Utils::writeFileAtomic (folder.root / "missing" / "data.bin", std::string_view ("x")));
    CHECK (filesIn (folder.root) == 0);
}

TEST_CASE ("a folder is not a file to read", "[helpers]") {
    Folder folder;

    CHECK_FALSE (Editor::tryReadText (folder.root).has_value ());
    CHECK_FALSE (Editor::tryReadBytes (folder.root).has_value ());
    CHECK (Editor::readText (folder.root).empty ());
    CHECK_THROWS (Editor::readBytes (folder.root));
    CHECK_FALSE (Editor::tryReadText (folder.root / "missing").has_value ());
}

TEST_CASE ("writeBytes and writeText replace the file whole", "[helpers]") {
    Folder folder;
    const auto target = folder.root / "out.bin";
    const std::vector<uint8_t> bytes { 0, 1, 2, 255 };

    REQUIRE (Editor::writeText (target, "a longer first text"));
    REQUIRE (Editor::writeBytes (target, bytes));
    const auto read = Editor::tryReadBytes (target);

    REQUIRE (read.has_value ());
    CHECK (*read == bytes);
    CHECK_FALSE (Editor::writeText (folder.root / "missing" / "out.bin", "x"));

    if (fs::exists ("/dev/full")) {
	CHECK_FALSE (Editor::writeText ("/dev/full", "x"));
	CHECK_FALSE (Editor::writeText ("/dev/full", std::string (100000, 'x')));
    }
}

TEST_CASE ("ByteOut writes little endian", "[helpers]") {
    std::vector<uint8_t> out;

    Editor::put16 (out, 0x0201);
    Editor::put32 (out, 0x06050403);
    Editor::putFloat (out, 1.0f);
    Editor::putText (out, "hi");

    const std::vector<uint8_t> expected { 1, 2, 3, 4, 5, 6, 0, 0, 0x80, 0x3f, 'h', 'i', 0 };

    CHECK (out == expected);

    // a reader stops at the first zero
    out.clear ();
    Editor::putText (out, std::string ("a\0b", 3));
    Editor::putText (out, "");
    CHECK (out == std::vector<uint8_t> { 'a', 0, 0 });
}

TEST_CASE ("spacedFloats reads the words like atof and pads with zero", "[helpers]") {
    const auto three = Editor::spacedFloats<3> ("1.5 -2  3");

    CHECK (three[0] == 1.5f);
    CHECK (three[1] == -2.0f);
    CHECK (three[2] == 3.0f);

    const auto padded = Editor::spacedFloats<3> ("4 x");

    CHECK (padded[0] == 4.0f);
    CHECK (padded[1] == 0.0f);
    CHECK (padded[2] == 0.0f);
    CHECK (Editor::spacedFloats<2> ("")[0] == 0.0f);
    CHECK (Editor::spacedFloats<2> ("1 2 3")[1] == 2.0f);
}

TEST_CASE ("isWordChar is what an identifier is made of", "[helpers]") {
    using Data::Utils::isWordChar;

    CHECK (isWordChar ('a'));
    CHECK (isWordChar ('Z'));
    CHECK (isWordChar ('7'));
    CHECK (isWordChar ('_'));
    CHECK_FALSE (isWordChar (' '));
    CHECK_FALSE (isWordChar ('.'));
    CHECK_FALSE (isWordChar ('\xe4'));
}

TEST_CASE ("the cache and state roots follow the XDG variables, else HOME", "[helpers]") {
    {
	Testing::EnvGuard cache ("XDG_CACHE_HOME", "/tmp/xdg-cache");
	Testing::EnvGuard state ("XDG_STATE_HOME", "/tmp/xdg-state");

	CHECK (FileSystem::cacheRoot () == fs::path ("/tmp/xdg-cache/linux-wallpaperengine"));
	CHECK (FileSystem::stateRoot () == fs::path ("/tmp/xdg-state/linux-wallpaperengine"));
    }

    {
	Testing::EnvGuard cache ("XDG_CACHE_HOME", "relative/path");
	Testing::EnvGuard state ("XDG_STATE_HOME", nullptr);
	Testing::EnvGuard home ("HOME", "/home/someone");

	CHECK (FileSystem::cacheRoot () == fs::path ("/home/someone/.cache/linux-wallpaperengine"));
	CHECK (FileSystem::stateRoot () == fs::path ("/home/someone/.local/state/linux-wallpaperengine"));
    }

    {
	Testing::EnvGuard cache ("XDG_CACHE_HOME", nullptr);
	Testing::EnvGuard home ("HOME", nullptr);

	CHECK (FileSystem::cacheRoot ().empty ());
    }
}

TEST_CASE ("the session type is empty when it is not set", "[helpers]") {
    {
	Testing::EnvGuard type ("XDG_SESSION_TYPE", "wayland");

	CHECK (Desktop::sessionType () == "wayland");
    }

    Testing::EnvGuard type ("XDG_SESSION_TYPE", nullptr);

    CHECK (Desktop::sessionType ().empty ());
}

TEST_CASE ("a file lock is taken and given back, and refuses a link when asked to", "[helpers]") {
    Folder folder;
    const auto lock = folder.root / ".lock";

    {
	FileSystem::ScopedFileLock first (lock);

	CHECK (fs::exists (lock));
    }

    { FileSystem::ScopedFileLock again (lock); }

    const auto link = folder.root / "link";

    fs::create_symlink (lock, link);

    { FileSystem::ScopedFileLock refused (link, false); }

    CHECK (fs::is_symlink (link));
}
