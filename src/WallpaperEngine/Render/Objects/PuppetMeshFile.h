#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

namespace WallpaperEngine::Render::Objects {
class PuppetFileReader {
public:
    PuppetFileReader (const std::vector<char>& data, size_t offset) : m_data (data), m_offset (offset) { }

    template <typename T> T next () {
	if (this->m_offset + sizeof (T) > this->m_data.size ()) {
	    throw std::runtime_error ("truncated puppet file");
	}

	T value;
	std::memcpy (&value, this->m_data.data () + this->m_offset, sizeof (T));
	this->m_offset += sizeof (T);
	return value;
    }

    void string () {
	while (this->next<char> () != '\0') { }
    }

    std::string text () {
	std::string result;

	for (char c = this->next<char> (); c != '\0'; c = this->next<char> ()) {
	    result.push_back (c);
	}

	return result;
    }

    std::pair<size_t, uint32_t> blob () {
	const auto bytes = this->next<uint32_t> ();
	const size_t start = this->m_offset;

	if (start + bytes > this->m_data.size ()) {
	    throw std::runtime_error ("truncated puppet file");
	}

	this->m_offset += bytes;
	return { start, bytes };
    }

    void skip (size_t bytes) { this->m_offset += bytes; }

    [[nodiscard]] size_t offset () const { return this->m_offset; }

private:
    const std::vector<char>& m_data;
    size_t m_offset;
};

struct PuppetMeshBlock {
    size_t headerOffset = 0;
    uint32_t vertexBytes = 0;
    uint32_t indexBytes = 0;
};

struct PuppetVertexLayout {
    PuppetMeshBlock block;
    size_t vertexStride = 0;
    size_t uvOffset = 0;
};

/** First mesh of a puppet.mdl, read like WE where the header holds up */
struct PuppetMeshFile {
    int version = 0;
    std::string tag;
    size_t skeleton = 0;
    size_t sections = 0;
    uint32_t meshCount = 0;
    PuppetVertexLayout layout;
    bool declaredLayout = false;
    size_t indexEnd = 0;
    /** flags: 4 bone alpha, 8 draw order, 0x1000 morph alpha; 0 when the header doesn't match the mesh */
    uint32_t flags = 0;
    uint32_t format = 0;
    std::vector<float> positions;
    std::vector<float> texcoords;
    std::vector<uint16_t> indices;
    std::vector<glm::uvec4> blendIndices;
    std::vector<glm::vec4> blendWeights;
    std::vector<float> auxPositions;
    std::vector<float> normals;
    std::vector<float> tangents;
    /** WE 2.9 a_PuppetShadowData (format 0x4000000): bone whose shadow height the vertex takes, its own height */
    std::vector<float> shadowData;
    /** position.w with format 0x10000, none where w <= 0 */
    std::vector<std::optional<uint32_t>> morphIndices;
    std::vector<std::string> warnings;
};

/** One MDLV mesh as WE reads it */
struct MdlvMeshRecord {
    std::vector<std::string> materials;
    uint32_t flags = 0;
    std::optional<std::pair<glm::vec3, glm::vec3>> bounds;
    uint32_t format = 0;
    std::pair<size_t, uint32_t> vertices;
    std::pair<size_t, uint32_t> indices;
};

struct MdlvMeshes {
    int version = 0;
    std::vector<MdlvMeshRecord> meshes;
    /** v26 appearance group: the default option (0xFFFF none) and each option's mesh indices */
    struct AppearanceGroup {
	uint16_t choice = 0xFFFF;
	std::vector<std::vector<uint32_t>> options;
    };
    std::vector<AppearanceGroup> groups;
    /** v26 tail flags: 1 a clip changes parents, 2 separated TRS (WE 2.9 "Transform composition"), 4 billboards,
     *  8 puppet appearances */
    uint32_t modelFlags = 0;
    /** v26 tail flag 4 (WE 2.9 OpenSpace billboards, 140 byte records): the mesh, its bind frame
     *  (g_AltModelMatrix) and the shader's g_RenderVar0 (lighting factor, axial) and g_RenderVar1 (up axis) */
    struct Billboard {
	uint32_t mesh = 0;
	glm::mat4 bind { 1.0f };
	glm::vec4 renderVar0 { 0.0f };
	glm::vec4 renderVar1 { 0.0f };
    };
    std::vector<Billboard> billboards;
    /** v26 tail flag 8 (an image puppet's appearances): each set's default option, and per part of the first mesh the
     *  set << 16 | option it belongs to, NO_PART_OWNER for a part that is always drawn */
    static constexpr uint32_t NO_PART_OWNER = 0xFFFFFFFF;
    std::vector<uint16_t> partChoices;
    std::vector<uint32_t> partOwners;
    /** v26 appearance groups: per mesh whether it is drawn by default, empty when the model has no groups */
    std::vector<bool> shown;
    size_t end = 0;
};

MdlvMeshes readMdlvMeshes (const std::vector<char>& data);

/** the number in the file's "MDLVnnnn", 0 without one */
int mdlVersion (const std::vector<char>& data);

/** per mesh whether it is drawn with these appearance choices: a mesh of any option is hidden unless it is in a
 *  group's chosen one (0xFFFF none), every other mesh is drawn */
std::vector<bool> appearanceShown (
    const std::vector<MdlvMeshes::AppearanceGroup>& groups, const std::vector<uint16_t>& choices, size_t meshCount
);

/** the bones one of the vertices follows with more than half of its weight, offsets from the start of a vertex */
std::vector<uint32_t> leadingBones (
    const std::vector<char>& vertices, size_t stride, size_t indicesOffset, size_t weightsOffset, size_t boneCount
);

/** Sections are "TAGnnnn\0" + absolute offset of the next, until an empty tag or EOF */
std::optional<size_t> findMdlSection (const std::vector<char>& data, size_t first, std::string_view tag);

std::optional<PuppetMeshFile> readPuppetMeshFile (const std::vector<char>& data);

size_t findPuppetSkeleton (const std::vector<char>& data);
}
