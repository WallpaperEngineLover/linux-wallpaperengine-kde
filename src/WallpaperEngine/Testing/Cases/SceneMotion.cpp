#include <catch2/catch_test_macros.hpp>

#include "WallpaperEngine/Editor/SceneMotion.h"
#include "WallpaperEngine/Editor/TextureCompiler.h"

using nlohmann::json;
using WallpaperEngine::Editor::sceneMoves;

TEST_CASE ("a still scene is told from one that moves", "[editor]") {
    const auto still = [] (const std::string&) { return false; };
    const auto moves = [&still] (const char* scene, const char* project = "{}") {
	return sceneMoves (json::parse (scene), json::parse (project), still);
    };

    CHECK_FALSE (moves (R"({"objects": [{"image": "a", "alpha": {"user": "x", "value": 1}, "effects": []}]})"));
    CHECK (moves (R"({"objects": [{"particle": "a"}]})"));
    CHECK (moves (R"({"objects": [{"image": "a", "effects": [{}]}]})"));
    CHECK (moves (R"({"objects": [{"image": "a", "alpha": {"script": "x", "value": 1}}]})"));
    CHECK (moves (R"({"objects": [{"image": "a", "alpha": {"animation": {}, "value": 1}}]})"));
    CHECK (moves (R"({"general": {"cameraparallax": true}})"));
    CHECK_FALSE (moves (R"({"general": {"cameraparallax": false}})"));
    CHECK (moves ("{}", R"({"templateoptions": [{"animated": true}]})"));
    CHECK (
	sceneMoves (json::parse (R"({"objects": [{"image": "a"}]})"), json::object (), [] (const std::string& model) {
	    return model == "a";
	})
    );

    WallpaperEngine::Editor::TextureImage picture;

    picture.width = picture.height = 4;
    picture.rgba.assign (64, 255);

    auto tex = WallpaperEngine::Editor::compileTexture (picture);

    CHECK_FALSE (WallpaperEngine::Editor::textureMoves (tex));
    tex[22] |= 4;
    CHECK (WallpaperEngine::Editor::textureMoves (tex));
    CHECK_FALSE (WallpaperEngine::Editor::textureMoves ({}));
}
