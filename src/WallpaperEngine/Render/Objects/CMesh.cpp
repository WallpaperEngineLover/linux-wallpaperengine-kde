#include "CMesh.h"
#include "WallpaperEngine/Debugging/Profiling.h"
#include "WallpaperEngine/Maths.h"
#include "WallpaperEngine/Render/DepthRange.h"
#include "WallpaperEngine/Render/DrawStats.h"

#include <array>
#include <bit>
#include <map>

#include <algorithm>
#include <cstring>
#include <limits>

#include "WallpaperEngine/Data/Model/Object.h"
#include "WallpaperEngine/Data/Parsers/MaterialParser.h"
#include "WallpaperEngine/Logging/Log.h"
#include "WallpaperEngine/Render/Objects/CRenderable.h"
#include "WallpaperEngine/Render/Objects/Effects/CPass.h"
#include "WallpaperEngine/Render/Objects/PuppetMeshFile.h"
#include "WallpaperEngine/Scripting/ScriptEngine.h"

using namespace WallpaperEngine::Render::Objects;
using namespace WallpaperEngine::Data::Parsers;

namespace {
// vertex attributes in the order they're packed, bit in the mesh's format and size in bytes
struct VertexComponent {
    uint32_t bit;
    uint32_t size;
};

// WE 2.9 added a_PuppetShadowData (0x4000000, two floats) after the blend weights and a_Color4u (0x8000000, four
// normalised bytes RGBA, models compiled with "vertexcolors") at the end
constexpr VertexComponent VERTEX_COMPONENTS[] = {
    { 0x1, 12 },       { 0x10000, 16 },  { 0x2000000, 12 }, { 0x2, 12 },      { 0x4, 16 },     { 0x800000, 16 },
    { 0x1000000, 16 }, { 0x4000000, 8 }, { 0x8, 8 },        { 0x10, 12 },     { 0x20, 16 },    { 0x40, 8 },
    { 0x80, 12 },      { 0x100, 16 },    { 0x200, 8 },      { 0x400, 12 },    { 0x800, 16 },   { 0x1000, 8 },
    { 0x2000, 12 },    { 0x4000, 16 },   { 0x20000, 8 },    { 0x40000, 12 },  { 0x80000, 16 }, { 0x100000, 8 },
    { 0x200000, 12 },  { 0x400000, 16 }, { 0x8000, 16 },    { 0x8000000, 4 },
};

constexpr uint32_t FORMAT_POSITION = 0x1;
constexpr uint32_t FORMAT_POSITION4 = 0x10000;
constexpr uint32_t FORMAT_POSITION_C1 = 0x2000000;
constexpr uint32_t FORMAT_COLOR = 0x8000;
constexpr uint32_t FORMAT_NORMAL = 0x2;
constexpr uint32_t FORMAT_TANGENT = 0x4;
constexpr uint32_t FORMAT_TEXCOORD2 = 0x8;
constexpr uint32_t FORMAT_TEXCOORD3 = 0x10;
constexpr uint32_t FORMAT_TEXCOORD4 = 0x20;
constexpr uint32_t FORMAT_BLENDINDICES = 0x800000;
constexpr uint32_t FORMAT_BLENDWEIGHTS = 0x1000000;
constexpr uint32_t FORMAT_PUPPET_SHADOW = 0x4000000;
constexpr uint32_t FORMAT_COLOR4U = 0x8000000;

constexpr uint32_t MESH_FLAG_WIDE_INDICES = 0x1;
}

struct CMesh::MdlMesh {
    std::string material;
    std::vector<std::string> materials;
    /** position in the file, what the morph targets and clips' morph tracks refer to */
    uint32_t index = 0;
    /** MDMP: the deltas' scale (g_MorphWeights[0]) and the targets packed into a texture */
    float morphScale = 0.0f;
    std::shared_ptr<const TextureProvider> morphTexture = nullptr;
    /** script model data can leave the index buffer out, the vertices are then drawn as a list */
    bool indexed = true;
    uint32_t flags = 0;
    uint32_t format = 0;
    uint32_t stride = 0;
    std::vector<char> vertices;
    std::vector<char> indices;
    std::optional<MdlvMeshes::Billboard> billboard;
};

struct WallpaperEngine::Render::Objects::ParsedModel {
    std::vector<CMesh::MdlMesh> meshes;
    glm::vec3 boundsMin = glm::vec3 (0.0f);
    glm::vec3 boundsMax = glm::vec3 (0.0f);
    size_t end = 0;
    uint32_t meshCount = 0;
    std::vector<uint32_t> meshFlags;
    std::vector<MdlvMeshes::AppearanceGroup> groups;
    uint32_t modelFlags = 0;
};

namespace {
using MdlMesh = CMesh::MdlMesh;

class MdlReader {
public:
    explicit MdlReader (const std::vector<char>& data) : m_data (data) { }

    [[nodiscard]] bool has (size_t bytes) const { return this->m_offset + bytes <= this->m_data.size (); }

    uint32_t u32 () {
	uint32_t value = 0;

	if (this->has (sizeof (value))) {
	    std::memcpy (&value, this->m_data.data () + this->m_offset, sizeof (value));
	}

	this->m_offset += sizeof (value);
	return value;
    }

    float f32 () {
	const uint32_t bits = this->u32 ();
	float value;

	std::memcpy (&value, &bits, sizeof (value));
	return value;
    }

    std::string string () {
	std::string value;

	while (this->has (1) && this->m_data[this->m_offset] != '\0') {
	    value += this->m_data[this->m_offset++];
	}

	this->m_offset++;
	return value;
    }

    std::vector<char> bytes (size_t count) {
	if (!this->has (count)) {
	    throw std::runtime_error ("truncated model");
	}

	std::vector<char> value (
	    this->m_data.begin () + static_cast<long> (this->m_offset),
	    this->m_data.begin () + static_cast<long> (this->m_offset) + static_cast<long> (count)
	);
	this->m_offset += count;
	return value;
    }

    void skip (size_t count) { this->m_offset += count; }

    [[nodiscard]] size_t offset () const { return this->m_offset; }

    void seek (size_t offset) { this->m_offset = offset; }

    uint16_t u16 () {
	uint16_t value = 0;

	if (this->has (sizeof (value))) {
	    std::memcpy (&value, this->m_data.data () + this->m_offset, sizeof (value));
	}

	this->m_offset += sizeof (value);
	return value;
    }

private:
    const std::vector<char>& m_data;
    size_t m_offset = 0;
};

// the morph texture WE creates per mesh (format 19 = DXGI R16G16B16A16_SNORM), read by the vertex shader
// at texel centers
class MorphTexture final : public TextureProvider {
public:
    MorphTexture (int side, const std::vector<uint16_t>& halfs) : m_side (side), m_resolution (side, side, side, side) {
	GLint previous = 0;
	glGetIntegerv (GL_TEXTURE_BINDING_2D, &previous);
	glGenTextures (1, &this->m_texture);
	glBindTexture (GL_TEXTURE_2D, this->m_texture);
	glTexImage2D (GL_TEXTURE_2D, 0, GL_RGBA16_SNORM, side, side, 0, GL_RGBA, GL_SHORT, halfs.data ());
	glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	glBindTexture (GL_TEXTURE_2D, previous);
    }

    ~MorphTexture () override { glDeleteTextures (1, &this->m_texture); }

