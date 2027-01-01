#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <array>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <unistd.h>

#include "TestSupport.h"
#include "WallpaperEngine/Editor/VideoWallpaper.h"
#include "WallpaperEngine/Editor/WallpaperSource.h"
#include "WallpaperEngine/Media/CoverImage.h"

using namespace WallpaperEngine::Editor;
namespace fs = std::filesystem;
namespace VW = WallpaperEngine::Editor::VideoWallpaper;
using nlohmann::json;

namespace {
using WallpaperEngine::Testing::readFile;
using WallpaperEngine::Testing::writeFile;

struct Scratch : WallpaperEngine::Testing::TempDir {
    Scratch () : TempDir ("lwe-video-test") { }
};
}

TEST_CASE ("a video project.json has the keys the library's video wallpapers have", "[editor]") {
    VW::Settings settings;

    settings.title = "Rain";
    settings.description = "A rainy window";
    settings.file = "rain.mp4";
    settings.preview = "preview.jpg";
    settings.tags = { "Anime", "Nature" };
    settings.schemeColor = "0.25 0.5 0.75";

    const json project = VW::projectJson (settings);

    CHECK (project["type"] == "video");
    CHECK (project["file"] == "rain.mp4");
    CHECK (project["title"] == "Rain");
    CHECK (project["preview"] == "preview.jpg");
    CHECK (project["tags"] == json::array ({ "Anime", "Nature" }));
    CHECK (project["contentrating"] == "Everyone");
    CHECK (project["visibility"] == "public");
    CHECK (project["general"]["properties"]["schemecolor"]["type"] == "color");
    CHECK (project["general"]["properties"]["schemecolor"]["value"] == "0.25 0.5 0.75");

    settings.preview.clear ();
    CHECK_FALSE (VW::projectJson (settings).contains ("preview"));
}

TEST_CASE ("a video project is made from a video file and read and written back without losing keys", "[editor]") {
    const Scratch scratch;

    writeFile (scratch.root / "clip one.mp4", std::string (2 * 1024 * 1024, 'v'));

    VW::Settings settings;

    settings.title = "My Clip";
    settings.tags = { "Abstract" };

    const auto folder = VW::createProject (scratch.root / "workspace", scratch.root / "clip one.mp4", settings);

    CHECK (folder == scratch.root / "workspace" / "My-Clip");
    CHECK (readFile (folder / "clip one.mp4").size () == 2 * 1024 * 1024);
    CHECK (fs::exists (folder / "project.json"));
    CHECK (fs::exists (scratch.root / "clip one.mp4"));
    CHECK_FALSE (fs::equivalent (scratch.root / "clip one.mp4", folder / "clip one.mp4"));

    const auto read1 = VW::readSettings (folder);

    REQUIRE (read1);
    CHECK (read1->title == "My Clip");
    CHECK (read1->file == "clip one.mp4");
    CHECK (read1->tags == std::vector<std::string> { "Abstract" });
    CHECK (read1->schemeColor == "0 0 0");

    CHECK (
	VW::createProject (scratch.root / "workspace", scratch.root / "clip one.mp4", settings)
	== scratch.root / "workspace" / "My-Clip-2"
    );

    writeFile (
	folder / "project.json",
	"{\n\t\"contentrating\" : \"Everyone\",\n\t\"file\" : \"clip one.mp4\",\n\t\"general\" : {\"properties\" : "
	"{\"schemecolor\" : {\"order\" : 7, \"type\" : \"color\", \"value\" : \"1 1 1\"}}},\n"
	"\t\"title\" : \"Old\",\n\t\"type\" : \"video\",\n\t\"workshopid\" : \"123\",\n}"
    );

    auto edited = *VW::readSettings (folder);

    CHECK (edited.title == "Old");
    CHECK (edited.schemeColor == "1 1 1");

    edited.title = "New";
    edited.schemeColor = "0.5 0.5 0.5";
    edited.contentRating = "Mature";
    VW::writeSettings (folder, edited);

    const json after = json::parse (readFile (folder / "project.json"));

    CHECK (after["title"] == "New");
    CHECK (after["contentrating"] == "Mature");
    CHECK (after["workshopid"] == "123");
    CHECK (after["general"]["properties"]["schemecolor"]["order"] == 7);
    CHECK (after["general"]["properties"]["schemecolor"]["value"] == "0.5 0.5 0.5");
    CHECK (after["version"] == 1);

    writeFile (scratch.root / "scene" / "project.json", R"({"type": "scene", "file": "scene.json"})");
    CHECK_FALSE (VW::readSettings (scratch.root / "scene"));
    CHECK_FALSE (VW::readSettings (scratch.root / "nothing"));
}

