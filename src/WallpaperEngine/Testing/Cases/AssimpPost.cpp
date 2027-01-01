#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <memory>
#include <string>

#include "WallpaperEngine/Editor/AssimpScene.h"

using namespace WallpaperEngine::Editor::Assimp;

namespace {
Mesh triangle () {
    Mesh mesh;

    mesh.name = "tri";
    mesh.primitiveTypes = TrianglePrimitive;
    mesh.positions = { { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f } };
    mesh.normals.assign (3, { 0.0f, 0.0f, 1.0f });
    mesh.uv[0] = { { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f } };
    mesh.faces = { { 0, 1, 2 } };

    return mesh;
}

Node* addNode (Node& parent, const std::string& name, const FMatrix& transform, std::vector<unsigned> meshes = {}) {
    auto node = std::make_unique<Node> ();

    node->name = name;
    node->transform = transform;
    node->parent = &parent;
    node->meshes = std::move (meshes);
    parent.children.push_back (std::move (node));

    return parent.children.back ().get ();
}

Scene twoTriangles (const FMatrix& second) {
    Scene scene;

    scene.root = std::make_unique<Node> ();
    scene.root->name = "root";
    scene.meshes = { triangle (), triangle () };
    addNode (*scene.root, "left", fIdentity (), { 0 });
    addNode (*scene.root, "right", second, { 1 });

    return scene;
}

float facing (const Mesh& mesh, const std::vector<uint32_t>& face) {
    const Vec3 &a = mesh.positions[face[0]], &b = mesh.positions[face[1]], &c = mesh.positions[face[2]];

    return (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]);
}
}

TEST_CASE ("An animation channel gets its missing tracks from the node", "[editor]") {
    Scene scene;

    scene.root = std::make_unique<Node> ();
    scene.root->name = "root";
    scene.meshes = { triangle () };
    scene.meshes[0].material = 3;
    addNode (*scene.root, "arm", fMultiply (fTranslation ({ 1.0f, 2.0f, 3.0f }), fScaling ({ 2.0f, 2.0f, 2.0f })));

    NodeAnimation arm { "arm", {}, { { 1.0, {} }, { 4.0, {} } }, {} };
    NodeAnimation lost { "nobody", { { 6.0, { 1.0f, 0.0f, 0.0f } } }, {}, {} };

    scene.animations = { { "open", -1.0, 30.0, { arm, lost }, {} }, { "late", 9.0, 30.0, {}, {} } };
    preprocessScene (scene);

    const auto& channels = scene.animations[0].channels;

    CHECK (channels[0].rotations.size () == 2);
    REQUIRE (channels[0].positions.size () == 1);
    CHECK (channels[0].positions[0].time == 0.0);
    CHECK (channels[0].positions[0].value == Vec3 { 1.0f, 2.0f, 3.0f });
    REQUIRE (channels[0].scalings.size () == 1);
    CHECK (channels[0].scalings[0].value == Vec3 { 2.0f, 2.0f, 2.0f });
    CHECK (channels[1].rotations.empty ());
    CHECK (scene.animations[0].duration == 6.0);
    CHECK (scene.animations[1].duration == 9.0);

    REQUIRE (scene.materials.size () == 1);
    CHECK (scene.materials[0].name == "DefaultMaterial");
    CHECK (scene.meshes[0].material == 0);
}

TEST_CASE ("Leaves without a bone or a track are merged into one node and mesh", "[editor]") {
    // the second one is mirrored, so its corners have to be turned around to keep facing +z
    Scene scene = twoTriangles (fMultiply (fTranslation ({ 5.0f, 0.0f, 0.0f }), fScaling ({ -1.0f, 1.0f, 1.0f })));

    postProcess (scene);

    CHECK (scene.root->name == "$MergedNode_0");
    CHECK (scene.root->children.empty ());
    REQUIRE (scene.meshes.size () == 1);

    const Mesh& mesh = scene.meshes[0];

    REQUIRE (mesh.faces.size () == 2);
    CHECK (facing (mesh, mesh.faces[0]) == 1.0f);
    CHECK (facing (mesh, mesh.faces[1]) == 1.0f);

    for (const Vec3& corner : { Vec3 { 1.0f, 0.0f, 0.0f }, Vec3 { 4.0f, 0.0f, 0.0f }, Vec3 { 5.0f, 1.0f, 0.0f } }) {
	CHECK (std::ranges::find (mesh.positions, corner) != mesh.positions.end ());
    }

    for (const Vec3& normal : mesh.normals) {
	CHECK (normal == Vec3 { 0.0f, 0.0f, 1.0f });
    }
}

