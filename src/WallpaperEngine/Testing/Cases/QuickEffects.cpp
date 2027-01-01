#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <fstream>

#include "TestSupport.h"
#include "WallpaperEngine/Editor/FogGround.h"
#include "WallpaperEngine/Editor/QuickEffects.h"

using nlohmann::json;
using namespace WallpaperEngine::Editor;
namespace fs = std::filesystem;

namespace {
// the parts of the 2.9 assets the builder reads, made up
struct QuickAssets : WallpaperEngine::Testing::TempDir {
    QuickAssets () : TempDir ("lwe-quick-effects") {
	put (
	    "scenes/qfx/scene.json",
	    R"({"general": {"orthogonalprojection": {}}, "objects": [{"image": "models/quickeffects/background.json"}]})"
	);
	put (
	    "scenes/qfx/project.json",
	    R"({"type": "scene", "general": {"properties": {"schemecolor": {"type": "color"}}}})"
	);
	put ("scenes/qfx/models/quickeffects/background.json", "{}");
	put ("scenes/qfx/materials/quickeffects/background.json", "{}");
	put ("scenes/qfx/materials/quickeffects/background.tex-json", R"({"format": "rgba8888", "nomip": true})");
	put ("effects/haze/effect.json", R"({"passes": [{}], "dependencies": ["shaders/haze.frag"]})");
	put ("effects/haze/shaders/haze.frag", "void main () {}");
	put (
	    "quickeffects/shared/materials/quickeffects/background_depth.tex-json", R"({"format": "r8", "nomip": true})"
	);
	put ("quickeffects/shared/materials/quickeffects/weatherdepth.json", "{}");
	put (
	    "presets/dust/preset.json",
	    R"({"variants": [{"objects": [{"name": "Dust", "particle": "particles/dust.json", "scale": "1 1 1", "origin": "0 0 0"}], "dependencies": ["particles/dust.json"]}]})"
	);
	put ("presets/dust/particles/dust.json", "{}");
	put (
	    "quickeffects/rain/preset.json",
	    R"({"variants": [{"objects": [{"name": "Rain", "particle": "particles/quickeffects/rainperspective.json", "scale": "1 1 1", "angles": "0 0 0"}]}]})"
	);
	put (
	    "quickeffects/rain/particles/quickeffects/rainperspectiveimpacts.json",
	    R"({"operator": [{"name": "movement"}, {"name": "collisionmodelstatic", "qfx": "weatherdepth"}], "children": [{"name": "particles/quickeffects/rainimpact.json"}]})"
	);
	put ("quickeffects/quickeffects.json", R"({"effects": [
	    {"id": "rain", "text": "r", "order": 400, "generate": ["backgrounddepth"],
	     "assets": {"rain": ["particles/quickeffects/rainperspectiveimpacts.json"], "shared": ["materials/quickeffects/weatherdepth.json"]},
	     "preset": {"path": "quickeffects/rain", "variant": 0}, "overrides": {"object.solid": true, "parent.parallaxDepth": "0.15 0.15"},
	     "transforms": [{"mode": "scalelongestsidexy", "referencescale": 2, "referencesize": 64, "paths": ["parent.scale"]}],
	     "properties": [{"key": "rainimagecollisions", "bind": "", "definition": {"type": "bool", "value": true}}]},
	    {"id": "haze", "text": "h", "order": 100, "generate": ["backgrounddepth"], "assets": {"shared": ["materials/quickeffects/background_depth.tex-json"]},
	     "baselayer": {"parallaxDepth": "0 0", "effects": [{"file": "effects/haze/effect.json", "passes": [{"textures": [null, "quickeffects/background_depth"]}]}]},
	     "general": {"cameraparallax": true},
	     "properties": [{"key": "hazeend", "bind": "baselayer.effect.passes[0].constantshadervalues.depthend", "definition": {"type": "slider", "value": 0.5}}]},
	    {"id": "dust", "text": "d", "order": 600, "renderorder": 50, "preset": {"path": "presets/dust", "variant": 0},
	     "transforms": [{"mode": "scalelongestside", "referencescale": 3, "referencesize": 32, "paths": ["object.scale"]}],
	     "properties": [{"key": "dustcount", "bind": "object.instanceoverride.count", "definition": {"type": "slider", "value": 1}}]},
	    {"id": "clouds", "order": 700, "generate": ["cloudsky"], "firstbaseeffect": true,
	     "assets": {"clouds": ["materials/quickeffects/skytexture.tex-json", "materials/quickeffects/skymask.tex-json"]},
	     "layer": {"file": "quickeffects/clouds/layer.json"}, "layertexture": "baselayer.effect.passes[0].textures[1]",
	     "baselayer": {"effects": [{"file": "effects/haze/effect.json", "passes": [{"textures": [null, null]}]}]},
	     "bounds": {"offset": "baselayer.effect.passes[0].constantshadervalues.blendoffset", "origin": "object.origin", "size": "object.size"}},
	    {"id": "fog", "order": 800, "generate": ["backgrounddepth", "fogrelief"],
	     "assets": {"fog": ["materials/quickeffects/ground.json", "materials/quickeffects/fog_relief.tex-json"]},
	     "groundmesh": {"source": "quickeffects/fog/simulation.json", "material": "materials/quickeffects/ground.json"},
	     "layer": {"file": "quickeffects/fog/layer.json"}},
	    {"id": "secret", "order": 2, "hidden": true}]})");
	put ("quickeffects/clouds/layer.json", R"({"name": "Sky", "visible": false})");
	put ("quickeffects/clouds/materials/quickeffects/skytexture.tex-json", "{}");
	put ("quickeffects/clouds/materials/quickeffects/skymask.tex-json", "{}");
	put ("quickeffects/fog/layer.json", R"({"name": "Fog"})");
	put ("quickeffects/fog/simulation.json", R"({"name": "Simulation"})");
	put ("quickeffects/fog/materials/quickeffects/ground.json", R"({"passes": [{"textures": [null, "d"]}]})");
	put ("quickeffects/fog/materials/quickeffects/fog_relief.tex-json", R"({"format": "rg88"})");
    }

    void put (const std::string& path, const std::string& text) const {
	fs::create_directories ((root / path).parent_path ());
	std::ofstream (root / path, std::ios::binary) << text;
    }
};