TEST_CASE ("a video project that is not usable is refused and nothing is left behind", "[editor]") {
    const Scratch scratch;

    CHECK_THROWS_WITH (
	VW::createProject (scratch.root / "workspace", scratch.root / "missing.mp4", {}),
	Catch::Matchers::ContainsSubstring ("no video file")
    );
    CHECK_FALSE (fs::exists (scratch.root / "workspace" / "missing"));
}

TEST_CASE ("a file that is copied over another one is whole or not there", "[editor]") {
    const Scratch scratch;
    const fs::path clip = scratch.root / "clip.mp4";
    const fs::path other = scratch.root / "other.mp4";

    writeFile (clip, "the clip");
    VW::copyFile (clip, clip);
    CHECK (readFile (clip) == "the clip");

    CHECK_THROWS (VW::copyFile (scratch.root / "missing.mp4", clip));
    CHECK (readFile (clip) == "the clip");

    writeFile (other, "somebody else's");
    fs::remove (clip);
    fs::create_symlink (other, clip);
    writeFile (scratch.root / "new.mp4", "new");
    VW::copyFile (scratch.root / "new.mp4", clip);
    CHECK_FALSE (fs::is_symlink (clip));
    CHECK (readFile (clip) == "new");
    CHECK (readFile (other) == "somebody else's");
    CHECK (std::distance (fs::directory_iterator (scratch.root), fs::directory_iterator ()) == 3);

    fs::permissions (other, fs::perms::owner_read | fs::perms::group_read);
    VW::copyFile (other, clip);
    CHECK ((fs::status (clip).permissions () & fs::perms::owner_write) != fs::perms::none);
    CHECK ((fs::status (other).permissions () & fs::perms::owner_write) == fs::perms::none);
}

TEST_CASE ("a file that is not a video is not probed or decoded", "[editor]") {
    const Scratch scratch;

    writeFile (scratch.root / "text.mp4", "this is plain text, not a video");

    const auto info = VW::probe (scratch.root / "text.mp4");

    CHECK_FALSE (info.ok);
    CHECK_FALSE (info.error.empty ());
    CHECK_FALSE (VW::probe (scratch.root / "nothing.mp4").ok);
    CHECK_FALSE (VW::frameAt (scratch.root / "text.mp4", 1.0));
    CHECK_FALSE (VW::frameAt (scratch.root / "nothing.mp4", 0.0));
}