    [[nodiscard]] GLuint getTextureID (uint32_t) const override { return this->m_texture; }
    [[nodiscard]] uint32_t getTextureWidth (uint32_t) const override { return this->m_side; }
    [[nodiscard]] uint32_t getTextureHeight (uint32_t index) const override { return this->getTextureWidth (index); }
    [[nodiscard]] uint32_t getRealWidth () const override { return this->m_side; }
    [[nodiscard]] uint32_t getRealHeight () const override { return this->getRealWidth (); }
    [[nodiscard]] TextureFormat getFormat () const override { return TextureFormat_UNKNOWN; }
    [[nodiscard]] uint32_t getFlags () const override { return TextureFlags_ClampUVs; }
    [[nodiscard]] const std::vector<FrameSharedPtr>& getFrames () const override { return this->m_frames; }
    [[nodiscard]] const glm::vec4* getResolution () const override { return &this->m_resolution; }
    [[nodiscard]] bool isAnimated () const override { return false; }
    [[nodiscard]] bool isReady () const override { return true; }
    void incrementUsageCount () const override { }
    void decrementUsageCount () const override { }
    void update () const override { }

private:
    GLuint m_texture = GL_NONE;
    uint32_t m_side;
    glm::vec4 m_resolution;
    std::vector<FrameSharedPtr> m_frames = {};
};

// real models pack a few hundred thousand texels, 16M is a 4096 x 4096 texture
constexpr size_t MAX_MORPH_TEXELS = 16 * 1024 * 1024;

// bounds = union of the mesh boxes, before v17 boxes are zero; no width gives +-131072
ParsedModel readMdlMeshes (const std::vector<char>& data) {
    auto file = readMdlvMeshes (data);
    ParsedModel model { .boundsMin = glm::vec3 (std::numeric_limits<float>::max ()),
			.boundsMax = glm::vec3 (std::numeric_limits<float>::lowest ()),
			.end = file.end,
			.meshCount = static_cast<uint32_t> (file.meshes.size ()),
			.groups = std::move (file.groups),
			.modelFlags = file.modelFlags };
    auto& [meshes, boundsMin, boundsMax, end, meshCount, meshFlags, groups, modelFlags] = model;

    for (uint32_t index = 0; index < meshCount; index++) {
	const auto& record = file.meshes[index];
	// a mesh of an appearance that isn't selected is not part of the bounds (clips may show it later)
	const bool shown = file.shown.empty () || file.shown[index];

	MdlMesh mesh;
	mesh.index = index;
	mesh.materials = record.materials;
	mesh.material = mesh.materials.empty () ? std::string () : mesh.materials.front ();
	mesh.flags = record.flags;
	mesh.format = record.format;

	for (const auto& billboard : file.billboards) {
	    if (billboard.mesh == index) {
		mesh.billboard = billboard;
	    }
	}

	if (record.bounds.has_value () && shown) {
	    boundsMin = glm::min (boundsMin, record.bounds->first);
	    boundsMax = glm::max (boundsMax, record.bounds->second);
	}

	for (const auto& component : VERTEX_COMPONENTS) {
	    if (mesh.format & component.bit) {
		mesh.stride += component.size;
	    }
	}

	meshFlags.push_back (mesh.flags);
	mesh.vertices.assign (
	    data.begin () + static_cast<long> (record.vertices.first),
	    data.begin () + static_cast<long> (record.vertices.first) + record.vertices.second
	);
	mesh.indices.assign (
	    data.begin () + static_cast<long> (record.indices.first),
	    data.begin () + static_cast<long> (record.indices.first) + record.indices.second
	);

	if (mesh.stride == 0 || mesh.vertices.size () % mesh.stride != 0) {
	    sLog.error (
		"Skipping mesh ", index, " with vertex format ", mesh.format, ", its stride doesn't match its data"
	    );
	    continue;
	}

	meshes.push_back (std::move (mesh));
    }

    if (!(boundsMax.x > boundsMin.x)) {
	boundsMin = glm::vec3 (-131072.0f);
	boundsMax = glm::vec3 (131072.0f);
    }

    return model;
}

struct MorphBlobs {
    std::vector<std::vector<char>> positions;
    std::vector<std::vector<char>> normals;
};

MorphBlobs readMorphBlobs (MdlReader& reader, const uint32_t flags, const uint16_t targets) {
    MorphBlobs blobs;

    for (uint16_t target = 0; target < targets; target++) {
	reader.skip (sizeof (uint64_t));
	reader.string ();
	blobs.positions.push_back (reader.bytes (reader.u32 ()));

	if (flags & 0x400) {
	    blobs.normals.push_back (reader.bytes (reader.u32 ()));
	}
	if (flags & 0x800) {
	    reader.skip (reader.u32 ());
	}
	if (flags & 0x1000) {
	    reader.skip (reader.u32 ());
	}
	if (flags & 0x2000) {
	    reader.skip (sizeof (uint32_t) * 4);
	}
    }

    return blobs;
}

// the counts come from the file and multiply: 32 bit products wrapped, the packing loops then wrote far past the
// texture's memory
size_t morphTexelCount (const size_t vertices, const uint16_t targets, const uint32_t flags) {
    const size_t perTarget = vertices * targets;
    size_t units = (flags & 0x400) ? perTarget * 2 : perTarget;

    if (flags & 0x800) {
	units += perTarget;
    }

    return (3 * units + 3) / 4;
}

std::vector<uint16_t> packMorphHalfs (
    const MorphBlobs& blobs, const uint16_t targets, const uint32_t flags, const size_t vertices, const int side
) {
    std::vector<uint16_t> halfs (static_cast<size_t> (side) * side * 4, 0);
    size_t out = 0;

    for (uint16_t target = 0; target < targets && (flags & 0x800) == 0; target++) {
	const auto& positionBlob = blobs.positions[target];
	const auto* position = reinterpret_cast<const uint16_t*> (positionBlob.data ());
	const size_t available = positionBlob.size () / sizeof (uint16_t);

	if ((flags & 0x400) == 0) {
	    std::copy_n (
		position, std::min<size_t> (available, 3 * vertices), halfs.begin () + static_cast<long> (out)
	    );
	    out += 3 * vertices;
	    continue;
	}

	const auto* normal = reinterpret_cast<const uint16_t*> (blobs.normals[target].data ());
	const size_t normalsAvailable = blobs.normals[target].size () / sizeof (uint16_t);

	for (size_t i = 0; i + 2 < 3 * vertices && i + 2 < available && i + 2 < normalsAvailable; i += 3) {
	    std::copy_n (position + i, 3, halfs.begin () + static_cast<long> (out + 2 * i));
	    std::copy_n (normal + i, 3, halfs.begin () + static_cast<long> (out + 2 * i + 3));
	}

	out += 6 * vertices;
    }

    return halfs;
}

// MDMP: per mesh a u16 target count, then scale, vertex count and per target a u64, name and snorm16
// blobs (positions, normals with 0x400, more with 0x800/0x1000, four with 0x2000); WE packs every target's
// deltas into a square texture, positions or positions+normals interleaved, empty with 0x800; scaled by
// g_MorphWeights[0]
void loadMorphTargets (
    const std::vector<char>& data, size_t section, const std::vector<uint32_t>& meshFlags, std::vector<MdlMesh>& meshes
) {
    MdlReader reader (data);
    reader.seek (section);
    reader.string ();
    reader.u32 ();

    for (uint32_t index = 0; index < meshFlags.size () && reader.has (2); index++) {
	const uint16_t targets = reader.u16 ();

	if (targets == 0) {
	    continue;
	}

	const uint32_t flags = meshFlags[index];
	const float scale = reader.f32 ();
	reader.u32 ();

	const MorphBlobs blobs = readMorphBlobs (reader, flags, targets);
	const auto mesh = std::ranges::find (meshes, index, &MdlMesh::index);

	if (mesh == meshes.end () || mesh->stride == 0) {
	    continue;
	}

	const size_t vertices = mesh->vertices.size () / mesh->stride;
	const size_t texels = morphTexelCount (vertices, targets, flags);

	if (texels > MAX_MORPH_TEXELS) {
	    sLog.error (
		"Skipping the morph targets of mesh ", index, ": ", targets, " targets of ", vertices,
		" vertices don't fit a texture"
	    );
	    continue;
	}

	auto side = static_cast<int> (std::sqrt (static_cast<float> (texels)));

	if (static_cast<size_t> (side) * side < texels) {
	    side++;
	}

	mesh->morphScale = scale;
	mesh->morphTexture
	    = std::make_shared<MorphTexture> (side, packMorphHalfs (blobs, targets, flags, vertices, side));
    }
}
}

namespace {
void appendTriangles (
    std::vector<glm::vec3>& corners, const uint32_t format, const uint32_t stride, const bool indexed, const bool wide,
    const std::vector<char>& vertices, const std::vector<char>& indices
) {
    const auto position = CMesh::vertexComponentOffset (format, FORMAT_POSITION)
			      .value_or (CMesh::vertexComponentOffset (format, FORMAT_POSITION4).value_or (0));

    if (stride == 0 || position + sizeof (glm::vec3) > stride) {
	return;
    }

    const size_t vertexCount = vertices.size () / stride;
    const auto corner = [&vertices, stride, position, vertexCount] (const size_t vertex, glm::vec3& out) {
	if (vertex >= vertexCount) {
	    return false;
	}
	std::memcpy (&out, vertices.data () + vertex * stride + position, sizeof (out));
	return true;
    };
    const size_t indexSize = wide ? sizeof (uint32_t) : sizeof (uint16_t);
    const size_t count = indexed ? indices.size () / indexSize : vertexCount;
    const auto indexAt = [&indices, wide] (const size_t i) -> size_t {
	if (wide) {
	    uint32_t value = 0;
	    std::memcpy (&value, indices.data () + i * sizeof (value), sizeof (value));
	    return value;
	}
	uint16_t value = 0;
	std::memcpy (&value, indices.data () + i * sizeof (value), sizeof (value));
	return value;
    };

    for (size_t i = 0; i + 2 < count; i += 3) {
	glm::vec3 a, b, c;

	if (corner (indexed ? indexAt (i) : i, a) && corner (indexed ? indexAt (i + 1) : i + 1, b)
	    && corner (indexed ? indexAt (i + 2) : i + 2, c)) {
	    corners.push_back (a);
	    corners.push_back (b);
	    corners.push_back (c);
	}
    }
}
}

class CMesh::Part final : public CRenderable {
public:
    Part (CMesh& owner, const Material& material, MdlMesh mesh, const ModelData::Mesh* source = nullptr) :
	CObject (owner.getScene (), owner.getObject ()), CRenderable (owner.getScene (), owner.getObject (), material),
	m_owner (owner), m_mesh (std::move (mesh)), m_source (source),
	m_sourceRevision (source != nullptr ? source->revision : 0) { }

    [[nodiscard]] bool isModel () const override { return true; }

    void appendTriangles (std::vector<glm::vec3>& corners) const {
	const auto& mesh = this->m_mesh;

	if ((mesh.flags & 2) != 0) {
	    return;
	}

	// the part keeps its data on the GPU only
	const auto readBack = [] (const GLuint buffer) {
	    std::vector<char> bytes;
	    GLint size = 0;

	    if (buffer == GL_NONE) {
		return bytes;
	    }

	    glBindBuffer (GL_COPY_READ_BUFFER, buffer);
	    glGetBufferParameteriv (GL_COPY_READ_BUFFER, GL_BUFFER_SIZE, &size);
	    bytes.resize (static_cast<size_t> (std::max (size, 0)));

	    if (!bytes.empty ()) {
		glGetBufferSubData (GL_COPY_READ_BUFFER, 0, size, bytes.data ());
	    }

	    glBindBuffer (GL_COPY_READ_BUFFER, 0);
	    return bytes;
	};
	const std::vector<char> vertices = readBack (this->m_vbo);
	const std::vector<char> indices = mesh.indexed ? readBack (this->m_ebo) : std::vector<char> {};

	::appendTriangles (
	    corners, mesh.format, mesh.stride, mesh.indexed, (mesh.flags & MESH_FLAG_WIDE_INDICES) != 0, vertices,
	    indices
	);
    }