TextureImage filled (int width, int height, uint8_t grey) {
    TextureImage image;

    image.width = width;
    image.height = height;
    image.rgba.assign (static_cast<size_t> (width) * static_cast<size_t> (height) * 4, grey);

    return image;
}
}

TEST_CASE ("quick effects make a scene of a picture", "[editor]") {
    const QuickAssets assets;
    const auto known = QuickEffects::catalogue (assets.root);

    REQUIRE (known.size () == 5);
    CHECK (known[0].id == "haze");
    CHECK (known[0].needsDepth);
    CHECK_FALSE (known[1].needsDepth);
    CHECK (known[1].usesDepth);

    const TextureImage picture = filled (32, 16, 51);
    const auto made = QuickEffects::build (
	assets.root, "Lake", picture, { "rain", "haze", "dust" }, { filled (32, 16, 90), {}, {} }
    );
    const json& objects = made.scene["objects"];

    // drawn in their order: the picture, dust (50), the ground of the rain, its transform and the rain
    // the pictures stay next to their textures
    CHECK (made.files.contains ("materials/quickeffects/background.png"));

    REQUIRE (objects.size () == 5);
    CHECK (objects[0]["name"] == "Lake");
    CHECK (objects[0]["parallaxDepth"] == "0 0");
    CHECK (
	objects[0]["effects"][0]["passes"][0]["constantshadervalues"]["depthend"]
	== json { { "user", "hazeend" }, { "value", 0.5 } }
    );
    CHECK (objects[1]["name"] == "Dust");
    CHECK (objects[1]["scale"] == "3.00000 3.00000 3.00000");
    CHECK (objects[1]["instanceoverride"]["count"]["user"] == "dustcount");
    CHECK (
	objects[2]["visible"]["script"].get<std::string> ().find ("rainperspectiveimpacts.json") != std::string::npos
    );
    CHECK (objects[3]["scale"] == "1.00000 1.00000 1.00000");
    CHECK (objects[3]["parallaxDepth"] == "0.15 0.15");
    CHECK (objects[4]["parent"] == objects[3]["id"]);
    CHECK (objects[4]["solid"] == true);
    CHECK_FALSE (objects[4].contains ("scale"));
    CHECK (made.scene["general"]["cameraparallax"] == true);
    CHECK (made.scene["general"]["orthogonalprojection"]["width"] == 32);
    CHECK (made.project["general"]["properties"]["schemecolor"]["value"] == "0.00000 0.00000 0.00000");
    CHECK (made.project["general"]["properties"].contains ("rainimagecollisions"));

    for (const char* file :
	 { "materials/quickeffects/background.tex", "materials/quickeffects/background_depth.tex", "shaders/haze.frag",
	   "particles/dust.json", "materials/quickeffects/weatherdepth.json" }) {
	CAPTURE (file);
	CHECK (made.files.contains (file));
    }

    const auto& falling = made.files.at ("particles/quickeffects/rainperspective.json");
    const json system = json::parse (falling.begin (), falling.end ());

    CHECK (system["operator"].size () == 2);
    CHECK (system["children"].empty ());
}