TEST_CASE ("a video a phone turned is measured and shown the way it plays", "[editor]") {
    // one 16 x 8 frame (red, green, blue and white quarters) of pixels twice as wide as high, turned 90 degrees to the
    // left
    const auto movie = WallpaperEngine::Media::decodeDataUrl (
	"data:video/quicktime;base64,"
	"AAAAFGZ0eXBxdCAgAAACAHF0ICAAAAAId2lkZQAAAYhtZGF0/wAA/wAA/wAA/wAA/wAA/wAA/wAA/wAAAP8AAP8AAP8AAP8A"
	"AP8AAP8AAP8AAP8A/wAA/wAA/wAA/wAA/wAA/wAA/wAA/wAAAP8AAP8AAP8AAP8AAP8AAP8AAP8AAP8A/wAA/wAA/wAA/wAA"
	"/wAA/wAA/wAA/wAAAP8AAP8AAP8AAP8AAP8AAP8AAP8AAP8A/wAA/wAA/wAA/wAA/wAA/wAA/wAA/wAAAP8AAP8AAP8AAP8A"
	"AP8AAP8AAP8AAP8AAAD/AAD/AAD/AAD/AAD/AAD/AAD/AAD/////////////////////////////////AAD/AAD/AAD/AAD/"
	"AAD/AAD/AAD/AAD/////////////////////////////////AAD/AAD/AAD/AAD/AAD/AAD/AAD/AAD/////////////////"
	"////////////////AAD/AAD/AAD/AAD/AAD/AAD/AAD/AAD/////////////////////////////////AAAC5W1vb3YAAABs"
	"bXZoZAAAAAAAAAAAAAAAAAAAA+gAAAPoAAEAAAEAAAAAAAAAAAAAAAABAAAAAAAAAAAAAAAAAAAAAQAAAAAAAAAAAAAAAAAA"
	"QAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAIAAAJxdHJhawAAAFx0a2hkAAAAAwAAAAAAAAAAAAAAAQAAAAAAAAPo"
	"AAAAAAAAAAAAAAAAAAAAAAAAAAD//wAAAAAAAAABAAAAAAAAAAAAAAAAAAAAAAAAQAAAAAAQAAAACAAAAAAAJGVkdHMAAAAc"
	"ZWxzdAAAAAAAAAABAAAD6AAAAAAAAQAAAAABpW1kaWEAAAAgbWRoZAAAAAAAAAAAAAAAAAAAQAAAAEAAf/8AAAAAAC1oZGxy"
	"AAAAAG1obHJ2aWRlAAAAAAAAAAAAAAAADFZpZGVvSGFuZGxlcgAAAVBtaW5mAAAAFHZtaGQAAAABAAAAAAAAAAAAAAAsaGRs"
	"cgAAAABkaGxydXJsIAAAAAAAAAAAAAAAAAtEYXRhSGFuZGxlcgAAACRkaW5mAAAAHGRyZWYAAAAAAAAAAQAAAAx1cmwgAAAA"
	"AQAAAORzdGJsAAAAgHN0c2QAAAAAAAAAAQAAAHByYXcgAAAAAAAAAAEAAAAARkZNUAAAAAAAAAQAABAACABIAAAASAAAAAAA"
	"AAABDUxhdmMgcmF3dmlkZW8AAAAAAAAAAAAAAAAAAAAAAAAAGP//AAAACmZpZWwBAAAAABBwYXNwAAAAAgAAAAEAAAAYc3R0"
	"cwAAAAAAAAABAAAAAQAAQAAAAAAcc3RzYwAAAAAAAAABAAAAAQAAAAEAAAABAAAAFHN0c3oAAAAAAAABgAAAAAEAAAAUc3Rj"
	"bwAAAAAAAAABAAAAJAAAAER0YXB0AAAAFGNsZWYAAAAAACAAAAAIAAAAAAAUcHJvZgAAAAAAIAAAAAgAAAAAABRlbm9mAAAA"
	"AAAQAAAACAAA"
    );
    const Scratch scratch;
    const fs::path clip = scratch.root / "clip.mov";

    REQUIRE (movie);
    writeFile (clip, std::string (movie->begin (), movie->end ()));

    const auto info = VW::probe (clip);

    REQUIRE (info.ok);
    CHECK (info.width == 8);
    CHECK (info.height == 32);

    const auto frame = VW::frameAt (clip, 0.0);

    REQUIRE (frame);
    REQUIRE (frame->width == 8);
    REQUIRE (frame->height == 32);

    const auto bright = [&frame] (size_t x, size_t y) {
	const uint8_t* pixel = &frame->rgba[(y * 8 + x) * 4];

	return std::array { pixel[0] > 200, pixel[1] > 200, pixel[2] > 200 };
    };

    CHECK (bright (0, 0) == std::array { false, true, false });
    CHECK (bright (7, 0) == std::array { true, true, true });
    CHECK (bright (0, 31) == std::array { true, false, false });
    CHECK (bright (7, 31) == std::array { false, false, true });
}

TEST_CASE ("a frame of an HD video has the colours it plays with", "[editor]") {
    const Scratch scratch;
    const fs::path clip = scratch.root / "clip.y4m";
    constexpr size_t pixels = 1280 * 16;

    // 224 48 32 in BT.709
    writeFile (
	clip,
	"YUV4MPEG2 W1280 H16 F1:1 Ip A1:1 C420\nFRAME\n" + std::string (pixels, '\x58')
	    + std::string (pixels / 4, '\x67') + std::string (pixels / 4, '\xCE')
    );

    const auto frame = VW::frameAt (clip, 0.0);

    REQUIRE (frame);
    REQUIRE (frame->rgba.size () > 3);
    CHECK (std::abs (frame->rgba[0] - 224) < 8);
    CHECK (std::abs (frame->rgba[1] - 48) < 8);
    CHECK (std::abs (frame->rgba[2] - 32) < 8);
}