    /** the material the registered values live in goes away with the part, scripts and animations must let go first */
    ~Part () override {
	for (const auto& name : this->m_scriptProperties) {
	    this->m_owner.unregisterProperty (name);
	}

	for (const auto* pass : this->m_passes) {
	    delete pass;
	}

	for (const auto vao : this->m_vaos) {
	    glDeleteVertexArrays (1, &vao);
	}

	if (this->m_casterVAO != GL_NONE) {
	    glDeleteVertexArrays (1, &this->m_casterVAO);
	}

	glDeleteBuffers (1, &this->m_vbo);
	glDeleteBuffers (1, &this->m_ebo);
    }

    void setup () override {
	this->detectTextureOrMissing ();

	// an unbound g_Texture0 falls back to WE's yellow and black missing texture, live WE draws a model whose
	// material file is missing (the "error" shader) as that checker (904493969's grid with skin 1,
	// materials/grid/grid2.json is not shipped)
	if (this->m_texture == nullptr) {
	    sLog.error ("Mesh part without a texture, drawing the missing texture");
	    this->m_texture = this->getScene ().getMissingTexture ();
	}

	CRenderable::setup ();

	glGenBuffers (1, &this->m_vbo);
	glBindBuffer (GL_ARRAY_BUFFER, this->m_vbo);
	glBufferData (
	    GL_ARRAY_BUFFER, static_cast<GLsizeiptr> (this->m_mesh.vertices.size ()), this->m_mesh.vertices.data (),
	    this->m_source != nullptr && this->m_source->vertexDynamic ? GL_DYNAMIC_DRAW : GL_STATIC_DRAW
	);
	this->m_vertexCount
	    = this->m_mesh.stride != 0 ? static_cast<GLsizei> (this->m_mesh.vertices.size () / this->m_mesh.stride) : 0;

	GLint previousVAO = 0;
	glGetIntegerv (GL_VERTEX_ARRAY_BINDING, &previousVAO);

	glGenBuffers (1, &this->m_ebo);

	const bool wide = (this->m_mesh.flags & MESH_FLAG_WIDE_INDICES) != 0;
	this->m_indexType = wide ? GL_UNSIGNED_INT : GL_UNSIGNED_SHORT;
	this->m_indexCount
	    = static_cast<GLsizei> (this->m_mesh.indices.size () / (wide ? sizeof (uint32_t) : sizeof (uint16_t)));

	this->m_fboProvider = std::make_shared<FBOProvider> (this);

	// SKINNING when the model has bones and the mesh blend indices, BONECOUNT with it
	this->m_skinned = this->m_owner.getBoneCount () > 0 && (this->m_mesh.format & FORMAT_BLENDINDICES) != 0;
	this->m_skinning.combos = {
	    { "SKINNING", this->m_skinned ? 1 : 0 },
	    { "BONECOUNT", this->m_owner.getBoneCount () },
	};

	if (this->m_mesh.morphTexture != nullptr) {
	    this->m_skinning.combos["MORPHING"] = 1;
	}

	if (this->m_mesh.flags & 0x400) {
	    this->m_skinning.combos["MORPHING_NORMALS"] = 1;
	}

	const int partSerial = this->m_owner.m_partSerial++;

	for (const auto& materialPass : this->m_material.passes) {
	    std::optional<std::reference_wrapper<const ImageEffectPassOverride>> skinning = std::nullopt;

	    if (this->m_owner.getBoneCount () > 0) {
		skinning = std::cref (this->m_skinning);
	    }

	    auto* pass
		= new Effects::CPass (*this, this->m_fboProvider, *materialPass, skinning, std::nullopt, std::nullopt);

	    // a material constant with a keyframe animation or a script (block_flash on a ? block's yellow material)
	    // runs like an effect constant of an image
	    const std::string passPrefix
		= "material" + std::to_string (partSerial) + ".p" + std::to_string (this->m_passes.size ()) + ".";
	    for (auto& property : this->m_owner.registerPassConstants (passPrefix, materialPass->constants)) {
		this->m_scriptProperties.push_back (std::move (property));
	    }

	    pass->setDestination (this->getScene ().getFBO ());
	    pass->setInput (this->getTexture ());

	    if (this->m_mesh.morphTexture != nullptr && this->m_owner.getBoneCount () > 0) {
		pass->setTexture (5, this->m_mesh.morphTexture);
	    }
	    pass->setModelMatrix (&this->m_owner.getModelMatrix ());
	    pass->setViewProjectionMatrix (&this->m_owner.getViewProjectionMatrix ());
	    pass->setModelViewProjectionMatrix (&this->m_owner.getModelViewProjectionMatrix ());
	    pass->setModelViewProjectionMatrixInverse (&this->m_owner.getModelViewProjectionMatrixInverse ());
	    pass->addUniform ("g_NormalModelMatrix", &this->m_owner.getNormalMatrix ());
	    pass->addUniform ("g_EyePosition", &this->m_owner.getEyePosition ());

	    if (this->m_owner.isSprite ()) {
		pass->setLightingTransform (
		    &this->m_owner.getSpriteMatrix (), &this->m_owner.getNormalMatrix (),
		    &this->m_owner.getViewProjectionMatrix ()
		);
	    }

	    if (this->m_mesh.billboard.has_value ()) {
		pass->setLightingTransform (
		    &this->m_mesh.billboard->bind, &this->m_owner.getNormalMatrix (),
		    &this->m_owner.getViewProjectionMatrix ()
		);
		pass->addUniform ("g_RenderVar0", &this->m_mesh.billboard->renderVar0);
		pass->addUniform ("g_RenderVar1", &this->m_mesh.billboard->renderVar1);
	    }

	    // attribute locations differ between programs, so every pass gets its own vertex array
	    GLuint vao = GL_NONE;
	    glGenVertexArrays (1, &vao);
	    glBindVertexArray (vao);
	    glBindBuffer (GL_ARRAY_BUFFER, this->m_vbo);
	    glBindBuffer (GL_ELEMENT_ARRAY_BUFFER, this->m_ebo);
	    this->bindAttributes (pass->getProgramID ());
	    this->m_vaos.push_back (vao);

	    pass->setGeometryCallback (
		[this, vao] () {
		    glGetIntegerv (GL_VERTEX_ARRAY_BINDING, &this->m_previousVAO);
		    glBindVertexArray (vao);
		    this->uploadBones ();

		    if (this->m_mesh.morphTexture != nullptr && this->m_owner.getBoneCount () > 0) {
			GLint program = 0;
			glGetIntegerv (GL_CURRENT_PROGRAM, &program);
			this->uploadMorphWeights (this->casterLocations (static_cast<GLuint> (program)));
		    }
		    // WE is D3D: front faces wind clockwise on screen, and the scene buffer is drawn upside down here
		    glFrontFace (GL_CW);
		},
		[this, pass] () { this->draw (pass->getInstanceCount ()); },
		[this] () {
		    glFrontFace (GL_CCW);
		    glBindVertexArray (this->m_previousVAO);
		}
	    );

	    this->m_passes.push_back (pass);
	}

	// the element buffer is part of the vertex array state, fill it once one is bound
	if (!this->m_vaos.empty ()) {
	    glBindVertexArray (this->m_vaos.front ());
	    glBindBuffer (GL_ELEMENT_ARRAY_BUFFER, this->m_ebo);
	    glBufferData (
		GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr> (this->m_mesh.indices.size ()),
		this->m_mesh.indices.data (),
		this->m_source != nullptr && this->m_source->indexDynamic ? GL_DYNAMIC_DRAW : GL_STATIC_DRAW
	    );
	}

	glBindVertexArray (previousVAO);

	this->m_mesh.vertices = {};
	this->m_mesh.indices = {};
    }

    void followSource () {
	if (this->m_source != nullptr && this->m_source->revision != this->m_sourceRevision) {
	    this->m_sourceRevision = this->m_source->revision;
	    this->upload ();
	}
    }

    void render () override {
	for (auto* pass : this->m_passes) {
	    pass->render ();
	}
    }

    void updateTextures () const override {
	for (const auto* pass : this->m_passes) {
	    pass->updatePlaybackTextures ();
	}
    }

    void idleVideoTextures () const override {
	for (const auto* pass : this->m_passes) {
	    pass->idlePlaybackTextures ();
	}
    }

    [[nodiscard]] uint32_t fileIndex () const { return this->m_mesh.index; }

    bool hidden = false;

    [[nodiscard]] bool isIn (const Phase phase) const {
	if (this->hidden) {
	    return false;
	}

	const BlendingMode blending
	    = this->m_material.passes.empty () ? BlendingMode_Normal : this->m_material.passes.front ()->blending;
	const bool solid = !isBlended (blending);

	return phase == Phase::All || (phase == Phase::Solid) == solid;
    }