TextureImage floorDepth (int width, int height) {
    TextureImage depth = filled (width, height, 10);

    for (int y = height / 2; y < height; y++) {
	for (int x = 0; x < width; x++) {
	    const auto at = (static_cast<size_t> (y) * width + x) * 4;

	    std::fill_n (
		depth.rgba.begin () + static_cast<std::ptrdiff_t> (at), 3, 10 + 230 * (y - height / 2) / (height / 2)
	    );
	}
    }

    return depth;
}

TEST_CASE ("quick effects with a layer of their own", "[editor]") {
    const QuickAssets assets;
    const TextureImage picture = filled (320, 180, 51);
    const PictureMaps::Sky sky { filled (320, 180, 255), filled (100, 40, 99), { 20, 10, 100, 40 } };
    const auto clouds = QuickEffects::build (assets.root, "x", picture, { "haze", "clouds" }, { picture, {}, sky });
    const json& objects = clouds.scene["objects"];

    REQUIRE (objects.size () == 2);
    CHECK (objects[0]["dependencies"] == json::array ({ objects[1]["id"] }));
    CHECK (objects[0]["effects"][0]["qfx"] == "clouds");

    const json& pass = objects[0]["effects"][0]["passes"][0];

    CHECK (pass["textures"][1] == "_rt_imageLayerComposite_" + std::to_string (objects[1]["id"].get<int> ()) + "_a");
    CHECK (pass["constantshadervalues"]["blendoffset"] == "20.00000 10.00000");
    CHECK (objects[1]["origin"] == "70.00000 150.00000 0.00000");
    CHECK (objects[1]["size"] == "100.00000 40.00000");
    CHECK (clouds.files.contains ("materials/quickeffects/skymask.tex"));

    const auto fog = QuickEffects::build (assets.root, "x", picture, { "fog" }, { floorDepth (320, 180), {}, {} });
    const json& layers = fog.scene["objects"];

    REQUIRE (layers.size () == 3);
    CHECK (layers[1]["name"] == "Simulation");
    CHECK (layers[2]["dependencies"] == json::array ({ layers[1]["id"] }));
    CHECK (layers[2]["visible"]["script"].get<std::string> ().find ("createFogController") != std::string::npos);
    CHECK (fog.scene["general"]["precache"] == json::array ({ "materials/quickeffects/ground.json" }));

    const auto& material = fog.files.at ("materials/quickeffects/ground.json");

    CHECK (
	json::parse (material.begin (), material.end ())["passes"][0]["textures"][0]
	== "_rt_imageLayerComposite_" + std::to_string (layers[1]["id"].get<int> ()) + "_a"
    );
    CHECK_THROWS (QuickEffects::build (assets.root, "x", picture, { "fog" }, { filled (320, 180, 0), {}, {} }));
}

