#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>

#include "TestSupport.h"
#include "WallpaperEngine/WebBrowser/CEF/WebCompat.h"

using namespace WallpaperEngine::WebBrowser::CEF;

namespace {
std::filesystem::path scratch (const std::string& name) {
    const auto path = std::filesystem::temp_directory_path () / (name + "-" + std::to_string (getpid ()));

    std::filesystem::remove_all (path);
    std::filesystem::create_directories (path);

    return path;
}

using WallpaperEngine::Testing::writeFile;
}

TEST_CASE ("The page fixes of a workshop item come from assets/zcompat/web/<id>.json") {
    const auto root = scratch ("lwe-webcompat");
    const auto assets = root / "assets";
    const auto project = root / "431960" / "780658164";

    writeFile (
	assets / "zcompat/web/780658164.json",
	R"({"actions": [{"file": "js/index.min.js", "replace": "u(t,e){t.texImage2D", "insert": "u(t,e){if(e!=null)t.texImage2D"},
	    {"file": "x.js", "replace": "a"}, {"file": "y.js", "replace": "a", "insert": 3}]})"
    );

    const auto actions = loadCompatActions (assets, project);

    REQUIRE (actions.size () == 1);
    CHECK (actions[0].file == "js/index.min.js");

    CHECK (
	applyCompatAction ("u(t,e){t.texImage2D u(t,e){t.texImage2D", actions[0])
	== "u(t,e){if(e!=null)t.texImage2D u(t,e){if(e!=null)t.texImage2D"
    );
    CHECK (applyCompatAction ("ab", { "f", "a", "aa" }) == "aab");
    CHECK (applyCompatAction ("ab", { "f", "", "x" }) == "ab");

    CHECK (loadCompatActions (assets, root / "other" / "780658164").empty ());
    CHECK (loadCompatActions (assets, root / "431960" / "1").empty ());
    CHECK (loadCompatActions (root / "nowhere", project).empty ());

    std::filesystem::remove_all (root);
}

TEST_CASE ("A page that timed out or found no network is tried again, other errors and other addresses are not") {
    const std::string page = "http://www.example.com";

    CHECK (shouldRetryLoad (-7, page, "http://www.example.com"));
    CHECK (shouldRetryLoad (-105, page, "http://www.example.com/"));
    CHECK (shouldRetryLoad (-106, page, "http://www.example.com/"));
    CHECK_FALSE (shouldRetryLoad (-105, page, "http://www.example.com/x"));
    CHECK_FALSE (shouldRetryLoad (-105, page, "http://www.example.comx"));
    CHECK_FALSE (shouldRetryLoad (-105, page, "http://www.example.org"));
    CHECK_FALSE (shouldRetryLoad (-6, page, "http://www.example.com"));
    CHECK_FALSE (shouldRetryLoad (-105, page, "http://www.exampl"));
}
