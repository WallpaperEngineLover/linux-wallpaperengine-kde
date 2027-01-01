#include <catch2/catch_test_macros.hpp>

#include <memory>
#include <string>

#include "WallpaperEngine/Assets/AssetLocator.h"
#include "WallpaperEngine/Data/Model/ObjectIds.h"
#include "WallpaperEngine/Data/Model/Project.h"
#include "WallpaperEngine/Data/Model/Wallpaper.h"
#include "WallpaperEngine/Data/Parsers/WallpaperParser.h"
#include "WallpaperEngine/FileSystem/Container.h"

using namespace WallpaperEngine;

namespace {
Data::Model::WallpaperUniquePtr sceneOf (const std::string& objects) {
    auto container = std::make_unique<FileSystem::Container> ();
    container->getVFS ().add (
	"scene.json",
	R"({ "camera": { "center": "0 0 -1", "eye": "0 0 0", "up": "0 1 0" },
	     "general": { "orthogonalprojection": { "width": 1920, "height": 1080 } },
	     "objects": )"
	    + objects + " }"
    );

    Data::Model::Project project {};
    project.type = Data::Model::Project::Type_Scene;
    project.assetLocator = std::make_unique<Assets::AssetLocator> (std::move (container));

    return Data::Parsers::WallpaperParser::parse (Data::JSON::JSON ("scene.json"), project);
}
}

TEST_CASE ("The id counter skips json ids taken so far, like WE's") {
    Data::Model::ObjectIds ids;

    CHECK (ids.allocate () == 1);
    ids.take (2);
    ids.take (3);
    CHECK (ids.allocate () == 4);
    ids.take (5);
    CHECK (ids.allocate () == 6);
}

TEST_CASE ("Objects without an id take the next one, after the scene, before the post materials") {
    const auto wallpaper
	= sceneOf (R"([ { "name": "a", "origin": "0 0 0" }, { "id": 3, "name": "b", "origin": "0 0 0" },
					{ "id": 0, "name": "c", "origin": "0 0 0" } ])");
    const auto* scene = wallpaper->as<Data::Model::Scene> ();

    REQUIRE (scene->objects.size () == 3);
    CHECK (scene->objects[0]->id == 2);
    CHECK (scene->objects[1]->id == 3);
    CHECK (scene->objects[2]->id == 4);

    // no text: the four post materials (5..8), the first script made layer gets 9
    auto ids = scene->ids;
    CHECK (ids.allocate () == 9);
}