    void renderShadowCaster (
	const GLuint program, const GLint alphaTest, const glm::mat4& viewProjection, const bool scenePrepass
    ) {
	const MaterialPass* first
	    = this->m_material.passes.empty () ? nullptr : this->m_material.passes.front ().get ();
	const BlendingMode blending = first == nullptr ? BlendingMode_Normal : first->blending;
	const bool solid = !isBlended (blending);

	// the SSAO prepass takes solid passes; shadow maps the ones with castshadow, a blended pass only with
	// castshadowalphatocoverage (WE 2.9), which then casts alpha tested
	bool alphaTested = blending == BlendingMode_AlphaToCoverage;

	if (scenePrepass) {
	    if (!solid) {
		return;
	    }
	} else if (first != nullptr) {
	    if (!first->castShadow || (!solid && !first->castShadowAlphaToCoverage)) {
		return;
	    }

	    alphaTested = alphaTested || !solid;
	}

	if (this->m_casterVAO == GL_NONE) {
	    glGenVertexArrays (1, &this->m_casterVAO);
	    glBindVertexArray (this->m_casterVAO);
	    glBindBuffer (GL_ARRAY_BUFFER, this->m_vbo);
	    glBindBuffer (GL_ELEMENT_ARRAY_BUFFER, this->m_ebo);
	    this->bindAttributes (program);
	}

	const CasterLocations& at = this->casterLocations (program);
	const bool alphaToCoverage = alphaTested && this->getTexture () != nullptr;

	glUniform1i (alphaTest, alphaToCoverage ? 1 : 0);
	glUniform1i (at.skinning, this->m_skinned ? 1 : 0);
	glUniform1i (at.spriteQuad, this->m_owner.isSprite () ? 1 : 0);
	this->uploadBones ();

	// shadowcasterbillboard4: a WE 2.9 billboard mesh faces the light in the shadow pass
	const auto& billboard = this->m_mesh.billboard;
	glUniform1i (at.billboard, billboard.has_value () ? 1 : 0);

	if (billboard.has_value ()) {
	    glUniformMatrix4fv (at.billboardBind, 1, GL_FALSE, &billboard->bind[0][0]);
	    glUniform4fv (at.billboardVars0, 1, &billboard->renderVar0[0]);
	    glUniform4fv (at.billboardVars1, 1, &billboard->renderVar1[0]);
	    glUniformMatrix4fv (at.model, 1, GL_FALSE, &this->m_owner.getModelMatrix ()[0][0]);
	    glUniformMatrix4fv (at.viewProjection, 1, GL_FALSE, &viewProjection[0][0]);
	}

	// the caster gets the pass's MORPHING combos and its morph texture too
	const bool morphing = this->m_mesh.morphTexture != nullptr && this->m_owner.getBoneCount () > 0;

	glUniform1i (at.morphing, morphing ? 1 : 0);
	glUniform1i (at.morphingNormals, (this->m_mesh.flags & 0x400) != 0 ? 1 : 0);

	if (morphing) {
	    glUniform4fv (at.morphResolution, 1, &this->m_mesh.morphTexture->getResolution ()->x);
	    glActiveTexture (GL_TEXTURE1);
	    glBindTexture (GL_TEXTURE_2D, this->m_mesh.morphTexture->getTextureID (0));
	    glActiveTexture (GL_TEXTURE0);
	    this->uploadMorphWeights (at);
	}

	if (alphaToCoverage) {
	    glActiveTexture (GL_TEXTURE0);
	    glBindTexture (GL_TEXTURE_2D, this->getTexture ()->getTextureID (0));
	}

	this->uploadFoliage (at, viewProjection);
	const bool writesNormal = scenePrepass && this->hasWorldNormal ();
	glUniform1i (at.writeNormal, writesNormal ? 1 : 0);

	if (writesNormal) {
	    glUniformMatrix3fv (at.normalModel, 1, GL_FALSE, &this->m_owner.getNormalMatrix ()[0][0]);
	}

	if (scenePrepass) {
	    const bool cull = !this->m_passes.empty () && this->m_passes.front ()->getCulling () == CullingMode_Normal;

	    if (cull) {
		glEnable (GL_CULL_FACE);
		glCullFace (GL_BACK);
	    } else {
		glDisable (GL_CULL_FACE);
	    }
	}

	glBindVertexArray (this->m_casterVAO);
	this->draw ();
    }

    [[nodiscard]] const float& getBrightness () const override { return this->m_one; }
    [[nodiscard]] const float& getUserAlpha () const override { return this->m_one; } //-V524
    [[nodiscard]] const float& getAlpha () const override {
	return this->m_owner.isSprite () ? this->m_owner.getSpriteColor4 ().w : this->m_one;
    }
    [[nodiscard]] const glm::vec3& getColor () const override { return this->m_white; }
    [[nodiscard]] const glm::vec4& getColor4 () const override {
	return this->m_owner.isSprite () ? this->m_owner.getSpriteColor4 () : this->m_white4;
    }
    [[nodiscard]] const glm::vec3& getCompositeColor () const override { return this->getColor (); }

private:
    struct CasterLocations {
	GLint spriteQuad = -1;
	GLint billboard = -1;
	GLint billboardBind = -1;
	GLint billboardVars0 = -1;
	GLint billboardVars1 = -1;
	GLint skinning = -1;
	GLint morphing = -1;
	GLint morphingNormals = -1;
	GLint morphResolution = -1;
	GLint morphOffsets = -1;
	GLint morphWeights = -1;
	GLint morphTargetCount = -1;
	GLint morphPositionScale = -1;
	GLint foliage = -1;
	GLint model = -1;
	GLint viewProjection = -1;
	GLint leavesUVMode = -1;
	GLint time = -1;
	GLint foliageSpeeds = -1;
	GLint foliageShape = -1;
	GLint foliageMisc = -1;
	GLint writeNormal = -1;
	GLint normalModel = -1;
    };

    // the pixel shaders with a v_WorldNormal input, the one WE's CAMERADEPTHNORMALS output reads
    [[nodiscard]] bool hasWorldNormal () const {
	const Effects::CPass* pass = this->m_passes.empty () ? nullptr : this->m_passes.front ();

	if (pass == nullptr || this->m_material.passes.empty ()) {
	    return false;
	}

	const std::string& shader = this->m_material.passes.front ()->shader;

	if (shader == "chroma4" || shader == "fur4") {
	    return true;
	}

	const bool lit = pass->findComboValue ("LIGHTING").value_or (0) != 0
	    || pass->findComboValue ("REFLECTION").value_or (0) != 0;

	if (shader == "generic3") {
	    return lit && pass->findComboValue ("NORMALMAP").value_or (0) == 0;
	}

	return lit && (shader == "generic4" || shader == "foliage4" || shader == "billboard4");
    }

    const CasterLocations& casterLocations (const GLuint program) {
	const auto found = this->m_casterLocations.find (program);

	if (found != this->m_casterLocations.end ()) {
	    return found->second;
	}

	const auto at = [program] (const char* name) { return glGetUniformLocation (program, name); };

	return this->m_casterLocations
	    .emplace (
		program,
		CasterLocations {
		    .spriteQuad = at ("u_SpriteQuad"),
		    .billboard = at ("u_Billboard"),
		    .billboardBind = at ("u_BillboardBind"),
		    .billboardVars0 = at ("u_BillboardVars0"),
		    .billboardVars1 = at ("u_BillboardVars1"),
		    .skinning = at ("u_Skinning"),
		    .morphing = at ("u_Morphing"),
		    .morphingNormals = at ("u_MorphingNormals"),
		    .morphResolution = at ("g_Texture1Resolution"),
		    .morphOffsets = at ("g_MorphOffsets"),
		    .morphWeights = at ("g_MorphWeights"),
		    .morphTargetCount = at ("g_MorphTargetCount"),
		    .morphPositionScale = at ("g_MorphPositionScale"),
		    .foliage = at ("u_Foliage"),
		    .model = at ("u_Model"),
		    .viewProjection = at ("u_ViewProjection"),
		    .leavesUVMode = at ("u_LeavesUVMode"),
		    .time = at ("u_Time"),
		    .foliageSpeeds = at ("u_FoliageSpeeds"),
		    .foliageShape = at ("u_FoliageShape"),
		    .foliageMisc = at ("u_FoliageMisc"),
		    .writeNormal = at ("u_WriteNormal"),
		    .normalModel = at ("u_NormalModel"),
		}
	    )
	    .first->second;
    }

    // shadowcasterfoliage4.vert sways the shadow like the foliage4 pass sways the mesh, from the pass's foliage
    // constants
    void uploadFoliage (const CasterLocations& at, const glm::mat4& viewProjection) const {
	const Effects::CPass* pass = this->m_passes.empty () ? nullptr : this->m_passes.front ();
	const bool foliage = pass != nullptr && !this->m_material.passes.empty ()
	    && this->m_material.passes.front ()->shader == "foliage4";

	glUniform1i (at.foliage, foliage ? 1 : 0);

	if (!foliage) {
	    return;
	}

	// the pass's foliage constants in the order of u_FoliageSpeeds, u_FoliageShape and the first two of
	// u_FoliageMisc
	static const std::array<std::pair<std::string, float>, 10> constants { {
	    { "foliagespeedleaves", 1.0f },
	    { "foliagespeedbase", 1.0f },
	    { "strengthleaves", 1.0f },
	    { "strengthbase", 1.0f },
	    { "foliagephase", 0.0f },
	    { "foliagescale", 1.0f },
	    { "foliagecutoff", 0.0f },
	    { "foliageheight", 1.0f },
	    { "foliageradius", 1.0f },
	    { "scrolldirection", 0.0f },
	} };
	std::array<float, constants.size ()> values {};

	for (size_t index = 0; index < constants.size (); index++) {
	    const DynamicValue* value = pass->getMaterialConstant (constants[index].first);

	    values[index] = value != nullptr ? value->getFloat () : constants[index].second;
	}

	static const std::string boundsName = "foliageuvbounds";
	static const std::string leavesUVMode = "LEAVESUVMODE";

	const DynamicValue* bounds = pass->getMaterialConstant (boundsName);
	const glm::vec2 uvBounds = bounds != nullptr ? bounds->getVec2 () : glm::vec2 (0.0f);

	glUniformMatrix4fv (at.model, 1, GL_FALSE, &this->m_owner.getModelMatrix ()[0][0]);
	glUniformMatrix4fv (at.viewProjection, 1, GL_FALSE, &viewProjection[0][0]);
	glUniform1i (at.leavesUVMode, pass->getComboValue (leavesUVMode));
	glUniform1f (at.time, this->getScene ().getSceneClock ());
	glUniform4fv (at.foliageSpeeds, 1, &values[0]);
	glUniform4fv (at.foliageShape, 1, &values[4]);
	glUniform4f (at.foliageMisc, values[8], values[9], uvBounds.x, uvBounds.y);
    }

