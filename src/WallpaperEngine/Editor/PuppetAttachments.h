#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <glm/mat4x4.hpp>

namespace WallpaperEngine::Editor {
std::vector<std::string> attachmentNames (const std::vector<uint8_t>& mdl);
std::vector<std::pair<int, std::string>> clipNames (const std::vector<uint8_t>& mdl);
std::optional<glm::mat4> attachmentPlace (const std::vector<uint8_t>& mdl, const std::string& name);

// the collision capsules of a puppet's bones (what Show Collision Capsules draws, what `collisionmodel` particles and
// hit tests use): each a box with the half sizes of the bone's capsule extents in the capsule's frame, here its four
// corners in the puppet's model space at the bind pose, in order
struct BoneCapsule {
    std::string bone;
    std::array<std::array<float, 2>, 4> corners {};
};

std::vector<BoneCapsule> boneCapsules (const std::vector<uint8_t>& mdl);

// the mesh and the skeleton of a puppet at the bind pose, in the puppet's model space (what Show Debug > Puppet Mesh
// and Bones draws): the first mesh's vertices and the edges of its triangles (every edge once), and the bones with the
// place of their joint and their parent
struct PuppetOutline {
    struct Bone {
	std::string name;
	int parent = -1;
	std::array<float, 2> position {};
    };

    std::vector<std::array<float, 2>> vertices;
    std::vector<std::array<uint32_t, 2>> edges;
    std::vector<Bone> bones;
};

PuppetOutline puppetOutline (const std::vector<uint8_t>& mdl);
}
