#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <unistd.h>

#include "TestSupport.h"
#include "WallpaperEngine/Editor/VideoWallpaper.h"
#include "WallpaperEngine/Editor/WallpaperSource.h"
#include "WallpaperEngine/Editor/WebWallpaper.h"

using namespace WallpaperEngine::Editor;
namespace fs = std::filesystem;
namespace VW = WallpaperEngine::Editor::VideoWallpaper;
using nlohmann::json;

namespace {
using WallpaperEngine::Testing::EnvGuard;
using WallpaperEngine::Testing::readFile;
using WallpaperEngine::Testing::writeFile;

struct Scratch : WallpaperEngine::Testing::TempDir {
    Scratch () : TempDir ("lwe-web-test") { }

    [[nodiscard]] fs::path page () const {
	const fs::path folder = root / "mypage";

	writeFile (folder / "index.html", "<html><script src=\"js/app.js\"></script></html>");
	writeFile (folder / "js/app.js", "console.log(1)");
	writeFile (folder / "img/a.png", "png");
	writeFile (folder / ".git/config", "secret");
	writeFile (folder / ".lwe-origin", "marker");
	writeFile (root / "outside.txt", "outside");
	fs::create_symlink (root / "outside.txt", folder / "link.txt");

	return folder / "index.html";
    }
};
}

TEST_CASE ("a web wallpaper is made from a page's folder without hidden files and links", "[editor]") {
    const Scratch scratch;
    VW::Settings settings;

    settings.title = "My Page";
    settings.tags = { "Abstract" };

    const auto folder = WebWallpaper::createProject (scratch.root / "workspace", scratch.page (), settings);

    CHECK (folder.filename () == "My-Page");
    CHECK (readFile (folder / "index.html").find ("app.js") != std::string::npos);
    CHECK (readFile (folder / "js/app.js") == "console.log(1)");
    CHECK (fs::exists (folder / "img/a.png"));
    CHECK_FALSE (fs::exists (folder / ".git"));
    CHECK_FALSE (fs::exists (folder / ".lwe-origin"));
    CHECK_FALSE (fs::exists (folder / "link.txt"));
    CHECK_FALSE (fs::equivalent (folder / "js/app.js", scratch.root / "mypage/js/app.js"));

    const auto read1 = VW::readSettings (folder);

    REQUIRE (read1);
    CHECK (read1->type == VW::ProjectType::Web);
    CHECK (read1->file == "index.html");
    CHECK (read1->title == "My Page");
    CHECK (read1->tags == std::vector<std::string> { "Abstract" });

    const json project = json::parse (readFile (folder / "project.json"));

    CHECK (project["type"] == "web");
    CHECK (project["file"] == "index.html");

    const auto found = WebWallpaper::scan (folder);

    CHECK (found.count == 4);
}

TEST_CASE ("a web wallpaper is not made from what is not a page or not a page's own folder", "[editor]") {
    const Scratch scratch;

    writeFile (scratch.root / "notes.txt", "x");
    CHECK_THROWS_WITH (
	WebWallpaper::createProject (scratch.root / "ws", scratch.root / "notes.txt", {}),
	Catch::Matchers::ContainsSubstring (".html")
    );
    CHECK_THROWS_WITH (
	WebWallpaper::createProject (scratch.root / "ws", scratch.root / "missing.html", {}),
	Catch::Matchers::ContainsSubstring ("no page")
    );

    writeFile (scratch.root / "home/index.html", "<html></html>");
    const EnvGuard home ("HOME", (scratch.root / "home").string ());
    CHECK_THROWS_WITH (
	WebWallpaper::createProject (scratch.root / "ws", scratch.root / "home/index.html", {}),
	Catch::Matchers::ContainsSubstring ("not its own")
    );
    CHECK_FALSE (fs::exists (scratch.root / "ws"));
}

TEST_CASE ("a page folder that is a web wallpaper already keeps what it says about itself", "[editor]") {
    const Scratch scratch;

    writeFile (scratch.root / "old/index.html", "<html></html>");
    writeFile (
	scratch.root / "old/project.json",
	R"({"title": "Old", "type": "Web", "file": "index.html", "description": "from the Workshop", "contentrating": "Mature", "ratingsex": "full", "ratingviolence": "included", "tags": ["Game"],
	    "general": {"properties": {"speed": {"type": "slider", "value": 3, "min": 0, "max": 10, "text": "Speed"}}}})"
    );

    VW::Settings settings;

    settings.title = "Mine";

    const auto folder = WebWallpaper::createProject (scratch.root / "ws", scratch.root / "old/index.html", settings);
    const auto kept = VW::readSettings (folder);

    REQUIRE (kept);
    CHECK (kept->title == "Mine");
    CHECK (kept->description == "from the Workshop");
    CHECK (kept->contentRating == "Mature");
    CHECK (kept->sexualContent == "full");
    CHECK (kept->violence == "included");
    CHECK (kept->tags == std::vector<std::string> { "Game" });
    CHECK (WebWallpaper::readProperties (folder)["speed"]["max"] == 10);

    settings.title.clear ();

    const auto unnamed = WebWallpaper::createProject (scratch.root / "ws", scratch.root / "old/index.html", settings);

    CHECK (VW::readSettings (unnamed)->title == "Old");
}