    void uploadBones () {
	if (!this->m_skinned) {
	    return;
	}

	GLint program = 0;
	glGetIntegerv (GL_CURRENT_PROGRAM, &program);

	auto location = this->m_boneLocations.find (program);

	if (location == this->m_boneLocations.end ()) {
	    location = this->m_boneLocations.emplace (program, glGetUniformLocation (program, "g_Bones")).first;
	}

	if (location->second >= 0) {
	    glUniformMatrix4x3fv (
		location->second, this->m_owner.getBoneCount (), GL_FALSE, this->m_owner.getBones ().data ()
	    );
	}
    }

    // WE 2.9 (wallpaper64 2.9.50 `sub_140259970`, SHADERVERSION 82): the 16 largest weights (activeMorphTargets),
    // g_MorphTargetCount, g_MorphPositionScale = the deltas' scale, g_MorphOffsets[i] = vertex count * target,
    // g_MorphWeights[i] = its weight, the rest 0. A shader still declaring 2.8's twelve slots gets the same values,
    // only the shaders of 2.8's own assets get its layout: the count and the scale first, then eleven targets
    void uploadMorphWeights (const CasterLocations& at) const {
	std::vector<std::pair<uint32_t, float>> active;
	const auto& morphs = this->m_owner.getRig ().morphWeights;

	if (this->m_mesh.index < morphs.size ()) {
	    active = activeMorphTargets (morphs[this->m_mesh.index]);
	}

	GLuint offsets[MAX_ACTIVE_MORPH_TARGETS] = {};
	GLfloat weights[MAX_ACTIVE_MORPH_TARGETS] = {};

	const bool before29 = at.morphTargetCount < 0 && !this->getScene ().getLightingV1 ().clustered;
	const size_t first = before29 ? 1 : 0;

	if (before29) {
	    active.resize (std::min<size_t> (active.size (), 11));
	    offsets[0] = static_cast<GLuint> (active.size ());
	    weights[0] = this->m_mesh.morphScale;
	}

	for (size_t i = 0; i < active.size (); i++) {
	    offsets[first + i] = this->m_owner.getMorphVertexCount () * active[i].first;
	    weights[first + i] = active[i].second;
	}

	const GLsizei slots = at.morphTargetCount >= 0 ? static_cast<GLsizei> (MAX_ACTIVE_MORPH_TARGETS) : 12;

	glUniform1ui (at.morphTargetCount, static_cast<GLuint> (active.size ()));
	glUniform1f (at.morphPositionScale, this->m_mesh.morphScale);
	glUniform1uiv (at.morphOffsets, slots, offsets);
	glUniform1fv (at.morphWeights, slots, weights);
    }

    void draw (const int instances = 1) const {
	if (this->m_mesh.indexed) {
	    DrawStats::elementsInstanced (GL_TRIANGLES, this->m_indexCount, this->m_indexType, nullptr, instances);
	} else {
	    DrawStats::arraysInstanced (GL_TRIANGLES, 0, this->m_vertexCount, instances);
	}
    }

    void upload () const {
	const auto& vertices = this->m_source->vertices;
	const auto& indices = this->m_source->indices;

	glBindBuffer (GL_ARRAY_BUFFER, this->m_vbo);
	glBufferSubData (GL_ARRAY_BUFFER, 0, static_cast<GLsizeiptr> (vertices.size ()), vertices.data ());

	if (this->m_mesh.indexed && !this->m_vaos.empty ()) {
	    GLint previousVAO = 0;

	    glGetIntegerv (GL_VERTEX_ARRAY_BINDING, &previousVAO);
	    glBindVertexArray (this->m_vaos.front ());
	    glBufferSubData (GL_ELEMENT_ARRAY_BUFFER, 0, static_cast<GLsizeiptr> (indices.size ()), indices.data ());
	    glBindVertexArray (previousVAO);
	}
    }

    void bindAttributes (const GLuint program) const {
	const auto stride = static_cast<GLsizei> (this->m_mesh.stride);
	uint32_t offset = 0;

	for (const auto& component : VERTEX_COMPONENTS) {
	    if ((this->m_mesh.format & component.bit) == 0) {
		continue;
	    }

	    const char* name = nullptr;
	    auto elements = static_cast<GLint> (component.size / sizeof (float));

	    switch (component.bit) {
		case FORMAT_POSITION:
		case FORMAT_POSITION4:
		    name = "a_Position";
		    break;
		case FORMAT_POSITION_C1:
		    name = "a_PositionC1";
		    break;
		case FORMAT_COLOR:
		    // script geometry (IModelData.COLOR) also feeds shaders that call it a_Color4u
		    name = glGetAttribLocation (program, "a_Color") >= 0 ? "a_Color" : "a_Color4u";
		    break;
		case FORMAT_NORMAL:
		    name = "a_Normal";
		    break;
		case FORMAT_TANGENT:
		    name = "a_Tangent4";
		    break;
		case FORMAT_BLENDINDICES:
		    name = "a_BlendIndices";
		    break;
		case FORMAT_BLENDWEIGHTS:
		    name = "a_BlendWeights";
		    break;
		case FORMAT_PUPPET_SHADOW:
		    name = "a_PuppetShadowData";
		    break;
		case FORMAT_COLOR4U:
		    name = "a_Color4u";
		    elements = 4;
		    break;
		case FORMAT_TEXCOORD2:
		case FORMAT_TEXCOORD3:
		case FORMAT_TEXCOORD4:
		    name = glGetAttribLocation (program, "a_TexCoord") >= 0 ? "a_TexCoord" : "a_TexCoordVec4";
		    break;
		default:
		    break;
	    }

	    const GLint location = name != nullptr ? glGetAttribLocation (program, name) : -1;
	    const auto pointer = reinterpret_cast<const void*> (static_cast<uintptr_t> (offset));
	    offset += component.size;

	    if (location < 0) {
		continue;
	    }

	    glEnableVertexAttribArray (location);

	    if (component.bit == FORMAT_BLENDINDICES) {
		glVertexAttribIPointer (location, elements, GL_UNSIGNED_INT, stride, pointer);
	    } else if (component.bit == FORMAT_COLOR4U) {
		glVertexAttribPointer (location, elements, GL_UNSIGNED_BYTE, GL_TRUE, stride, pointer);
	    } else {
		glVertexAttribPointer (location, elements, GL_FLOAT, GL_FALSE, stride, pointer);
	    }
	}
    }

    CMesh& m_owner;
    MdlMesh m_mesh;
    ImageEffectPassOverride m_skinning {};
    bool m_skinned = false;
    std::map<GLint, GLint> m_boneLocations = {};
    std::map<GLuint, CasterLocations> m_casterLocations = {};
    const ModelData::Mesh* m_source = nullptr;
    uint64_t m_sourceRevision = 0;
    GLsizei m_vertexCount = 0;
    std::shared_ptr<FBOProvider> m_fboProvider = nullptr;
    std::vector<Effects::CPass*> m_passes = {};
    std::vector<std::string> m_scriptProperties;
    std::vector<GLuint> m_vaos = {};
    GLuint m_casterVAO = GL_NONE;
    GLuint m_vbo = GL_NONE;
    GLuint m_ebo = GL_NONE;
    GLint m_previousVAO = 0;
    GLsizei m_indexCount = 0;
    GLenum m_indexType = GL_UNSIGNED_SHORT;
    float m_one = 1.0f;
    glm::vec3 m_white = glm::vec3 (1.0f);
    glm::vec4 m_white4 = glm::vec4 (1.0f);
};