TEST_CASE ("A node an animation, a bone or a camera names is not merged", "[editor]") {
    Scene scene = twoTriangles (fTranslation ({ 5.0f, 0.0f, 0.0f }));

    SECTION ("animation") {
	scene.animations = { { "move", 1.0, 30.0, { { "right", { { 0.0, { 5.0f, 0.0f, 0.0f } } }, {}, {} } }, {} } };
    }

    SECTION ("bone") {
	scene.meshes[1].bones = { { "right", fIdentity (), { { 0, 1.0f }, { 1, 1.0f }, { 2, 1.0f } } } };
    }

    SECTION ("camera") { scene.lightAndCameraNames = { "right" }; }

    postProcess (scene);

    const Node* right = findNode (scene.root.get (), "right");

    REQUIRE (right != nullptr);
    CHECK (right->transform[3] == 5.0f);
    CHECK (scene.root->name == "root");
    CHECK (scene.meshes.size () == 2);
}

TEST_CASE ("A mesh whose vertices are all at one place is left out", "[editor]") {
    Scene scene = twoTriangles (fTranslation ({ 5.0f, 0.0f, 0.0f }));

    scene.meshes[0].positions.assign (3, { 1.0f, 2.0f, 3.0f });

    SECTION ("one of two") {
	postProcess (scene);
	REQUIRE (scene.meshes.size () == 1);
	CHECK (scene.root->meshes == std::vector<unsigned> { 0 });
	CHECK (facing (scene.meshes[0], scene.meshes[0].faces.at (0)) == 1.0f);
    }

    SECTION ("both") {
	scene.meshes[1].positions.assign (3, { 0.0f, 0.0f, 0.0f });
	CHECK_THROWS (postProcess (scene));
    }
}

TEST_CASE ("Tangents that are all alike are calculated again", "[editor]") {
    const auto tangentOf = [] (const Vec3& last, const Vec3& lastBitangent) {
	Scene scene;

	scene.root = std::make_unique<Node> ();
	scene.root->name = "root";
	scene.meshes = { triangle () };
	addNode (*scene.root, "wall", fIdentity (), { 0 });
	scene.meshes[0].tangents = { { 0.0f, 1.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, last };
	scene.meshes[0].bitangents = { { 1.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 0.0f }, lastBitangent };
	postProcess (scene);

	return scene.meshes.at (0).tangents.at (0);
    };
    const Vec3 up { 0.0f, 1.0f, 0.0f }, right { 1.0f, 0.0f, 0.0f };

    CHECK (tangentOf (up, right) == right);
    CHECK (tangentOf ({ 0.0f, 1.0f, 0.5f }, right) == right);
    CHECK (tangentOf ({ 0.0f, 1.0f, 0.5f }, { 1.0f, 0.5f, 0.0f }) == up);
}

TEST_CASE ("The scene dump lists geometry, bones, blend shapes, nodes and tracks", "[editor]") {
    Scene scene;

    scene.root = std::make_unique<Node> ();
    scene.root->name = "root";
    scene.root->meshes = { 0 };
    addNode (*scene.root, "arm", fTranslation ({ 1.0f, 2.0f, 0.5f }));

    Mesh mesh = triangle ();

    mesh.positions.resize (1);
    mesh.normals.clear ();
    mesh.uv[0].clear ();
    mesh.faces = { { 0, 0, 0 } };
    mesh.bones = { { "arm", fIdentity (), { { 0, 0.25f } } } };
    mesh.animMeshes
	= { { "smile", { { 0.0f, 0.5f, 0.0f } }, {}, 1.0f }, { "wink", { {} }, { { 0.0f, 0.0f, 1.0f } }, 0.5f } };
    scene.meshes = { mesh };

    const NodeAnimation arm { "arm",
			      { { 0.0, { 1.0f, 2.0f, 0.5f } } },
			      { { 1.0, { 1.0f, 0.0f, 0.0f, 0.0f } } },
			      { { 2.0, { 1.0f, 1.0f, 1.0f } } } };

    scene.animations = { { "wave", 2.0, 30.0, { arm }, { { "tri*0", { { 1.0, { 0, 1 }, { 0.5, 1.0 } } } } } } };

    const std::string head = "meshes 1\nmesh 0 vertices 1 faces 1 bones 1 material 0\n";
    const std::string geometry = "v 0 0 0 - - - - - - - - - - - - - - -\nf 0 0 0\n";
    const std::string rest = R"(bone 0 arm weights 1 offset 1 0 0 0 0 1 0 0 0 0 1 0 0 0 0 1
w 0 0.25
meshname 0 tri
animmesh 0 0 smile vertices 1 weight 1
av 0 0.5 0 - - -
animmesh 0 1 wink vertices 1 weight 0.5
av 0 0 0 0 0 1
node 0 root meshes 0 matrix 1 0 0 0 0 1 0 0 0 0 1 0 0 0 0 1
node 1 arm meshes matrix 1 0 0 1 0 1 0 2 0 0 1 0.5 0 0 0 1
anim wave duration 2 tps 30 channels 1
morph tri*0 keys 1
mk 1 0:0.5 1:1
channel arm pos 1 rot 1 scale 1 pre 0 post 0
p 0 1 2 0.5
r 1 1 0 0 0
s 2 1 1 1
)";

    CHECK (dumpScene (scene, true) == head + geometry + rest);
    CHECK (dumpScene (scene, false) == head + rest);
}