TEST_CASE (
    "a video project is exported as a wallpaper folder and a library video can be opened as a working copy, all with "
    "copies of the video",
    "[editor]"
) {
    const Scratch scratch;

    writeFile (scratch.root / "v.mp4", std::string (1500000, 'x'));

    VW::Settings settings;

    settings.title = "Exported";
    settings.preview = "preview.jpg";

    const auto folder = VW::createProject (scratch.root / "workspace", scratch.root / "v.mp4", settings);

    writeFile (folder / "preview.jpg", "jpeg");

    VW::exportFolder (folder, scratch.root / "library" / "42");
    CHECK (readFile (scratch.root / "library/42/v.mp4").size () == 1500000);
    CHECK (readFile (scratch.root / "library/42/preview.jpg") == "jpeg");
    CHECK (VW::readSettings (scratch.root / "library/42")->title == "Exported");
    CHECK_FALSE (fs::equivalent (folder / "v.mp4", scratch.root / "library/42/v.mp4"));
    CHECK_THROWS_WITH (
	VW::exportFolder (folder, scratch.root / "library" / "42"),
	Catch::Matchers::ContainsSubstring ("exists already")
    );

    const auto item = WallpaperSource::describe (scratch.root / "library/42");

    CHECK (item.type == "video");
    CHECK (item.editable);

    const auto copy = WallpaperSource::createWorkingCopy (item, scratch.root / "copies");

    CHECK (readFile (copy / "v.mp4").size () == 1500000);
    CHECK_FALSE (fs::equivalent (copy / "v.mp4", scratch.root / "library/42/v.mp4"));

    auto changed = *VW::readSettings (copy);

    changed.title = "Changed";
    VW::writeSettings (copy, changed);
    CHECK (VW::readSettings (scratch.root / "library/42")->title == "Exported");
    CHECK (VW::readSettings (copy)->title == "Changed");

    fs::remove (scratch.root / "library/42/v.mp4");
    CHECK_FALSE (WallpaperSource::describe (scratch.root / "library/42").editable);
}

TEST_CASE ("a video in a folder of its project is exported there", "[editor]") {
    const Scratch scratch;
    const auto folder = scratch.root / "project";

    writeFile (folder / "media/v.mp4", "video");
    writeFile (folder / "media/small.jpg", "jpeg");
    writeFile (
	folder / "project.json",
	R"({"type": "video", "title": "T", "file": "media/v.mp4", "preview": "media/small.jpg"})"
    );

    VW::exportFolder (folder, scratch.root / "out");
    CHECK (readFile (scratch.root / "out/media/v.mp4") == "video");
    CHECK (readFile (scratch.root / "out/media/small.jpg") == "jpeg");
}

TEST_CASE ("a video is exported with the pictures its properties show", "[editor]") {
    const Scratch scratch;
    const auto folder = scratch.root / "workspace" / "clip";
    const std::string longest = std::string (251, 'n') + ".png";

    writeFile (folder / "v.mp4", "video");
    writeFile (folder / "assets/logo.png", "logo");
    writeFile (folder / "assets" / longest, "long");
    writeFile (folder / "secret.png", "stays");

    json project = { { "type", "video" }, { "title", "T" }, { "file", "v.mp4" } };

    for (const std::string& picture : { std::string ("assets/logo.png"), "assets/" + longest,
					std::string ("assets/missing.png"), std::string ("secret.png") }) {
	project["general"]["properties"]["p" + std::to_string (project["general"]["properties"].size ())]
	    = { { "type", "image" }, { "image", picture } };
    }

    writeFile (folder / "project.json", project.dump ());
    VW::exportFolder (folder, scratch.root / "out");
    CHECK (readFile (scratch.root / "out/assets/logo.png") == "logo");
    CHECK (readFile (scratch.root / "out/assets" / longest) == "long");
    CHECK_FALSE (fs::exists (scratch.root / "out/assets/missing.png"));
    CHECK_FALSE (fs::exists (scratch.root / "out/secret.png"));
}

TEST_CASE ("the ratings of a video project are only written when they were chosen", "[editor]") {
    namespace Video = WallpaperEngine::Editor::VideoWallpaper;

    const auto folder = std::filesystem::temp_directory_path () / ("lwe-video-ratings-" + std::to_string (getpid ()));
    Video::Settings settings;

    settings.file = "clip.mp4";
    settings.violence = "included";
    settings.sexualContent = "mild";
    std::filesystem::create_directories (folder);
    Video::writeSettings (folder, settings);

    auto read = Video::readSettings (folder);

    REQUIRE (read);
    CHECK (read->violence == "included");
    CHECK (read->sexualContent == "mild");

    read->violence.clear ();
    Video::writeSettings (folder, *read);
    read = Video::readSettings (folder);
    REQUIRE (read);
    CHECK (read->violence.empty ());
    CHECK (read->sexualContent == "mild");
    CHECK_FALSE (Video::projectJson (Video::Settings {}).contains ("ratingsex"));

    std::filesystem::remove_all (folder);
}