CMesh::CMesh (Wallpapers::CScene& scene, const Mesh& mesh) :
    CObject (scene, mesh), ScriptableObject (scene, mesh), m_mesh (mesh) {
    if (mesh.sprite.has_value ()) {
	const auto& sprite = *mesh.sprite;

	this->registerProperty ("color", *sprite.color->value);
	this->registerProperty ("alpha", *sprite.alpha->value);
	this->registerProperty ("brightness", *sprite.brightness->value);
	this->registerProperty ("size", *sprite.size->value);
	this->registerProperty ("pivot", *sprite.pivot->value);
	this->registerProperty ("orientation", *sprite.orientation->value);
	this->registerProperty ("axis", *sprite.axis->value);
	this->registerProperty ("rotation", *sprite.rotation->value);
	this->registerProperty ("worldspace", *sprite.worldSpace->value);
	this->registerProperty ("camerarelative", *sprite.cameraRelative->value);
	this->registerProperty ("orienttowardsscreencenter", *sprite.orientTowardsScreenCenter->value);
	this->registerProperty ("occlusion", *sprite.occlusion->value);
	this->registerProperty ("occlusiontestscale", *sprite.occlusionTestScale->value);
	return;
    }

    this->registerProperty ("castshadow", *mesh.castShadow->value);
    this->registerProperty ("rootmotion", *mesh.rootMotion->value);
    this->registerProperty ("perspective", *mesh.perspective->value);

    // animation layer property scripts run with the layer as thisObject, like an image's
    for (size_t layerIndex = 0; layerIndex < mesh.animationLayers.size (); layerIndex++) {
	this->registerAnimationLayerProperties (layerIndex, *mesh.animationLayers[layerIndex]);
    }
}

CMesh::~CMesh () {
    this->m_parts.clear ();

    if (this->m_modelData != nullptr) {
	this->getScene ().releaseModelData (this->m_modelData->token);
    }
}

std::shared_ptr<ParsedModel> CMesh::parseModel (const std::vector<char>& data) {
    LWE_ZONE ("model meshes ahead");
    return std::make_shared<ParsedModel> (readMdlMeshes (data));
}

void CMesh::setup () {
    if (this->isSprite ()) {
	this->setupSprite ();
	return;
    }

    // a number is a script's model data, which the layer keeps a reference to
    if (this->m_mesh.modelData.has_value ()) {
	this->m_modelData = this->getScene ().acquireModelData (*this->m_mesh.modelData);

	if (this->m_modelData != nullptr) {
	    this->buildModelDataParts ();
	}

	this->updateMatrices ();
	return;
    }

    // "model" given as an object makes a model layer without a model
    if (this->m_mesh.model.empty ()) {
	this->updateMatrices ();
	return;
    }

    const auto file = this->getScene ().readModelFile (this->m_mesh.model);
    const std::vector<char>& data = *file;

    ParsedModel model;

    if (const auto ahead = this->getScene ().takeParsedModel (this->m_mesh.model)) {
	model = std::move (*ahead);
    } else {
	LWE_ZONE ("model meshes");
	model = readMdlMeshes (data);
    }

    auto& [meshes, boundsMin, boundsMax, end, meshCount, meshFlags, groups, modelFlags] = model;

    this->m_boundsMin = boundsMin;
    this->m_boundsMax = boundsMax;
    this->m_appearanceGroups = std::move (groups);
    this->m_cullMin = this->m_boundsMin;
    this->m_cullMax = this->m_boundsMax;

    // v13+ have sections after the meshes, MDLS and clips load like a puppet's
    if (findMdlSection (data, end, "MDLS").has_value ()) {
	LWE_ZONE ("model rig");
	try {
	    this->m_rig.load (data, end, meshCount, this->m_mesh.model, (modelFlags & 2) != 0, (modelFlags & 1) != 0);
	    this->m_rig.addSceneLayers (this->m_mesh.animationLayers);
	} catch (const std::exception& e) {
	    sLog.error ("Could not load the skeleton of ", this->m_mesh.model, ": ", e.what ());
	    this->m_rig.clear ();
	}
    }

    // BONECOUNT is the bone count rounded up to a power of two, at least 16 and at most 128. Morph
    // targets only take effect on models with bones, their offsets all use the vertex count of the last mesh with a
    // morph texture (model +736)
    if (!this->m_rig.bones.empty ()) {
	if (this->m_rig.getMorphSection () != 0) {
	    LWE_ZONE ("model morph targets");
	    loadMorphTargets (data, this->m_rig.getMorphSection (), meshFlags, meshes);
	}

	for (const auto& mesh : meshes) {
	    if (mesh.morphTexture != nullptr) {
		this->m_morphVertexCount = static_cast<uint32_t> (mesh.vertices.size () / mesh.stride);
	    }
	}

	const auto bones = static_cast<uint32_t> (std::max<size_t> (this->m_rig.bones.size (), 16));
	this->m_boneCount = static_cast<int> (std::min<uint32_t> (std::bit_ceil (bones), 128));
	this->updateBones ();
    }

    if (!this->m_appearanceGroups.empty () && this->m_rig.hasModelBoxes ()) {
	this->m_meshBones.resize (meshCount);

	for (const auto& mesh : meshes) {
	    const auto indices = vertexComponentOffset (mesh.format, FORMAT_BLENDINDICES);
	    const auto weights = vertexComponentOffset (mesh.format, FORMAT_BLENDWEIGHTS);

	    if ((mesh.flags & 2) == 0 && indices.has_value () && weights.has_value ()) {
		this->m_meshBones[mesh.index]
		    = leadingBones (mesh.vertices, mesh.stride, *indices, *weights, this->m_rig.bones.size ());
	    }
	}
    }

    for (auto& mesh : meshes) {
	// "skin" picks one of the mesh's material names, the last one when it's past them
	if (!mesh.materials.empty ()) {
	    mesh.material = mesh.materials[std::min<size_t> (this->m_mesh.skin, mesh.materials.size () - 1)];
	}

	this->addPart (std::move (mesh), nullptr);
    }

    if (this->m_parts.empty ()) {
	throw std::runtime_error ("no drawable meshes in " + this->m_mesh.model);
    }

    for (const auto& group : this->m_appearanceGroups) {
	this->m_appearance.push_back (group.choice);
    }

    this->m_meshCount = meshCount;
    this->showAppearance ();

    this->updateMatrices ();
}

void CMesh::setupSprite () {
    // WE's shared sprite quad: four vertices at the origin, the shader builds the corners from the uv
    constexpr float vertices[] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 1 };
    constexpr uint16_t indices[] = { 0, 1, 2, 0, 2, 3 };
    MdlMesh mesh;

    mesh.material = this->m_mesh.sprite->material;
    mesh.format = FORMAT_POSITION | FORMAT_TEXCOORD2;
    mesh.stride = sizeof (float) * 5;
    mesh.vertices.assign (
	reinterpret_cast<const char*> (vertices), reinterpret_cast<const char*> (vertices) + sizeof (vertices)
    );
    mesh.indices.assign (
	reinterpret_cast<const char*> (indices), reinterpret_cast<const char*> (indices) + sizeof (indices)
    );

    this->addPart (std::move (mesh), nullptr);

    if (!this->m_parts.empty ()) {
	if (const auto& texture = this->m_parts.front ()->getTexture ();
	    texture != nullptr && texture->getRealWidth () > 0 && texture->getRealHeight () > 0) {
	    this->m_spriteAspect
		= static_cast<float> (texture->getRealHeight ()) / static_cast<float> (texture->getRealWidth ());
	}
    }

    this->m_spriteOcclusion = std::make_unique<SpriteOcclusion> ();
    this->updateMatrices ();
}

SpriteView CMesh::spriteView () const {
    const auto& camera = this->getScene ().getCamera ();
    const glm::mat4& view = camera.getView ();
    SpriteView result;

    result.eye = camera.getEye ();
    result.right = { view[0][0], view[1][0], view[2][0] };
    result.up = { view[0][1], view[1][1], view[2][1] };
    result.forward = { -view[0][2], -view[1][2], -view[2][2] };
    result.view = view;
    result.orthographic = !camera.isPerspective ();

    return result;
}

SpriteTransformInput CMesh::spriteInput () const {
    const auto& sprite = *this->m_mesh.sprite;

    return {
	.orientation = sprite.orientation->value->getInt (),
	.axis = sprite.axis->value->getVec3 (),
	.rotation = sprite.rotation->value->getFloat (),
	.worldSpace = sprite.worldSpace->value->getBool (),
	.cameraRelative = sprite.cameraRelative->value->getBool (),
	.orientTowardsScreenCenter = sprite.orientTowardsScreenCenter->value->getBool (),
	.size = sprite.size->value->getFloat (),
	.aspect = this->m_spriteAspect,
    };
}

namespace {
glm::vec2 pivotOf (const SpriteData& sprite) {
    const glm::vec2 pivot = sprite.pivot->value->getVec2 ();

    return std::isfinite (pivot.x) && std::isfinite (pivot.y) ? pivot : glm::vec2 (0.5f);
}
}

void CMesh::updateSprite () {
    const auto& sprite = *this->m_mesh.sprite;
    auto& scene = this->getScene ();
    float fade = 1.0f;

    if (sprite.occlusion->value->getBool ()) {
	fade = spriteOcclusionFade (
	    this->m_spriteOcclusion->samples (), scene.getMsaaSamples (),
	    static_cast<float> (scene.getFBO ()->getRealHeight ()), this->m_spriteAspect, this->m_spriteDistanceScale
	);
    }

    // the quad grows in with the fade around its pivot, alpha takes the fade twice
    glm::mat4 matrix = spriteTransform (this->spriteInput (), this->m_modelMatrix, this->spriteView (), false);
    const glm::vec2 pivot = pivotOf (sprite);
    const glm::vec4 offset = (0.5f - pivot.x) * matrix[0] + (pivot.y - 0.5f) * matrix[1];

    matrix[3] += offset * fade;
    matrix[0] *= fade;
    matrix[1] *= fade;
    this->m_spriteMatrix = matrix;

    const float brightness = scene.isHDR () ? sprite.brightness->value->getFloat () : 1.0f;

    this->m_spriteColor4
	= glm::vec4 (sprite.color->value->getVec3 () * brightness, sprite.alpha->value->getFloat () * fade * fade);
}

