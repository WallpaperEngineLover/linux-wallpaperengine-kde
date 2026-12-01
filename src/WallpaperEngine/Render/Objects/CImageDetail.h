#pragma once

#include <array>
#include <optional>
#include <vector>

#include <GL/glew.h>
#include <glm/glm.hpp>

#include "CImage.h"
#include "PuppetMeshFile.h"
#include "WallpaperEngine/Data/Model/Object.h"
#include "WallpaperEngine/Logging/Log.h"

namespace WallpaperEngine::Render::Objects::ImageDetail {
using namespace WallpaperEngine::Data::Model;

inline void uploadStatic (GLuint& buffer, const std::vector<GLfloat>& data) {
    glGenBuffers (1, &buffer);
    glBindBuffer (GL_ARRAY_BUFFER, buffer);
    glBufferData (
	GL_ARRAY_BUFFER, static_cast<GLsizeiptr> (data.size () * sizeof (GLfloat)), data.data (), GL_STATIC_DRAW
    );
}

inline void uploadDynamic (DynamicBuffer& buffer, const std::vector<GLfloat>& data) {
    const auto bytes = static_cast<GLsizeiptr> (data.size () * sizeof (GLfloat));

    const bool fresh = buffer.id == GL_NONE;

    if (fresh) {
	glGenBuffers (1, &buffer.id);
    }

    glBindBuffer (GL_ARRAY_BUFFER, buffer.id);

    if (!fresh && bytes == buffer.capacity) {
	glBufferSubData (GL_ARRAY_BUFFER, 0, bytes, data.data ());
	return;
    }

    glBufferData (GL_ARRAY_BUFFER, bytes, data.data (), GL_DYNAMIC_DRAW);
    buffer.capacity = bytes;
}

inline void bindAttribute (const GLint location, const GLuint buffer, const GLint components) {
    if (location < 0) {
	return;
    }

    glEnableVertexAttribArray (location);
    glBindBuffer (GL_ARRAY_BUFFER, buffer);
    glVertexAttribPointer (location, components, GL_FLOAT, GL_FALSE, 0, nullptr);
}

struct PuppetAttributes {
    GLuint program = GL_NONE;
    GLint position = -1;
    GLint texCoord = -1;
    GLint frameNormal = -1;
    GLint frameTangent = -1;
    GLint blendWeights = -1;
    GLint blendIndices = -1;
    GLint normal = -1;
    GLint tangent = -1;
    GLint bones = -1;
    GLint bonesAlpha = -1;

