#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <filesystem>
#include <fstream>
#include <unistd.h>

#include "TestSupport.h"
#include "WallpaperEngine/Editor/VideoWallpaper.h"
#include "WallpaperEngine/Editor/WallpaperSource.h"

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