void CMesh::drawSpriteOcclusion () {
    const auto& sprite = *this->m_mesh.sprite;
    auto& scene = this->getScene ();

    // WE tests once a frame, in the first view that draws the sprite: the mirrored one when the scene has reflections
    if (!sprite.occlusion->value->getBool () || this->m_spriteTestFrame == scene.getFrameCounter ()) {
	return;
    }

    this->m_spriteTestFrame = scene.getFrameCounter ();

    const SpriteView view = this->spriteView ();
    const SpriteTransformInput input = this->spriteInput ();
    const glm::mat4 facing = spriteTransform (input, this->m_modelMatrix, view, true);
    const glm::mat4 drawn = spriteTransform (input, this->m_modelMatrix, view, false);
    const glm::vec2 pivot = pivotOf (sprite);
    const glm::vec3 position
	= glm::vec3 (facing[3]) + glm::vec3 ((0.5f - pivot.x) * drawn[0] + (pivot.y - 0.5f) * drawn[1]);
    const float testScale = sprite.occlusionTestScale->value->getFloat ();
    const float extent = input.size > 0.0f ? std::max (testScale, 0.0f) * 0.2f : 0.0f;

    this->m_spriteDistanceScale = spriteOcclusionDistanceScale (testScale, input.size, position, view);

    const auto* target = scene.getLayerTarget ();
    const glm::mat4 viewProjection = scene.getWorldViewProjection ();

    DrawStats::bindFramebuffer (
	GL_FRAMEBUFFER, target != nullptr ? target->fbo->getFramebuffer () : scene.getSceneDrawFramebuffer ()
    );
    this->m_spriteOcclusion->draw (
	target != nullptr ? target->transform * viewProjection : viewProjection, position,
	glm::vec3 (facing[0]) * extent, glm::vec3 (facing[1]) * extent, input.cameraRelative
    );
}

void CMesh::buildModelDataParts () {
    this->m_parts.clear ();
    this->m_materials.clear ();
    this->m_modelStructure = this->m_modelData->structure;
    this->m_boundsMin = this->m_modelData->boundsMin;
    this->m_boundsMax = this->m_modelData->boundsMax;
    this->m_cullMin = this->m_boundsMin;
    this->m_cullMax = this->m_boundsMax;

    for (const auto& source : this->m_modelData->meshes) {
	if (source.stride == 0 || source.vertices.empty ()) {
	    continue;
	}

	MdlMesh mesh;

	mesh.material = source.material;
	mesh.indexed = source.indexed;
	mesh.flags = source.wideIndices ? MESH_FLAG_WIDE_INDICES : 0;
	mesh.format = source.format;
	mesh.stride = source.stride;
	mesh.vertices = source.vertices;
	mesh.indices = source.indices;

	this->addPart (std::move (mesh), &source);
    }
}

const ParticleMeshCollision& CMesh::staticCollision () const {
    static const ParticleMeshCollision none ({});

    // a script model collides only with retainTriangleData, with its current triangles
    if (this->m_modelData != nullptr) {
	if (!this->m_modelData->retainTriangles) {
	    return none;
	}

	if (this->m_collisionContents != this->m_modelData->contents) {
	    this->m_staticCollision = nullptr;
	    this->m_collisionContents = this->m_modelData->contents;
	}
    }

    if (this->m_staticCollision == nullptr) {
	std::vector<glm::vec3> corners;
	std::vector<uint32_t> owners;

	if (this->m_modelData != nullptr) {
	    for (const auto& mesh : this->m_modelData->meshes) {
		appendTriangles (
		    corners, mesh.format, mesh.stride, mesh.indexed, mesh.wideIndices, mesh.vertices, mesh.indices
		);
	    }

	    owners.resize (corners.size () / 3, 0);
	} else {
	    for (uint32_t i = 0; i < this->m_parts.size (); i++) {
		this->m_parts[i]->appendTriangles (corners);
		owners.resize (corners.size () / 3, i);
	    }
	}

	this->m_staticCollision = std::make_unique<ParticleMeshCollision> (corners, owners);
    }

    if (!this->m_appearanceGroups.empty ()) {
	std::vector<bool> hidden;

	hidden.reserve (this->m_parts.size ());
	for (const auto& part : this->m_parts) {
	    hidden.push_back (part->hidden);
	}

	this->m_staticCollision->hideParts (std::move (hidden));
    }

    return *this->m_staticCollision;
}

void CMesh::addPart (MdlMesh mesh, const ModelData::Mesh* source) {
    const auto& project = this->getScene ().getScene ().project;
    const std::string name = source != nullptr ? "script model data" : this->m_mesh.model;
    LWE_ZONE_TEXT ("model part", mesh.material);
    auto material = MaterialParser::load (project, mesh.material);

    if (material == nullptr || material->passes.empty ()) {
	sLog.error ("Skipping a mesh of ", name, " without a usable material ", mesh.material);
	return;
    }

    // a model that doesn't say otherwise is solid, the church in 3777414605 relies on it
    for (const auto& pass : material->passes) {
	if (pass->depthtest == DepthtestMode_Unknown) {
	    pass->depthtest = DepthtestMode_Enabled;
	}

	if (pass->depthwrite == DepthwriteMode_Unknown) {
	    pass->depthwrite = DepthwriteMode_Enabled;
	}

	if (pass->cullmode == CullingMode_Unknown) {
	    pass->cullmode = CullingMode_Normal;
	}
    }

    auto part = [&] {
	LWE_ZONE ("model part construct");
	return std::make_unique<Part> (*this, *material, std::move (mesh), source);
    }();
    this->m_materials.push_back (std::move (material));

    try {
	LWE_ZONE ("model part setup");
	part->setup ();
    } catch (const std::exception& e) {
	sLog.error ("Cannot set up a mesh of ", name, ": ", e.what ());
	return;
    }

    // WE sorts a model's parts once, solid before blended and otherwise in file order: 3042809339's translucent face is
    // the first mesh and the solid head behind it covered it
    const auto position = part->isIn (Phase::Solid)
	? std::ranges::find_if (this->m_parts, [] (const auto& other) { return !other->isIn (Phase::Solid); })
	: this->m_parts.end ();

    this->m_parts.insert (position, std::move (part));
}

void CMesh::updateAnimation () {
    if (this->m_rig.bones.empty ()) {
	return;
    }

    // WE leaves hidden models alone, their layer clocks don't run either
    if (!this->getScene ().isShown (*this)) {
	this->m_rig.clockTime = this->getScene ().getSceneSeconds ();
	return;
    }

    this->m_rig.ropeEnvironment = this->getScene ().getRopeEnvironment ();
    this->m_rig.updatePose (
	this->getScene ().objectWorldMatrix (this->m_mesh), this->getScene ().getSceneSeconds (),
	this->getScene ().getDeltaTime (), this
    );

    if (!this->m_appearanceGroups.empty ()) {
	std::vector<uint16_t> defaults;

	defaults.reserve (this->m_appearanceGroups.size ());
	for (const auto& group : this->m_appearanceGroups) {
	    defaults.push_back (group.choice);
	}

	if (auto choices = this->m_rig.appearanceChoices (defaults); choices != this->m_appearance) {
	    this->m_appearance = std::move (choices);
	    this->showAppearance ();
	}
    }

    this->getScene ().getScriptEngine ().dispatchRigEvents (this->m_rig, *this);
    this->updateBones ();

    if (!this->m_rig.clipBounds (this->m_cullMin, this->m_cullMax)) {
	this->m_cullMin = this->m_boundsMin;
	this->m_cullMax = this->m_boundsMax;
    }
}

bool CMesh::rootMotionEnabled () const { return this->m_mesh.rootMotion->value->getBool (); }

glm::mat4 CMesh::rootMotionWorld () const { return this->getScene ().objectWorldMatrix (this->m_mesh); }

void CMesh::rootMotionMove (const glm::vec3& offset) {
    const glm::vec3 origin = this->m_mesh.origin->value->getVec3 () + offset;
    this->m_mesh.origin->value->update (origin, DynamicValue::UpdateSource::Script);
}

glm::vec3 CMesh::rootMotionAngles () const { return this->m_mesh.groupAngles->value->getVec3 (); }

void CMesh::rootMotionTurn (const glm::vec3& angles) {
    this->m_mesh.groupAngles->value->update (angles, DynamicValue::UpdateSource::Script);
}

void CMesh::showAppearance () {
    if (this->m_appearanceGroups.empty ()) {
	return;
    }

    const auto shown = appearanceShown (this->m_appearanceGroups, this->m_appearance, this->m_meshCount);

    for (const auto& part : this->m_parts) {
	part->hidden = part->fileIndex () < shown.size () && !shown[part->fileIndex ()];
    }

    if (this->m_meshBones.empty ()) {
	return;
    }

    this->m_rig.heldBones.assign (this->m_rig.bones.size (), false);

    for (size_t mesh = 0; mesh < shown.size () && mesh < this->m_meshBones.size (); mesh++) {
	for (const uint32_t bone : this->m_meshBones[mesh]) {
	    if (shown[mesh]) {
		this->m_rig.heldBones[bone] = true;
	    }
	}
    }
}