    void resolve (const GLuint linked) {
	if (program == linked) {
	    return;
	}

	program = linked;
	position = glGetAttribLocation (linked, "a_Position");
	texCoord = glGetAttribLocation (linked, "a_TexCoord");
	frameNormal = glGetAttribLocation (linked, "a_LweNormal");
	frameTangent = glGetAttribLocation (linked, "a_LweTangent");
	blendWeights = glGetAttribLocation (linked, "a_BlendWeights");
	blendIndices = glGetAttribLocation (linked, "a_BlendIndices");
	normal = glGetAttribLocation (linked, "a_Normal");
	tangent = glGetAttribLocation (linked, "a_Tangent4");
	bones = glGetUniformLocation (linked, "g_Bones");
	bonesAlpha = glGetUniformLocation (linked, "g_BonesAlpha");
    }
};

inline std::array<GLfloat, 18> sceneQuad (const glm::vec4& pos) {
    return { pos.x, pos.y, 0.0f, pos.x, pos.w, 0.0f, pos.z, pos.y, 0.0f,
	     pos.z, pos.y, 0.0f, pos.x, pos.w, 0.0f, pos.z, pos.w, 0.0f };
}

inline bool isMagentaNeonTint (const glm::vec3& color) { return color.r > 0.55f && color.g < 0.25f && color.b > 0.45f; }

inline std::optional<glm::vec3>
findMagentaCompositeTint (const Image& image, const std::vector<int>& skippedEffectIds) {
    for (const auto& effect : image.effects) {
	if (std::find (skippedEffectIds.begin (), skippedEffectIds.end (), static_cast<int> (effect->id))
	    != skippedEffectIds.end ()) {
	    continue;
	}
	if (!effect->visible->value->getBool ()) {
	    continue;
	}

	for (const auto& passOverride : effect->passOverrides) {
	    const auto compositeCombo = passOverride->combos.find ("COMPOSITE");
	    if (compositeCombo == passOverride->combos.end () || compositeCombo->second != 2) {
		continue;
	    }

	    const auto compositeColor = passOverride->constants.find ("compositecolor");
	    if (compositeColor == passOverride->constants.end () || compositeColor->second == nullptr
		|| compositeColor->second->value == nullptr) {
		continue;
	    }

	    const auto tint = compositeColor->second->value->getVec3 ();
	    if (isMagentaNeonTint (tint)) {
		return tint;
	    }
	}
    }

    return std::nullopt;
}

// float4x3 per bone
inline void packPuppetBones (const std::vector<glm::mat4>& skin, std::vector<GLfloat>& out) {
    out.assign (skin.size () * 12, 0.0f);

    for (size_t bone = 0; bone < skin.size (); bone++) {
	for (int column = 0; column < 4; column++) {
	    for (int row = 0; row < 3; row++) {
		out[bone * 12 + column * 3 + row] = skin[bone][column][row];
	    }
	}
    }
}

// first mesh with flag 2 (sub_1401FBAE0, puppet +912), BLENDROWCOUNT = the u32 after its flags (sub_140209540)
inline std::optional<PuppetBlendMesh> readPuppetBlendMesh (const std::vector<char>& data) {
    PuppetFileReader reader (data, 0);
    reader.string ();

    const int version = static_cast<int> (std::strtol (data.data () + strlen ("MDLV"), nullptr, 10));

    if (version < 4) {
	return std::nullopt;
    }

    const auto defaultFormat = reader.next<uint32_t> ();
    const auto materials = reader.next<uint32_t> ();
    const auto meshes = reader.next<uint32_t> ();

    for (uint32_t mesh = 0; mesh < meshes; mesh++) {
	PuppetBlendMesh result;

	for (uint32_t material = 0; material < materials; material++) {
	    const std::string name = reader.text ();

	    if (material == 0) {
		result.material = name;
	    }
	}

	const auto flags = reader.next<uint32_t> ();

	if (flags & 2) {
	    result.rows = reader.next<uint32_t> ();
	}

	if (version >= 17) {
	    reader.skip (sizeof (float) * 6);
	}

	result.format = version >= 15 ? reader.next<uint32_t> () : defaultFormat;
	std::tie (result.vertices, result.vertexBytes) = reader.blob ();
	std::tie (result.indices, result.indexBytes) = reader.blob ();

	if (flags & 2) {
	    return result;
	}

	if (version >= 21) {
	    if (reader.next<uint8_t> () != 0) {
		(void)reader.next<uint32_t> ();
		(void)reader.blob ();
	    }

	    if (reader.next<uint8_t> () != 0) {
		(void)reader.blob ();
	    }
	}

	if (version >= 23) {
	    const auto records = reader.next<uint32_t> ();

	    for (uint32_t record = 0; record < records; record++) {
		reader.skip (sizeof (uint64_t));
		reader.string ();
		(void)reader.next<uint32_t> ();
		reader.skip (sizeof (uint32_t) * reader.next<uint32_t> ());
		reader.skip (sizeof (uint32_t) * reader.next<uint32_t> ());
	    }
	}
    }

    return std::nullopt;
}

// MDMP per mesh (sub_140261880): u16 targets, scale, vertex count, then per target u64, name and 16 bit blobs:
// positions, normals (0x400), 3 more (0x800), alpha (0x1000), bone rule (0x2000, u32 u32 f32 f32)
inline std::optional<PuppetMorphTargets>
readPuppetMorphTargets (const std::vector<char>& data, size_t section, uint32_t flags) {
    PuppetFileReader reader (data, section);
    reader.string ();
    (void)reader.next<uint32_t> ();

    const auto targets = reader.next<uint16_t> ();

    if (targets == 0) {
	return std::nullopt;
    }

    PuppetMorphTargets morph;
    morph.scale = reader.next<float> ();
    morph.vertexCount = reader.next<uint32_t> ();

    std::vector<size_t> positions;
    std::vector<size_t> alphas;

    for (uint16_t target = 0; target < targets; target++) {
	(void)reader.next<uint64_t> ();
	morph.names.push_back (reader.text ());

	const auto [position, positionBytes] = reader.blob ();
	morph.vertexCount = std::min (morph.vertexCount, positionBytes / 6);

	if (positionBytes != morph.vertexCount * 6) {
	    throw std::runtime_error ("morph target positions don't match the vertex count");
	}

	positions.push_back (position);

	for (const uint32_t flag : { 0x400u, 0x800u }) {
	    if ((flags & flag) && reader.blob ().second != positionBytes) {
		throw std::runtime_error ("morph target normals don't match the vertex count");
	    }
	}

	if (flags & 0x1000) {
	    const auto [alpha, alphaBytes] = reader.blob ();

	    if (alphaBytes != morph.vertexCount * 2) {
		throw std::runtime_error ("morph target alphas don't match the vertex count");
	    }

	    alphas.push_back (alpha);
	}

	if (flags & 0x2000) {
	    PuppetMorphTargets::BoneRule rule;
	    rule.bone = reader.next<uint32_t> ();
	    rule.axis = (reader.next<uint32_t> () & 2) ? 1.0f : 0.0f;
	    rule.edge0 = reader.next<float> ();
	    rule.edge1 = reader.next<float> ();
	    morph.boneRules.push_back (rule);
	}
    }

    // square of vertexCount * targets + 1 texels, texel 0 is (0, 0, 0, 1)
    const uint32_t texels = morph.vertexCount * targets + 1;
    auto side = static_cast<uint32_t> (std::sqrt (static_cast<float> (texels)));

    if (side * side < texels) {
	side++;
    }

    const auto snorm = [&data] (size_t offset) {
	int16_t value;
	std::memcpy (&value, data.data () + offset, sizeof (value));
	return std::max (static_cast<float> (value) / 32767.0f, -1.0f);
    };

    morph.texels.assign (static_cast<size_t> (side) * side, glm::vec4 (0.0f));
    morph.texels[0] = glm::vec4 (0.0f, 0.0f, 0.0f, 1.0f);
    // without 0x1000 morphed vertices read alpha 0
    morph.alpha = (flags & 0x1000) == 0;
    size_t out = 1;

    for (size_t target = 0; target < alphas.size (); target++) {
	for (uint32_t vertex = 0; vertex < morph.vertexCount; vertex++) {
	    const size_t position = positions[target] + vertex * 6;
	    morph.texels[out] = glm::vec4 (
		snorm (position), snorm (position + 2), snorm (position + 4), snorm (alphas[target] + vertex * 2)
	    );
	    morph.alpha = morph.alpha || morph.texels[out].w != 1.0f;
	    out++;
	}
    }

    return morph;
}
}
