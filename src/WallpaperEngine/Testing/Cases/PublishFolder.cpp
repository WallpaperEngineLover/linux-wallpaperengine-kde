#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <unistd.h>

#include "TestSupport.h"
#include "WallpaperEngine/Editor/PublishFolder.h"

using namespace WallpaperEngine::Editor;
namespace fs = std::filesystem;

namespace {
struct Scratch : WallpaperEngine::Testing::TempDir {
    Scratch () : TempDir ("lwe-publish-test") { }

    void project (const std::string& name, const std::string& text) const {
	WallpaperEngine::Testing::writeFile (root / name / "project.json", text);
    }

    [[nodiscard]] std::string read (const std::string& name) const {
	return WallpaperEngine::Testing::readFile (root / name / "project.json");
    }
};
}

TEST_CASE ("the publish folder of a project is one fixed place inside the workspace", "[editor]") {
    CHECK (PublishFolder::pathFor ("/w", "My Rain") == fs::path ("/w/.publish/My Rain"));
    CHECK (PublishFolder::pathFor ("/w", "a/b\\c") == fs::path ("/w/.publish/a_b_c"));
    CHECK (PublishFolder::pathFor ("/w", "..") == fs::path ("/w/.publish/wallpaper"));
    CHECK (PublishFolder::pathFor ("/w", "") == fs::path ("/w/.publish/wallpaper"));
    CHECK (PublishFolder::applyPathFor ("/lib", "My Rain") == fs::path ("/lib/My Rain"));
    CHECK (PublishFolder::applyPathFor ("/lib", "a/b\\c") == fs::path ("/lib/a_b_c"));
    CHECK (PublishFolder::applyPathFor ("/lib", "..") == fs::path ("/lib/wallpaper"));
}

TEST_CASE ("an item id in project.json is read from a string or a number and nothing else", "[editor]") {
    const Scratch scratch;

    scratch.project (
	"a", R"({"title": "x", "workshopid": "3768485995", "workshopurl": "steam://url/CommunityFilePage/3768485995"})"
    );
    scratch.project ("b", R"({"workshopid": 123456})");
    scratch.project ("c", R"({"workshopid": "12ab"})");
    scratch.project ("d", R"({"title": "x",})");
    scratch.project ("e", "not json");

    const auto a = PublishFolder::readItemId (scratch.root / "a");

    REQUIRE (a);
    CHECK (a->id == "3768485995");
    CHECK (a->url == "steam://url/CommunityFilePage/3768485995");

    const auto b = PublishFolder::readItemId (scratch.root / "b");

    REQUIRE (b);
    CHECK (b->id == "123456");
    CHECK (b->url == "steam://url/CommunityFilePage/123456");
    CHECK_FALSE (PublishFolder::readItemId (scratch.root / "c"));
    CHECK_FALSE (PublishFolder::readItemId (scratch.root / "d"));
    CHECK_FALSE (PublishFolder::readItemId (scratch.root / "e"));
    CHECK_FALSE (PublishFolder::readItemId (scratch.root / "missing"));
}

TEST_CASE ("an earlier item id is carried into a fresh export and replaces the one that came with it", "[editor]") {
    const Scratch scratch;
    const PublishFolder::ItemId item { "777", "steam://url/CommunityFilePage/777" };

    scratch.project ("fresh", R"({"title": "Rain", "type": "video", "tags": ["Anime"], "version": 1})");
    REQUIRE (PublishFolder::carryItemId (scratch.root / "fresh", item));

    const auto carried = PublishFolder::readItemId (scratch.root / "fresh");

    REQUIRE (carried);
    CHECK (carried->id == "777");
    CHECK (scratch.read ("fresh").find ("\"title\" : \"Rain\"") != std::string::npos);
    CHECK (scratch.read ("fresh").find ("\"Anime\"") != std::string::npos);

    scratch.project (
	"named", R"({"title": "Other", "workshopid": "42", "workshopurl": "steam://url/CommunityFilePage/42"})"
    );
    REQUIRE (PublishFolder::carryItemId (scratch.root / "named", item));
    CHECK (PublishFolder::readItemId (scratch.root / "named")->id == "777");
    CHECK (PublishFolder::readItemId (scratch.root / "named")->url == "steam://url/CommunityFilePage/777");

    CHECK_FALSE (PublishFolder::carryItemId (scratch.root / "missing", item));
    CHECK_FALSE (PublishFolder::carryItemId (scratch.root / "fresh", { "not digits", "" }));
}

TEST_CASE ("dropping the item id leaves the rest of project.json and makes the next upload a new item", "[editor]") {
    const Scratch scratch;

    scratch.project (
	"named",
	R"({"title": "Rain", "tags": ["Anime"], "workshopid": "42", "workshopurl": "steam://url/CommunityFilePage/42"})"
    );
    REQUIRE (PublishFolder::dropItemId (scratch.root / "named"));
    CHECK_FALSE (PublishFolder::readItemId (scratch.root / "named"));
    CHECK (scratch.read ("named").find ("workshopurl") == std::string::npos);
    CHECK (scratch.read ("named").find ("\"title\" : \"Rain\"") != std::string::npos);
    CHECK (scratch.read ("named").find ("\"Anime\"") != std::string::npos);

    scratch.project ("none", R"({"title": "Rain"})");
    CHECK (PublishFolder::dropItemId (scratch.root / "none"));
    CHECK_FALSE (PublishFolder::dropItemId (scratch.root / "missing"));
}