void CMesh::updateBones () {
    // g_Bones is a float4x3 array (its own constant buffer in WE): the first three columns of every skin
    // matrix, model space bone times inverse bind
    const auto skin = this->m_rig.skinMatrices ();
    const size_t count = std::min<size_t> (skin.size (), static_cast<size_t> (this->m_boneCount));

    this->m_bones.assign (static_cast<size_t> (this->m_boneCount) * 12, 0.0f);

    for (size_t bone = 0; bone < count; bone++) {
	for (int column = 0; column < 4; column++) {
	    for (int row = 0; row < 3; row++) {
		this->m_bones[bone * 12 + column * 3 + row] = skin[bone][column][row];
	    }
	}
    }
}

void CMesh::followModelData () {
    if (this->m_modelData == nullptr) {
	return;
    }

    // replaceData changed the shapes (the model data's listeners)
    if (this->m_modelData->structure != this->m_modelStructure) {
	this->buildModelDataParts ();
	return;
    }

    for (const auto& part : this->m_parts) {
	part->followSource ();
    }
}

void CMesh::render () {
    if (!this->getScene ().isVisible (*this)) {
	return;
    }

    this->updateMatrices ();

    if (this->isSprite ()) {
	this->updateSprite ();

	for (const auto& part : this->m_parts) {
	    if (part->isIn (this->m_phase)) {
		part->render ();
	    }
	}

	this->drawSpriteOcclusion ();
	return;
    }

    // renderer +284 bit 0, set for every scene
    if (this->outsideFrustum (this->getScene ().getCullViewProjection ())) {
	return;
    }

    for (const auto& part : this->m_parts) {
	if (part->isIn (this->m_phase)) {
	    part->render ();
	}
    }
}

void CMesh::updateTextures () const {
    for (const auto& part : this->m_parts) {
	part->updateTextures ();
    }
}

void CMesh::idleVideoTextures () const {
    for (const auto& part : this->m_parts) {
	part->idleVideoTextures ();
    }
}

bool CMesh::hasParts (const Phase phase) const {
    return std::ranges::any_of (this->m_parts, [phase] (const auto& part) { return part->isIn (phase); });
}

bool CMesh::outsideFrustum (const glm::mat4& direct3D) const {
    const glm::vec3 low (this->m_modelMatrix * glm::vec4 (this->m_cullMin, 1.0f));
    const glm::vec3 high (this->m_modelMatrix * glm::vec4 (this->m_cullMax, 1.0f));
    const glm::vec3 half = (high - low) * 0.5f;

    return sphereOutsideFrustum (direct3D, low + half, glm::length (half));
}

bool CMesh::sphereOutsideFrustum (const glm::mat4& direct3D, const glm::vec3& center, const float radius) {
    const glm::mat4& m = direct3D;
    const glm::vec4 rows[4] = {
	{ m[0][0], m[1][0], m[2][0], m[3][0] },
	{ m[0][1], m[1][1], m[2][1], m[3][1] },
	{ m[0][2], m[1][2], m[2][2], m[3][2] },
	{ m[0][3], m[1][3], m[2][3], m[3][3] },
    };

    for (const glm::vec4& plane : { rows[3] + rows[0], rows[3] - rows[0], rows[3] + rows[1], rows[3] - rows[1],
				    rows[3] + rows[2], rows[3] - rows[2] }) {
	const glm::vec4 normalized = plane / glm::length (glm::vec3 (plane));

	if (-radius > glm::dot (glm::vec3 (normalized), center) + normalized.w) {
	    return true;
	}
    }

    return false;
}

void CMesh::updateMatrices () {
    const auto& scene = this->getScene ();
    const auto& camera = scene.getCamera ();
    const glm::mat4 model = scene.objectWorldMatrix (this->m_mesh);

    this->m_modelMatrix = model;
    // WE scales each axis of the model matrix to unit length with a fast inverse square root (uniform setter
    // WE), so non-uniform scale doesn't stretch the normals and tangents (3734636606's floor)
    const auto inverseLength = [] (const float squared) {
	const auto estimate = std::bit_cast<float> (0x5F375A86u - (std::bit_cast<uint32_t> (squared) >> 1));
	return (1.5f - squared * 0.5f * estimate * estimate) * estimate;
    };

    for (int axis = 0; axis < 3; axis++) {
	const glm::vec3 column (model[axis]);
	this->m_normalMatrix[axis] = column * inverseLength (glm::dot (column, column));
    }
    this->m_viewProjection = scene.getWorldViewProjection (this->m_mesh.perspective->value->getBool ());

    // orthographic scenes with camera parallax translate the view of every object, models too,
    // by the same offset images get; it's in the y down space, the view here is WE's y up world
    if (!camera.isPerspective () && scene.getScene ().camera.parallax.enabled->value->getBool ()) {
	const glm::vec2 offset = scene.getParallaxOffset (this->m_mesh);
	this->m_viewProjection = glm::translate (this->m_viewProjection, glm::vec3 (offset.x, -offset.y, 0.0f));
    }

    this->m_modelViewProjection = this->m_viewProjection * model;
    this->m_modelViewProjectionInverse = glm::inverse (this->m_modelViewProjection);

    if (camera.isPerspective ()) {
	this->m_eyePosition = camera.getEye ();
    } else {
	// the renderer eye like every pass gets it, in 2D scenes 2000 units out over the scene center plus the camera
	// (end)
	this->m_eyePosition = scene.getFog ().eyeWorld;
    }
}

void CMesh::renderShadowCaster (
    const GLuint program, const GLint modelViewProjection, const GLint alphaTest, const glm::mat4& viewProjection,
    const glm::mat4& cullViewProjection, const bool scenePrepass
) {
    // a sprite draws its facing quad (only into the SSAO prepass, WE never gives sprites the shadow flags 0x1800)
    if (this->isSprite ()) {
	this->updateSprite ();
    } else if (this->outsideFrustum (cullViewProjection)) {
	// skip shadow viewports whose frustum has the bounding sphere fully outside a plane
	return;
    }

    const glm::mat4 matrix = viewProjection * (this->isSprite () ? this->m_spriteMatrix : this->m_modelMatrix);
    glUniformMatrix4fv (modelViewProjection, 1, GL_FALSE, &matrix[0][0]);

    for (const auto& part : this->m_parts) {
	if (!part->hidden) {
	    part->renderShadowCaster (program, alphaTest, viewProjection, scenePrepass);
	}
    }
}

bool CMesh::hitTest (const glm::vec2& ndc) const { return this->boxEntry (ndc).has_value (); }

glm::vec3 CMesh::cursorLocalPosition (const glm::vec2& ndc) const {
    return this->boxEntry (ndc).value_or (glm::vec3 (0.0f));
}

std::optional<glm::vec3> CMesh::boxEntry (const glm::vec2& ndc) const {
    if (this->m_boundsMax.x <= this->m_boundsMin.x) {
	return std::nullopt;
    }

    const auto& scene = this->getScene ();
    const glm::mat4 toModel = glm::inverse (
	scene.getWorldViewProjection (this->m_mesh.perspective->value->getBool ())
	* scene.objectWorldMatrix (this->m_mesh)
    );
    const glm::vec4 nearPoint = toModel * glm::vec4 (ndc, DepthRange::nearClip (), 1.0f);
    const glm::vec4 farPoint = toModel * glm::vec4 (ndc, DepthRange::farClip (), 1.0f);
    const glm::vec3 origin = glm::vec3 (nearPoint) / nearPoint.w;
    const glm::vec3 direction = glm::vec3 (farPoint) / farPoint.w - origin;
    const glm::vec3 half = (this->m_boundsMax - this->m_boundsMin) * 0.5f;
    const glm::vec3 fromCenter = origin - (this->m_boundsMin + half);
    const auto hit = WallpaperEngine::Maths::rayHitsBox (fromCenter, direction, half);

    return hit.has_value () ? std::optional (fromCenter + direction * *hit) : std::nullopt;
}

std::optional<std::string> CMesh::cursorHitBox (const glm::vec2& ndc, glm::vec3& local) const {
    const auto& scene = this->getScene ();
    glm::vec3 origin;
    glm::vec3 direction;
    scene.cursorLine (ndc, this->m_mesh.perspective->value->getBool (), origin, direction);

    return this->m_rig.modelHitBox (origin, direction, scene.objectWorldMatrix (this->m_mesh), local);
}

std::optional<glm::mat4> CMesh::getAttachmentMatrix (const std::string& name) const {
    return this->m_rig.attachmentMatrix (this->m_rig.findAttachment (name));
}

uint32_t CMesh::vertexStride (const uint32_t format) {
    uint32_t stride = 0;

    for (const auto& component : VERTEX_COMPONENTS) {
	if (format & component.bit) {
	    stride += component.size;
	}
    }

    return stride;
}

std::optional<uint32_t> CMesh::vertexComponentOffset (const uint32_t format, const uint32_t bit) {
    uint32_t offset = 0;

    for (const auto& component : VERTEX_COMPONENTS) {
	if ((format & component.bit) == 0) {
	    continue;
	}

	if (component.bit == bit) {
	    return offset;
	}

	offset += component.size;
    }

    return std::nullopt;
}

const Mesh& CMesh::getMesh () const { return this->m_mesh; }

const glm::mat4& CMesh::getModelMatrix () const { return this->m_modelMatrix; }

const glm::mat3& CMesh::getNormalMatrix () const { return this->m_normalMatrix; }

const glm::mat4& CMesh::getViewProjectionMatrix () const { return this->m_viewProjection; }

const glm::mat4& CMesh::getModelViewProjectionMatrix () const { return this->m_modelViewProjection; }

const glm::mat4& CMesh::getModelViewProjectionMatrixInverse () const { return this->m_modelViewProjectionInverse; }

const glm::vec3& CMesh::getEyePosition () const { return this->m_eyePosition; }