TEST_CASE ("saving the settings of a web wallpaper keeps its type spelling and its other keys", "[editor]") {
    const Scratch scratch;

    writeFile (scratch.root / "p/index.html", "<html></html>");
    writeFile (
	scratch.root / "p/project.json",
	R"({"title": "T", "type": "Web", "file": "index.html", "workshopid": "42", "general": {"properties": {}}})"
    );

    auto settings = VW::readSettings (scratch.root / "p");

    REQUIRE (settings);
    CHECK (settings->type == VW::ProjectType::Web);
    settings->description = "changed";
    VW::writeSettings (scratch.root / "p", *settings);

    const json project = json::parse (readFile (scratch.root / "p/project.json"));

    CHECK (project["type"] == "Web");
    CHECK (project["workshopid"] == "42");
    CHECK (project["description"] == "changed");
}

TEST_CASE ("a web wallpaper is exported with all its files and none of the hidden ones", "[editor]") {
    const Scratch scratch;
    VW::Settings settings;

    settings.title = "Exported";

    const auto folder = WebWallpaper::createProject (scratch.root / "workspace", scratch.page (), settings);

    writeFile (folder / ".lwe-origin", "marker");
    WebWallpaper::exportFolder (folder, scratch.root / "out");
    CHECK (fs::exists (scratch.root / "out/index.html"));
    CHECK (fs::exists (scratch.root / "out/js/app.js"));
    CHECK (fs::exists (scratch.root / "out/project.json"));
    CHECK_FALSE (fs::exists (scratch.root / "out/.lwe-origin"));
    CHECK_FALSE (fs::equivalent (folder / "index.html", scratch.root / "out/index.html"));
    CHECK_THROWS_WITH (
	WebWallpaper::exportFolder (folder, scratch.root / "out"), Catch::Matchers::ContainsSubstring ("exists already")
    );

    writeFile (scratch.root / "v/clip.mp4", "x");
    writeFile (scratch.root / "v/project.json", R"({"title": "v", "type": "video", "file": "clip.mp4"})");
    CHECK_THROWS (WebWallpaper::exportFolder (scratch.root / "v", scratch.root / "out2"));
    CHECK_THROWS (VW::exportFolder (folder, scratch.root / "out3"));
}

TEST_CASE ("user properties are written into project.json and checked", "[editor]") {
    const Scratch scratch;
    VW::Settings settings;

    settings.title = "Props";

    const auto folder = WebWallpaper::createProject (scratch.root / "workspace", scratch.page (), settings);

    CHECK (WebWallpaper::readProperties (folder).contains ("schemecolor"));

    const json properties = json::parse (
	R"({"speed": {"type": "slider", "value": 5, "min": 0, "max": 10, "text": "Speed"},
					      "mode": {"type": "combo", "value": "a", "options": [{"label": "A", "value": "a"}]}})"
    );

    CHECK (WebWallpaper::propertiesProblem (properties).empty ());
    CHECK (WebWallpaper::propertiesHints (properties).empty ());
    CHECK (
	WebWallpaper::propertiesHints (
	    json::parse (R"({"a": {"type": "groupend"}, "b": {"type": "image"}, "c": {"type": "divider"}})")
	)
	    .empty ()
    );
    WebWallpaper::writeProperties (folder, properties);
    CHECK (WebWallpaper::readProperties (folder) == properties);
    CHECK (VW::readSettings (folder)->title == "Props");
    CHECK (VW::readSettings (folder)->file == "index.html");

    CHECK_FALSE (WebWallpaper::propertiesProblem (json::array ()).empty ());
    CHECK_FALSE (WebWallpaper::propertiesProblem (json::parse (R"({"": {}})")).empty ());
    CHECK_THROWS (WebWallpaper::writeProperties (folder, json::array ()));

    const auto hints = WebWallpaper::propertiesHints (
	json::parse (
	    R"({"a": "plain string", "b": {"type": "nonsense"}, "c": {"type": "combo", "value": "x"}, "d": {"type": "slider", "value": 1, "min": 5, "max": 1},
	    "e": {"type": "bool"}, "f": {"type": "group", "text": "no value needed"}, "g": {"type": "Color", "value": "1 1 1"}})"
	)
    );

    CHECK (hints.size () == 5);
    WebWallpaper::writeProperties (folder, json::parse (R"({"b": {"type": "nonsense"}})"));
    CHECK (WebWallpaper::readProperties (folder).contains ("b"));
}

TEST_CASE ("a library web wallpaper is editable when its page is there and opens as a full working copy", "[editor]") {
    const Scratch scratch;

    writeFile (scratch.root / "lib/777/index.html", "<html></html>");
    writeFile (scratch.root / "lib/777/js/app.js", "1");
    writeFile (scratch.root / "lib/777/preview.jpg", "jpg");
    writeFile (
	scratch.root / "lib/777/project.json",
	R"({"title": "Lib Web", "type": "Web", "file": "index.html", "preview": "preview.jpg"})"
    );
    writeFile (scratch.root / "lib/778/project.json", R"({"title": "No Page", "type": "web", "file": "index.html"})");

    const auto items = WallpaperSource::listWallpapers (scratch.root / "lib");

    REQUIRE (items.size () == 2);

    const auto& good = items[0].id == "777" ? items[0] : items[1];
    const auto& bad = items[0].id == "777" ? items[1] : items[0];

    CHECK (good.editable);
    CHECK (good.type == "web");
    CHECK_FALSE (bad.editable);
    CHECK (bad.reason == "the web page is missing");

    const auto copy = WallpaperSource::createWorkingCopy (good, scratch.root / "workspace", false);

    CHECK (fs::exists (copy / "index.html"));
    CHECK (fs::exists (copy / "js/app.js"));
    CHECK (VW::readSettings (copy)->type == VW::ProjectType::Web);
}
