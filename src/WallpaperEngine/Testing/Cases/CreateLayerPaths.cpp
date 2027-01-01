#include "WallpaperEngine/Render/Wallpapers/CScene.h"

#undef CHECK

#include <catch2/catch_test_macros.hpp>

using WallpaperEngine::Render::Wallpapers::CScene;

namespace {
void expectLayer (const std::string& path, const std::string& key, const std::string& resolved) {
    const auto layerKey = CScene::createLayerKey (path);

    REQUIRE (layerKey.has_value ());
    CHECK (layerKey->first == key);
    CHECK (layerKey->second == resolved);
}
}

TEST_CASE ("createLayer sorts a script path by its first folder like WE 2.8.42") {
    SECTION ("the folder picks the layer type") {
	expectLayer ("models/util/solidlayer.json", "image", "models/util/solidlayer.json");
	expectLayer ("models/thing.mdl", "model", "models/thing.mdl");
	expectLayer ("models/noextension", "model", "models/noextension");
	expectLayer ("particles/example.json", "particle", "particles/example.json");
	expectLayer ("materials/util/black.json", "sprite", "materials/util/black.json");
	expectLayer ("sounds/ding.mp3", "sound", "sounds/ding.mp3");
    }

    SECTION ("backslashes and leading slashes are normalised, the extension's case does not matter") {
	expectLayer ("models\\util\\solidlayer.json", "image", "models/util/solidlayer.json");
	expectLayer ("/models/util/solidlayer.json", "image", "models/util/solidlayer.json");
	expectLayer ("\\/models/util/solidlayer.JSON", "image", "models/util/solidlayer.JSON");
	expectLayer ("models/dir.json/file.mdl", "model", "models/dir.json/file.mdl");
    }

    SECTION ("any other first folder creates nothing, and the folder match is case sensitive") {
	CHECK_FALSE (CScene::createLayerKey ("foo/bar.json").has_value ());
	CHECK_FALSE (CScene::createLayerKey ("textures/white.tex").has_value ());
	CHECK_FALSE (CScene::createLayerKey ("MODELS/UTIL/SOLIDLAYER.JSON").has_value ());
	CHECK_FALSE (CScene::createLayerKey ("Models/util/solidlayer.json").has_value ());
	CHECK_FALSE (CScene::createLayerKey ("").has_value ());
	CHECK_FALSE (CScene::createLayerKey ("solidlayer.json").has_value ());
    }
}