TEST_CASE ("maps that are given are not made again", "[editor]") {
    const QuickAssets assets;
    const TextureImage picture = filled (32, 16, 51);

    CHECK_FALSE (PictureMaps::available (assets.root));
    CHECK (QuickEffects::makeMaps (assets.root, picture, { "haze" }, { picture, {}, {} }).depth->width == 32);
    CHECK_FALSE (QuickEffects::makeMaps (assets.root, picture, { "dust" }).depth);
    CHECK_THROWS (QuickEffects::makeMaps (assets.root, picture, { "haze" }));
}

TEST_CASE ("the fog lies on what looks up", "[editor]") {
    const auto ground = FogGround::mesh (floorDepth (320, 180), 320, 180, 50.0);

    REQUIRE_FALSE (ground.triangles.empty ());
    CHECK (ground.triangles.size () <= 0x2000);
    CHECK (ground.samples.size () == ground.edgeDistances.size ());

    float nearest = 0.0f, horizon = 1.0f;

    for (size_t i = 0; i < ground.edgeDistances.size (); i++) {
	const double y = ground.samples[i][1];

	CHECK (y > 65535 * 45 / 100);
	nearest = y == 65535 ? std::max (nearest, ground.edgeDistances[i]) : nearest;
	horizon = std::min (horizon, ground.edgeDistances[i]);
    }

    CHECK (horizon == 0.0f);
    CHECK (nearest > 50.0f);
    CHECK (FogGround::mesh (filled (320, 180, 128), 320, 180, 50.0).triangles.empty ());

    const auto relief = FogGround::relief (filled (320, 180, 128), ground);

    CHECK (relief.width == 320);
    CHECK (relief.rgba[0] == 128);
    CHECK (relief.rgba[1] == 128);

    auto spotted = filled (320, 180, 60);

    for (int y = 120; y < 150; y++) {
	for (int x = 140; x < 180; x++) {
	    std::fill_n (&spotted.rgba[(static_cast<size_t> (y) * 320 + x) * 4], 3, uint8_t { 200 });
	}
    }

    const auto spot = FogGround::relief (spotted, ground);
    const auto at = [&spot] (int x, int y, size_t channel) {
	return static_cast<int> (spot.rgba[(static_cast<size_t> (y) * 320 + x) * 4 + channel]);
    };

    CHECK (at (160, 135, 0) > 160);
    CHECK (at (136, 135, 0) < 110);
    CHECK (at (160, 135, 1) > 160);
    CHECK (at (160, 10, 1) == 128);
    CHECK (at (160, 135, 2) == 0);
}

TEST_CASE ("quick effects without their maps", "[editor]") {
    const QuickAssets assets;
    const TextureImage picture = filled (32, 16, 51);

    CHECK_THROWS (QuickEffects::build (assets.root, "x", picture, { "haze" }, {}));
    CHECK_THROWS (QuickEffects::build (assets.root, "x", picture, { "clouds" }, {}));
    CHECK_THROWS (QuickEffects::catalogue (assets.root / "effects"));

    const auto falling = QuickEffects::build (assets.root, "x", picture, { "rain" }, {});

    CHECK (falling.scene["objects"].size () == 3);
    CHECK_FALSE (falling.project["general"]["properties"].contains ("rainimagecollisions"));
}

TEST_CASE ("the paths of the quick effects catalogue", "[editor]") {
    json scene = json::parse (R"({"general": {}, "objects": [{"qfx": "base"}, {"qfx": "a", "list": [1, 2]}]})");

    CHECK (*QuickEffects::resolve (scene, "a", "object.list[1]", false) == 2);
    CHECK (QuickEffects::resolve (scene, "a", "object.list[2]", false) == nullptr);
    CHECK (QuickEffects::resolve (scene, "a", "object.missing", false) == nullptr);
    CHECK (QuickEffects::resolve (scene, "a", "parent.scale", true) == nullptr);
    CHECK (QuickEffects::resolve (scene, "a", "object", true) == nullptr);
    REQUIRE (QuickEffects::resolve (scene, "a", "object.deep.value", true) != nullptr);
    CHECK (scene["objects"][1]["deep"].contains ("value"));
}
