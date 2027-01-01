#include "CImage.h"
#include "CImageDetail.h"
#include "ParallaxClamp.h"
#include "WallpaperEngine/Data/Model/Property.h"
#include "WallpaperEngine/Data/Parsers/ObjectParser.h"
#include "WallpaperEngine/Debugging/Profiling.h"
#include "WallpaperEngine/Render/CTexture.h"
#include "WallpaperEngine/Render/DepthRange.h"
#include "WallpaperEngine/Render/DrawStats.h"
#include "WallpaperEngine/Render/RenderTarget.h"
#include <strings.h>

#include "CMesh.h"
#include "CRenderable.h"
#include "CoverRect.h"
#include "PuppetMeshFile.h"

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <limits>
#include <optional>
#include <sstream>
#include <tuple>
#include <vector>

#define GLM_ENABLE_EXPERIMENTAL
#include <glm/gtx/rotate_vector.hpp>
#undef GLM_ENABLE_EXPERIMENTAL

#include "WallpaperEngine/Assets/AssetLoadException.h"
#include "WallpaperEngine/Data/Model/DynamicValue.h"
#include "WallpaperEngine/Data/Model/Material.h"
#include "WallpaperEngine/Data/Model/Object.h"
#include "WallpaperEngine/Data/Model/UserSetting.h"
#include "WallpaperEngine/Data/Parsers/MaterialParser.h"
#include "WallpaperEngine/Logging/Log.h"
#include "WallpaperEngine/Scripting/Adapters/ScriptableObjectAdapter.h"
#include "WallpaperEngine/Scripting/ScriptEngine.h"

using namespace WallpaperEngine;
using namespace WallpaperEngine::Render::Objects;
using namespace WallpaperEngine::Render::Objects::Effects;
using namespace WallpaperEngine::Data::Parsers;
using namespace WallpaperEngine::Data::Builders;
using namespace WallpaperEngine::Data::Utils;

using namespace WallpaperEngine::Render::Objects::ImageDetail;

extern double g_Time;

bool CImage::loadPuppetMesh (const glm::vec2& size) {
    if (!this->getImage ().model->puppet.has_value ()) {
	return false;
    }

    const auto& name = *this->getImage ().model->puppet;

    try {
	const auto file = this->getScene ().readModelFile (name);
	const std::vector<char>& data = *file;
	auto mesh = readPuppetMeshFile (data);

	if (!mesh.has_value ()) {
	    sLog.error ("Could not find a usable MDLV mesh block in ", name);
	    return false;
	}

	for (const auto& warning : mesh->warnings) {
	    sLog.error ("Puppet ", name, ": ", warning);
	}

	this->m_puppetRawPositions = mesh->positions;
	this->updatePuppetPositionBuffer (size);

	uploadStatic (this->m_puppetTexCoord, mesh->texcoords);

	this->m_puppetRawTexCoords = mesh->texcoords;
	this->uploadPuppetScaledTexCoords (size);

	glGenBuffers (1, &this->m_puppetIndices);
	glBindBuffer (GL_ELEMENT_ARRAY_BUFFER, this->m_puppetIndices);
	glBufferData (
	    GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr> (mesh->indices.size () * sizeof (GLushort)),
	    mesh->indices.data (), GL_STATIC_DRAW
	);

	this->m_puppetIndexCount = static_cast<GLsizei> (mesh->indices.size ());
	this->m_puppetDrawBuffer = this->m_puppetIndices;
	this->m_puppetDrawCount = this->m_puppetIndexCount;

	this->loadPuppetBlendMesh (data);

	this->m_puppetClipping.reset ();
	this->m_puppetParts.clear ();
	this->m_puppetPartOrder.clear ();
	this->m_puppetMeshIndices.clear ();
	this->m_puppetAppearanceDefaults.clear ();
	this->m_puppetAppearance.clear ();
	this->m_puppetPartOwners.clear ();
	this->m_puppetHiddenParts.clear ();

	// 4 bone alpha, 8 draw order, 0x1000 morph alpha
	this->m_puppetMeshFlags = mesh->flags;
	this->m_puppetMeshFormat = mesh->format;

	const uint32_t meshFlags = this->m_puppetMeshFlags;

	this->m_puppetPrelight.auxPositions = std::move (mesh->auxPositions);
	this->m_puppetPrelight.normalData = std::move (mesh->normals);
	this->m_puppetPrelight.tangentData = std::move (mesh->tangents);
	this->m_puppetShadowData = std::move (mesh->shadowData);

	this->m_puppetMorph.reset ();
	this->m_puppetMorphIndices = std::move (mesh->morphIndices);

	MdlvMeshes tail;
	if (mesh->version >= 26) {
	    tail = readMdlvMeshes (data);
	}

	if ((meshFlags & 8) != 0 || !tail.partOwners.empty ()) {
	    this->readPuppetPartRanges (data, *mesh);
	}

	if (!tail.partOwners.empty () && tail.partOwners.size () == this->m_puppetParts.size ()) {
	    this->m_puppetAppearanceDefaults = std::move (tail.partChoices);
	    this->m_puppetPartOwners = std::move (tail.partOwners);
	}

	this->readPuppetClippingMasks (data, *mesh);

	if (this->showPuppetAppearance (this->m_puppetAppearanceDefaults)) {
	    this->rebuildPuppetPartIndices ();
	}

	sLog.out (
	    "Loaded puppet mesh ", name, " version=", mesh->tag, " stride=", mesh->layout.vertexStride,
	    mesh->declaredLayout ? "" : " (guessed)", " vertices=", this->m_puppetRawPositions.size () / 3,
	    " indices=", this->m_puppetIndexCount
	);

	this->m_rig.clear ();
	this->m_puppetBlendIndices.clear ();
	this->m_puppetBlendWeights.clear ();
	this->m_puppetSkinnedPositions.clear ();

	this->m_puppetBlendIndices = std::move (mesh->blendIndices);
	this->m_puppetBlendWeights = std::move (mesh->blendWeights);

	if (mesh->skeleton < data.size () && !this->m_puppetBlendIndices.empty ()) {
	    this->loadPuppetSkeleton (data, *mesh, name);
	}

	// vertex alpha via SKINNING_ALPHA (flag 4) or morph alpha < 1, both need the skinned material
	this->m_puppetVertexAlpha = !this->m_rig.bones.empty ()
	    && ((meshFlags & 4) != 0 || (this->m_puppetMorph.has_value () && this->m_puppetMorph->alpha));

	if (this->m_puppetVertexAlpha) {
	    this->updatePuppetVertexAlpha ({});
	}

	this->m_puppetFrame = !this->m_rig.bones.empty () && !this->m_puppetVertexAlpha && this->hasLitMaterial ();

	return true;
    } catch (const std::exception& ex) {
	sLog.error ("Could not load puppet mesh ", *this->getImage ().model->puppet, ": ", ex.what ());
	return false;
    }
}

// a texture stored larger than its image (padded to a multiple of four) is sampled over the image part only: a
// puppet that is the layer's only pass gets its UVs scaled by image size / texture size (WE's v_TexCoord), a user's
// picture covers the layer (probes/user_texture_cover.py); behind effects it samples their buffer
void CImage::uploadPuppetScaledTexCoords (const glm::vec2& size) {
    const glm::vec2 uvScale = dynamic_cast<const CTexture*> (this->getTexture ().get ()) != nullptr
	? this->textureUvScale ()
	: glm::vec2 (1.0f);
    const glm::vec4 whole (0.0f, 0.0f, uvScale);
    const glm::vec4 shown = this->userTextureRect (size).value_or (whole);

    if (this->m_puppetTexCoordScaled != GL_NONE) {
	glDeleteBuffers (1, &this->m_puppetTexCoordScaled);
	this->m_puppetTexCoordScaled = GL_NONE;
    }

    if (shown == glm::vec4 (0.0f, 0.0f, 1.0f, 1.0f)) {
	return;
    }

    std::vector<GLfloat> scaled = this->m_puppetRawTexCoords;

    for (size_t index = 0; index + 1 < scaled.size (); index += 2) {
	scaled[index] = glm::mix (shown.x, shown.z, scaled[index]);
	scaled[index + 1] = glm::mix (shown.y, shown.w, scaled[index + 1]);
    }

    uploadStatic (this->m_puppetTexCoordScaled, scaled);
}

void CImage::readPuppetPartRanges (const std::vector<char>& data, const PuppetMeshFile& mesh) {
    try {
	this->m_puppetParts = PuppetClipping::readParts (data, mesh.indexEnd, mesh.version, mesh.indices.size ());
    } catch (const std::exception& ex) {
	sLog.error ("Ignoring the part ranges of ", *this->getImage ().model->puppet, ": ", ex.what ());
    }

    if (this->m_puppetParts.empty ()) {
	return;
    }

    this->m_puppetMeshIndices = mesh.indices;
    this->m_puppetPartOrder.resize (this->m_puppetParts.size ());

    for (uint32_t index = 0; index < this->m_puppetPartOrder.size (); index++) {
	this->m_puppetPartOrder[index] = index;
    }
}

void CImage::readPuppetClippingMasks (const std::vector<char>& data, const PuppetMeshFile& mesh) {
    try {
	auto clipping = PuppetClipping::read (data, mesh.indexEnd, mesh.version, mesh.indices.size ());

	if (!clipping.has_value ()) {
	    return;
	}

	clipping->build (mesh.indices);
	glGenBuffers (1, &this->m_puppetClipIndices);
	glBindBuffer (GL_ELEMENT_ARRAY_BUFFER, this->m_puppetClipIndices);
	glBufferData (
	    GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr> (clipping->indices.size () * sizeof (GLushort)),
	    clipping->indices.data (), GL_STATIC_DRAW
	);
	sLog.out (
	    "Puppet ", *this->getImage ().model->puppet, " clipping: ", clipping->records.size (), " masks, ",
	    clipping->parts.size (), " parts, ", clipping->draws.size (), " draws"
	);
	this->m_puppetClipping = std::move (clipping);
    } catch (const std::exception& ex) {
	sLog.error ("Ignoring the clipping masks of ", *this->getImage ().model->puppet, ": ", ex.what ());
    }
}

void CImage::loadPuppetSkeleton (const std::vector<char>& data, const PuppetMeshFile& mesh, const std::string& name) {
    const uint32_t meshFlags = this->m_puppetMeshFlags;

    try {
	this->m_rig.load (data, mesh.sections, mesh.meshCount, name);
	this->m_rig.drawOrderEnabled = (meshFlags & 8) != 0 && !this->m_puppetParts.empty ();
	this->m_rig.boneAlphaEnabled = (meshFlags & 4) != 0;
	this->m_rig.morphBlendClamped = false;
	this->m_rig.addSceneLayers (this->getImage ().animationLayers);

	if ((this->m_puppetMeshFormat & 0x10000) && this->m_rig.getMorphSection () != 0) {
	    try {
		this->m_puppetMorph = readPuppetMorphTargets (data, this->m_rig.getMorphSection (), meshFlags);
	    } catch (const std::exception& ex) {
		sLog.error ("Ignoring the morph targets of ", *this->getImage ().model->puppet, ": ", ex.what ());
	    }

	    if (this->m_puppetMorph.has_value ()
		&& std::ranges::any_of (this->m_puppetMorph->boneRules, [this] (const auto& rule) {
		       return rule.bone >= this->m_rig.bones.size ();
		   })) {
		sLog.error (
		    "Puppet ", *this->getImage ().model->puppet,
		    " has a morph target bone rule past its skeleton, drawing it without morphs"
		);
		this->m_puppetMorph.reset ();
	    }
	}
    } catch (const std::exception& ex) {
	sLog.error (
	    "Could not load puppet skeleton/animation from ", *this->getImage ().model->puppet, ": ", ex.what (),
	    " (falling back to the static bind pose)"
	);
	this->m_rig.clear ();
    }
}

void CImage::updatePuppetPositionBuffer (const glm::vec2& size) {
    // an animation clip's skinned output replaces the bind pose, skinning starts from the bind pose every frame
    const auto& source
	= !this->m_puppetSkinnedPositions.empty () ? this->m_puppetSkinnedPositions : this->m_puppetRawPositions;

    if (source.empty ()) {
	return;
    }

    // on the scene the puppet keeps its own y down vertices placed by m_modelViewProjectionScreen, the first effect
    // pass draws into the buffer through m_modelViewProjectionCopy
    const bool drawsOnScene = this->m_passes.size () <= 1 || this->m_puppetMeshLast;
    const glm::vec2 bufferOffset = drawsOnScene ? glm::vec2 (0.0f) : size / 2.0f;

    std::vector<GLfloat> positions;
    positions.reserve (source.size ());
    for (size_t index = 0; index + 2 < source.size (); index += 3) {
	positions.push_back (bufferOffset.x + source[index]);
	positions.push_back (bufferOffset.y - source[index + 1]);
	// depth isn't used for puppets and glm::ortho would clip their real mesh depth, so zero it
	positions.push_back (0.0f);
    }

    // not during the constructor, m_passes isn't resolved yet
    if (!this->m_puppetPositionDiagnosticLogged && !this->m_passes.empty ()) {
	this->m_puppetPositionDiagnosticLogged = true;
	glm::vec3 boundsMin (std::numeric_limits<float>::max ());
	glm::vec3 boundsMax (std::numeric_limits<float>::lowest ());
	for (size_t i = 0; i + 2 < positions.size (); i += 3) {
	    const glm::vec3 p (positions[i], positions[i + 1], positions[i + 2]);
	    boundsMin = glm::min (boundsMin, p);
	    boundsMax = glm::max (boundsMax, p);
	}
	sLog.out (
	    "Puppet position bake for ", this->getImage ().name, " (", this->getId (), "): drawsOnScene=", drawsOnScene,
	    " passes=", this->m_passes.size (), " vertexCount=", positions.size () / 3, " boundsMin=(", boundsMin.x,
	    ",", boundsMin.y, ",", boundsMin.z, ") boundsMax=(", boundsMax.x, ",", boundsMax.y, ",", boundsMax.z, ")"
	);
    }

    if (this->m_puppetSpacePosition == GL_NONE) {
	glGenBuffers (1, &this->m_puppetSpacePosition);
    }
    glBindBuffer (GL_ARRAY_BUFFER, this->m_puppetSpacePosition);
    glBufferData (
	GL_ARRAY_BUFFER, static_cast<GLsizeiptr> (positions.size () * sizeof (GLfloat)), positions.data (),
	GL_DYNAMIC_DRAW
    );
}

void CImage::updatePuppetPose () {
    if (!this->m_hasPuppetMesh || this->m_rig.bones.empty ()) {
	return;
    }

    this->m_puppetSkinPending = true;

    if (this->getScene ().getContext ().getApp ().getContext ().settings.render.debug.noPuppetAnimation) {
	return;
    }

    this->m_rig.ropeEnvironment = this->getScene ().getRopeEnvironment ();
    this->m_rig.updatePose (
	this->worldMatrix (), this->getScene ().getSceneSeconds (), this->getScene ().getDeltaTime ()
    );
    this->updatePuppetDrawOrder ();
    this->getScene ().getScriptEngine ().dispatchRigEvents (this->m_rig, *this);
}

bool CImage::showPuppetAppearance (std::vector<uint16_t> choices) {
    if (choices.empty () || choices == this->m_puppetAppearance) {
	return false;
    }

    this->m_puppetAppearance = std::move (choices);
    this->m_puppetHiddenParts.assign (this->m_puppetPartOwners.size (), false);

    for (size_t part = 0; part < this->m_puppetPartOwners.size (); part++) {
	const uint32_t owner = this->m_puppetPartOwners[part];
	const uint32_t set = owner >> 16;

	this->m_puppetHiddenParts[part] = owner != MdlvMeshes::NO_PART_OWNER && set < this->m_puppetAppearance.size ()
	    && this->m_puppetAppearance[set] != (owner & 0xFFFF);
    }

    return true;
}

void CImage::updatePuppetDrawOrder () {
    if (this->m_puppetParts.empty ()) {
	return;
    }

    const bool switched = this->showPuppetAppearance (
	this->m_rig.appearanceChoices (this->m_puppetAppearanceDefaults, &PuppetAnimationClip::partSelections)
    );

    if (!this->m_rig.drawOrderTouched) {
	if (switched) {
	    this->rebuildPuppetPartIndices ();
	}

	return;
    }

    // a part's key is (int) (its order + its bone's MDLS order, made when the parts are, + the bone's animated value)
    const auto& boneOrder = this->m_rig.boneDrawOrder;
    const auto& animated = this->m_rig.drawOrder;
    std::vector<int> keys (this->m_puppetParts.size (), 0);

    for (size_t index = 0; index < this->m_puppetParts.size (); index++) {
	const auto& part = this->m_puppetParts[index];
	const int base = static_cast<int> (part.order) + (part.bone < boneOrder.size () ? boneOrder[part.bone] : 0);
	keys[index] = static_cast<int> (
	    static_cast<float> (base) + (part.bone < animated.size () ? animated[part.bone] : 0.0f)
	);
    }

    const auto byKey = [&keys] (uint32_t a, uint32_t b) { return keys[a] < keys[b]; };

    const bool sorted = std::ranges::is_sorted (this->m_puppetPartOrder, byKey);

    if (!sorted) {
	// MSVC's std::sort is an insertion sort up to 32 elements, which keeps equal keys in order
	std::ranges::stable_sort (this->m_puppetPartOrder, byKey);
    }

    if (!sorted || switched) {
	this->rebuildPuppetPartIndices ();
    }
}

void CImage::rebuildPuppetPartIndices () {
    if (this->m_puppetClipping.has_value ()) {
	this->m_puppetClipping->hidden = this->m_puppetHiddenParts;
	this->m_puppetClipping->order = this->m_puppetPartOrder;

	this->m_puppetClipping->build (this->m_puppetMeshIndices);
	glBindBuffer (GL_ELEMENT_ARRAY_BUFFER, this->m_puppetClipIndices);
	glBufferData (
	    GL_ELEMENT_ARRAY_BUFFER,
	    static_cast<GLsizeiptr> (this->m_puppetClipping->indices.size () * sizeof (GLushort)),
	    this->m_puppetClipping->indices.data (), GL_DYNAMIC_DRAW
	);

	return;
    }

    std::vector<uint16_t> indices;
    indices.reserve (this->m_puppetMeshIndices.size ());

    for (const uint32_t index : this->m_puppetPartOrder) {
	if (index < this->m_puppetHiddenParts.size () && this->m_puppetHiddenParts[index]) {
	    continue;
	}

	const auto& part = this->m_puppetParts[index];
	indices.insert (
	    indices.end (), this->m_puppetMeshIndices.begin () + part.firstIndex,
	    this->m_puppetMeshIndices.begin () + part.firstIndex + part.indexCount
	);
    }

    glBindBuffer (GL_ELEMENT_ARRAY_BUFFER, this->m_puppetIndices);
    glBufferData (
	GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr> (indices.size () * sizeof (GLushort)), indices.data (),
	GL_DYNAMIC_DRAW
    );
    this->m_puppetIndexCount = static_cast<GLsizei> (indices.size ());
    this->m_puppetDrawCount = this->m_puppetIndexCount;
}

namespace {
using MorphTargets = std::vector<std::pair<uint32_t, float>>;

// HLSL: a zero width range gives NaN, saturate makes it 0
float hlslSmoothstep (float edge0, float edge1, float x) {
    float t = (x - edge0) / (edge1 - edge0);
    t = std::isnan (t) ? 0.0f : std::clamp (t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// the bone rule of every active target and the inverse of its bone's model matrix. Animation tracks can name targets
// past the mesh's own (up to 64), those have no rule and no texels
struct MorphRules {
    std::vector<const PuppetMorphTargets::BoneRule*> rules;
    std::vector<glm::mat4> inverse;
};

MorphRules morphRulesOf (
    const PuppetMorphTargets& morph, const MorphTargets& targets, const std::vector<glm::mat4>& worldAnimated
) {
    MorphRules result;

    for (const auto& [target, weight] : targets) {
	const auto* rule = target < morph.boneRules.size () && morph.boneRules[target].bone < worldAnimated.size ()
	    ? &morph.boneRules[target]
	    : nullptr;
	result.rules.push_back (rule);
	result.inverse.push_back (rule != nullptr ? glm::inverse (worldAnimated[rule->bone]) : glm::mat4 (1.0f));
    }

    return result;
}

struct Skinner {
    const std::vector<glm::mat4>& matrices;
    const std::vector<glm::uvec4>& blendIndices;
    const std::vector<glm::vec4>& blendWeights;

    [[nodiscard]] const glm::uvec4& indicesOf (size_t v) const {
	static const glm::uvec4 none (0);
	return v < blendIndices.size () ? blendIndices[v] : none;
    }

    [[nodiscard]] const glm::vec4& weightsOf (size_t v) const {
	static const glm::vec4 none (0.0f);
	return v < blendWeights.size () ? blendWeights[v] : none;
    }

    [[nodiscard]] glm::vec3 position (size_t v, const glm::vec4& position) const {
	glm::vec3 skinned (0.0f);
	const glm::uvec4& indices = indicesOf (v);
	const glm::vec4& weights = weightsOf (v);

	for (int influence = 0; influence < 4; influence++) {
	    const float weight = weights[influence];
	    if (weight == 0.0f) {
		continue;
	    }

	    const uint32_t boneIndex = indices[influence];
	    if (boneIndex >= matrices.size ()) {
		continue;
	    }

	    skinned += weight * glm::vec3 (matrices[boneIndex] * position);
	}

	return skinned;
    }

    // the shader's SKINNING branch: the blended rotation turns (0, 0, 1) and (1, 0, 0), the third and first column of
    // every skin matrix; the vertices are drawn y down, so the frame is mirrored the same way
    void frame (size_t v, glm::vec3& normal, glm::vec3& tangent) const {
	normal = glm::vec3 (0.0f);
	tangent = glm::vec3 (0.0f);
	const glm::uvec4& indices = indicesOf (v);
	const glm::vec4& weights = weightsOf (v);

	for (int influence = 0; influence < 4; influence++) {
	    if (weights[influence] == 0.0f || indices[influence] >= matrices.size ()) {
		continue;
	    }

	    normal += weights[influence] * glm::vec3 (matrices[indices[influence]][2]);
	    tangent += weights[influence] * glm::vec3 (matrices[indices[influence]][0]);
	}
    }
};

struct MorphedVertex {
    glm::vec3 delta { 0.0f };
    float alpha = 1.0f;
};

// what the active targets add to one vertex: MORPHING_MODIFIERS scales each target by the skinned unmorphed position in
// its rule bone's space
MorphedVertex morphVertex (
    const PuppetMorphTargets& morph, const MorphTargets& targets, const MorphRules& rules, bool boneRules,
    const Skinner& skinner, size_t v, size_t morphIndex, const glm::vec4& bindPos
) {
    MorphedVertex result;
    const glm::vec4 preMorph = boneRules ? glm::vec4 (skinner.position (v, bindPos), 1.0f) : glm::vec4 (0.0f);

    for (size_t i = 0; i < targets.size (); i++) {
	const auto target = targets[i].first;
	float weight = targets[i].second;
	const size_t texel = morphIndex + static_cast<size_t> (morph.vertexCount) * target;
	const glm::vec4 value = texel < morph.texels.size () ? morph.texels[texel] : glm::vec4 (0.0f);

	if (boneRules && rules.rules[i] != nullptr) {
	    const auto& rule = *rules.rules[i];
	    const glm::vec3 local (rules.inverse[i] * preMorph);
	    const float point = hlslSmoothstep (rule.edge0, rule.edge1, glm::length (glm::vec2 (local)));
	    const float axis = hlslSmoothstep (rule.edge0, rule.edge1, local.x);
	    weight *= glm::mix (point, axis, rule.axis);
	}

	result.delta += glm::vec3 (value) * weight;
	result.alpha *= value.w * weight + (1.0f - weight);
    }

    return result;
}
}

void CImage::updatePuppetSkinning () {
    if (!this->m_puppetSkinPending) {
	return;
    }

    this->m_puppetSkinPending = false;

    if (!this->m_rig.poseAnimated || this->m_rig.boneModel.size () != this->m_rig.bones.size ()) {
	return;
    }

    const auto& worldAnimated = this->m_rig.boneModel;
    std::vector<glm::mat4> skinMatrices (this->m_rig.bones.size ());
    for (size_t i = 0; i < this->m_rig.bones.size (); i++) {
	skinMatrices[i] = worldAnimated[i] * this->m_rig.bones[i].inverseBindWorld;
    }

    MorphTargets targets;

    if (this->m_puppetMorph.has_value () && this->m_puppetMorphShader && !this->m_rig.morphWeights.empty ()) {
	targets = activeMorphTargets (this->m_rig.morphWeights.front ());
    }

    const bool boneRules = !targets.empty () && !this->m_puppetMorph->boneRules.empty ();
    MorphRules rules;

    if (boneRules) {
	rules = morphRulesOf (*this->m_puppetMorph, targets, worldAnimated);
    }

    const Skinner skinner { skinMatrices, this->m_puppetBlendIndices, this->m_puppetBlendWeights };
    const size_t vertexCount = this->m_puppetRawPositions.size () / 3;
    std::vector<float> morphAlpha;

    if (this->m_puppetVertexAlpha && !targets.empty ()) {
	morphAlpha.assign (vertexCount, 1.0f);
    }

    this->m_puppetSkinnedPositions.assign (this->m_puppetRawPositions.size (), 0.0f);
    // the loop below writes every vertex of both
    this->m_puppetFrameNormals.resize (this->m_puppetFrame ? vertexCount * 3 : 0);
    this->m_puppetFrameTangents.resize (this->m_puppetFrame ? vertexCount * 3 : 0);

    auto& prelight = this->m_puppetPrelight;
    const bool prelightMorphs = prelight.pass != nullptr && !targets.empty ();

    if (prelightMorphs) {
	prelight.morphedData = this->m_puppetRawPositions;
    } else {
	prelight.morphedData.clear ();
    }

    for (size_t v = 0; v < vertexCount; v++) {
	glm::vec4 bindPos (
	    this->m_puppetRawPositions[v * 3], this->m_puppetRawPositions[v * 3 + 1],
	    this->m_puppetRawPositions[v * 3 + 2], 1.0f
	);

	if (!targets.empty () && v < this->m_puppetMorphIndices.size () && this->m_puppetMorphIndices[v].has_value ()) {
	    const auto morphed = morphVertex (
		*this->m_puppetMorph, targets, rules, boneRules, skinner, v, *this->m_puppetMorphIndices[v], bindPos
	    );

	    bindPos += glm::vec4 (morphed.delta * this->m_puppetMorph->scale, 0.0f);

	    if (prelightMorphs) {
		prelight.morphedData[v * 3] = bindPos.x;
		prelight.morphedData[v * 3 + 1] = bindPos.y;
		prelight.morphedData[v * 3 + 2] = bindPos.z;
	    }

	    if (!morphAlpha.empty ()) {
		morphAlpha[v] = morphed.alpha;
	    }
	}

	const glm::vec3 skinned = skinner.position (v, bindPos);

	this->m_puppetSkinnedPositions[v * 3] = skinned.x;
	this->m_puppetSkinnedPositions[v * 3 + 1] = skinned.y;
	this->m_puppetSkinnedPositions[v * 3 + 2] = skinned.z;

	if (this->m_puppetFrame) {
	    glm::vec3 frameNormal;
	    glm::vec3 frameTangent;
	    skinner.frame (v, frameNormal, frameTangent);

	    std::copy_n (&frameNormal[0], 3, &this->m_puppetFrameNormals[v * 3]);
	    std::copy_n (&frameTangent[0], 3, &this->m_puppetFrameTangents[v * 3]);
	}
    }

    if (this->m_puppetFrame) {
	uploadDynamic (this->m_puppetFrameNormal, this->m_puppetFrameNormals);
	uploadDynamic (this->m_puppetFrameTangent, this->m_puppetFrameTangents);
    }

    this->updatePuppetPositionBuffer (this->m_size);

    if (this->m_puppetVertexAlpha) {
	this->updatePuppetVertexAlpha (morphAlpha);
    }

    if (prelight.pass != nullptr) {
	packPuppetBones (skinMatrices, prelight.bones);

	if (prelightMorphs) {
	    glBindBuffer (GL_ARRAY_BUFFER, prelight.morphedPositions);
	    glBufferData (
		GL_ARRAY_BUFFER, static_cast<GLsizeiptr> (prelight.morphedData.size () * sizeof (GLfloat)),
		prelight.morphedData.data (), GL_DYNAMIC_DRAW
	    );
	}
    }
}

void CImage::updatePuppetVertexAlpha (const std::vector<float>& morphAlpha) {
    // morph alpha * saturate (sum of bone alpha * weight)
    const size_t vertexCount = this->m_puppetRawPositions.size () / 3;
    const auto& boneAlpha = this->m_rig.boneAlpha;
    this->m_puppetVertexAlphaData.assign (vertexCount * 4, 0.0f);

    for (size_t v = 0; v < vertexCount; v++) {
	float alpha = v < morphAlpha.size () ? morphAlpha[v] : 1.0f;

	if (this->m_puppetMeshFlags & 4) {
	    const glm::uvec4& indices
		= v < this->m_puppetBlendIndices.size () ? this->m_puppetBlendIndices[v] : glm::uvec4 (0);
	    const glm::vec4& weights
		= v < this->m_puppetBlendWeights.size () ? this->m_puppetBlendWeights[v] : glm::vec4 (0.0f);
	    float bones = 0.0f;

	    for (int influence = 0; influence < 4; influence++) {
		if (indices[influence] < this->m_rig.bones.size ()) {
		    bones += (indices[influence] < boneAlpha.size () ? boneAlpha[indices[influence]] : 1.0f)
			* weights[influence];
		}
	    }

	    alpha *= std::clamp (bones, 0.0f, 1.0f);
	}

	this->m_puppetVertexAlphaData[v * 4] = alpha;
	this->m_puppetVertexAlphaData[v * 4 + 1] = 1.0f - alpha;
    }

    uploadDynamic (this->m_puppetVertexAlphaWeights, this->m_puppetVertexAlphaData);
}

ComboMap CImage::puppetVertexAlphaCombos () const {
    if (!this->m_puppetVertexAlpha) {
	return {};
    }

    // BONECOUNT at least 2 for the alpha trick below
    return {
	{ "SKINNING", 1 },
	{ "BONECOUNT", std::max<int> (2, static_cast<int> (this->m_rig.bones.size ())) },
	{ "SKINNING_ALPHA", 1 },
    };
}

glm::mat4 CImage::worldMatrix () const {
    if (this->isPathDeformed ()) {
	return this->getScene ().bentWorldMatrix (this->getObject (), this->getImage ().pathDeform);
    }

    const glm::mat4 world = this->getScene ().objectWorldMatrix (this->getObject ());
    const uint32_t alignment
	= Data::Parsers::ObjectParser::parseAlignment (this->getImage ().alignmentName->value->getString ());

    if (alignment == ImageAlignment_Center) {
	return world;
    }

    // WE takes half the object size (+752, truncated to int, 2x2 for fullscreen layers), puppets included, in the
    // layer's own scaled and rotated space
    const glm::vec2 size = this->getImage ().model->fullscreen ? glm::vec2 (2.0f) : glm::trunc (this->m_displaySize);
    glm::vec3 offset (0.0f);

    if (alignment & ImageAlignment_Left) {
	offset.x = size.x * 0.5f;
    } else if (alignment & ImageAlignment_Right) {
	offset.x = -size.x * 0.5f;
    }

    if (alignment & ImageAlignment_Top) {
	offset.y = -size.y * 0.5f;
    } else if (alignment & ImageAlignment_Bottom) {
	offset.y = size.y * 0.5f;
    }

    return glm::translate (world, offset);
}

CImage::TextureAnimation* CImage::getTextureAnimation () {
    if (!this->m_textureAnimation.has_value ()) {
	if (this->m_texture == nullptr || !this->m_texture->isAnimated () || this->m_texture->getFrames ().empty ()) {
	    return nullptr;
	}

	this->m_textureAnimation = TextureAnimation {};
    }

    return &*this->m_textureAnimation;
}

std::pair<int, float> CImage::sharedTextureFrame () const {
    if (this->m_texture == nullptr || !this->m_texture->isAnimated ()) {
	return { 0, 0.0f };
    }

    // the same walk CPass::resolveTextureAnimationState does on the scene clock
    const auto& frames = this->m_texture->getFrames ();

    if (this->getAnimationTime () <= 0.0) {
	return { this->zeroLengthTextureFrame (static_cast<int> (frames.size ())), 0.0f };
    }

    double time = fmod (this->getScene ().getSceneSeconds (), this->getAnimationTime ());

    for (size_t i = 0; i < frames.size (); i++) {
	if (time - frames[i]->frametime <= 0.0) {
	    return { static_cast<int> (i), static_cast<float> (time) };
	}

	time -= frames[i]->frametime;
    }

    return { 0, 0.0f };
}

int CImage::getTextureFrameCount () const {
    return this->m_texture != nullptr && this->m_texture->isAnimated ()
	? static_cast<int> (this->m_texture->getFrames ().size ())
	: 0;
}

float CImage::getTextureDuration () const {
    return this->m_texture != nullptr && this->m_texture->isAnimated () ? static_cast<float> (this->getAnimationTime ())
									: 0.0f;
}

void CImage::updateTextureAnimation (float frametime) {
    // a scene drawn on several outputs updates its objects once per output
    if (this->m_textureAnimationClock == g_Time) {
	return;
    }

    this->m_textureAnimationClock = g_Time;

    if (!this->m_textureAnimation.has_value () || !this->m_textureAnimation->detached
	|| !this->m_textureAnimation->playing || this->m_texture == nullptr || !this->m_texture->isAnimated ()) {
	return;
    }

    // forwards wraps to the first frame, backwards to the last, the time stays inside the frame
    auto& animation = *this->m_textureAnimation;
    const auto& frames = this->m_texture->getFrames ();
    const int count = static_cast<int> (frames.size ());
    const float step = frametime * animation.rate;
    const auto frameTime = [&frames, count] (int index) {
	return static_cast<float> (frames[index >= 0 && index < count ? index : 0]->frametime);
    };

    if (count == 0 || step == 0.0f) {
	return;
    }

    animation.time += step;

    if (step > 0.0f) {
	const float current = frameTime (animation.frame);

	if (animation.time >= current) {
	    const float rest = animation.time - current;
	    // compared unsigned, a negative frame wraps to the first one too
	    animation.frame = animation.frame + 1 < 0 || animation.frame + 1 >= count ? 0 : animation.frame + 1;
	    animation.time = std::min (rest, frameTime (animation.frame));
	}
    } else if (animation.time <= 0.0f) {
	animation.frame = animation.frame - 1 >= 0 ? animation.frame - 1 : count - 1;
	animation.time = std::max (animation.time + frameTime (animation.frame), 0.0f);
    }
}

std::optional<int> CImage::getTextureFrameOverride () const {
    // a negative frame leaves the texture on its shared clock
    if (!this->m_textureAnimation.has_value () || !this->m_textureAnimation->detached
	|| this->m_textureAnimation->frame < 0) {
	return std::nullopt;
    }

    return this->m_textureAnimation->frame;
}

bool CImage::hasPuppetPose () const { return this->m_rig.hasPose (); }

int CImage::getBlendShapeIndex (const std::string& name) const {
    if (!this->m_puppetMorph.has_value () || name.empty ()) {
	return -1;
    }

    const auto& names = this->m_puppetMorph->names;
    const auto it = std::ranges::find (names, name);

    return it == names.end () ? -1 : static_cast<int> (it - names.begin ());
}

float CImage::getBlendShapeWeight (int target) const {
    if (target < 0 || this->m_rig.morphWeights.empty ()) {
	return 0.0f;
    }

    const auto& weights = this->m_rig.morphWeights.front ().weights;

    return static_cast<size_t> (target) < weights.size () ? weights[target] : 0.0f;
}

void CImage::setBlendShapeWeight (int target, float weight) {
    if (target < 0 || !this->m_puppetMorph.has_value ()
	|| static_cast<size_t> (target) >= this->m_puppetMorph->names.size ()) {
	return;
    }

    if (this->m_rig.morphWeights.empty ()) {
	this->m_rig.morphWeights.resize (1);
    }

    auto& state = this->m_rig.morphWeights.front ();

    if (state.weights.size () <= static_cast<size_t> (target)) {
	state.weights.resize (this->m_puppetMorph->names.size (), 0.0f);
    }

    state.weights[target] = weight;

    // WE sign-extends the 32 bit (1 << target)
    const auto bit = static_cast<uint64_t> (static_cast<int64_t> (static_cast<int32_t> (1u << (target & 31))));

    if (std::abs (weight) >= 1.1920929e-7f) {
	state.active |= bit;
    } else {
	state.active &= ~bit;
    }
}

int CImage::findPuppetBone (const std::string& name) const { return this->m_rig.findBone (name); }

const glm::mat4& CImage::getPuppetBoneTransform (int bone) const { return this->m_rig.getBoneTransform (bone); }

void CImage::setPuppetBoneTransform (int bone, const glm::mat4& transform) {
    this->m_rig.setBoneTransform (bone, transform, this->worldMatrix ());
}

const glm::mat4& CImage::getPuppetLocalBoneTransform (int bone) const {
    return this->m_rig.getLocalBoneTransform (bone);
}

void CImage::setPuppetLocalBoneTransform (int bone, const glm::mat4& transform) {
    this->m_rig.setLocalBoneTransform (bone, transform, this->worldMatrix ());
}

void CImage::applyPuppetBonePhysicsImpulse (int bone, const glm::vec3& directional, const glm::vec3& angularDegrees) {
    this->m_rig.applyBonePhysicsImpulse (bone, directional, angularDegrees);
}

void CImage::resetPuppetBonePhysics (int bone) { this->m_rig.resetBonePhysics (bone); }

std::optional<glm::mat4> CImage::getAttachmentMatrix (const std::string& name) const {
    return this->m_rig.attachmentMatrix (this->m_rig.findAttachment (name));
}

void CImage::setupPuppetGeometryCallback (Effects::CPass* pass) const {
    pass->setGeometryCallback (
	[this, pass, at = PuppetAttributes {}] () mutable {
	    at.resolve (pass->getProgramID ());

	    if (!this->m_puppetDrawDiagnosticLogged) {
		this->m_puppetDrawDiagnosticLogged = true;
		sLog.out (
		    "Puppet draw setup for ", this->getImage ().name, " (", this->getId (),
		    "): programID=", pass->getProgramID (), " a_Position=", at.position, " a_TexCoord=", at.texCoord,
		    " indexCount=", this->m_puppetIndexCount, " size=", this->m_size.x, "x", this->m_size.y
		);
	    }

	    bindAttribute (at.position, this->m_puppetSpacePosition, 3);

	    const bool samplesTexture = this->m_passes.size () <= 1;

	    bindAttribute (
		at.texCoord,
		samplesTexture && this->m_puppetTexCoordScaled != GL_NONE ? this->m_puppetTexCoordScaled
									  : this->m_puppetTexCoord,
		2
	    );

	    if (this->m_puppetShadowHeight.id != GL_NONE && pass == this->m_puppetMeshPass) {
		bindAttribute (
		    glGetAttribLocation (pass->getProgramID (), "a_LweShadowHeight"), this->m_puppetShadowHeight.id, 1
		);
	    }

	    if (this->m_puppetFrame && this->m_puppetFrameNormal.id != GL_NONE && pass == this->m_puppetMeshPass) {
		bindAttribute (at.frameNormal, this->m_puppetFrameNormal.id, 3);
		bindAttribute (at.frameTangent, this->m_puppetFrameTangent.id, 3);
	    }

	    // skinning is on the CPU; two identity bones with alpha 1 and 0, weighted (alpha, 1 - alpha), carry the
	    // vertex alpha through SKINNING_ALPHA
	    if (this->m_puppetVertexAlpha && this->m_puppetVertexAlphaWeights.id != GL_NONE) {
		bindAttribute (at.blendWeights, this->m_puppetVertexAlphaWeights.id, 4);

		if (at.blendIndices >= 0) {
		    glDisableVertexAttribArray (at.blendIndices);
		    glVertexAttribI4ui (at.blendIndices, 0, 1, 0, 0);
		}
		if (at.normal >= 0) {
		    glDisableVertexAttribArray (at.normal);
		    glVertexAttrib3f (at.normal, 0.0f, 0.0f, 1.0f);
		}
		if (at.tangent >= 0) {
		    glDisableVertexAttribArray (at.tangent);
		    glVertexAttrib4f (at.tangent, 1.0f, 0.0f, 0.0f, 1.0f);
		}

		constexpr GLfloat bones[24]
		    = { 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f,
			1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f };
		constexpr GLfloat bonesAlpha[2] = { 1.0f, 0.0f };

		if (at.bones >= 0) {
		    glUniformMatrix4x3fv (at.bones, 2, GL_FALSE, bones);
		}
		if (at.bonesAlpha >= 0) {
		    glUniform1fv (at.bonesAlpha, 2, bonesAlpha);
		}
	    }

	    // the y flip reverses winding, not even uniformly since puppet meshes aren't consistently wound; flat 2D
	    // art, so never cull
	    glDisable (GL_CULL_FACE);
	},
	[this, pass] () {
	    // a mesh pass into the layer's own buffer starts it fresh, one meant for the scene may be going into a
	    // passthrough layer's buffer right now, which holds its other children
	    if (pass == this->m_puppetMeshPass && !this->m_puppetDrawKeep
		&& pass->getDestination () != this->getScene ().getFBO ()) {
		clearColor ();
	    }

	    glBindBuffer (GL_ELEMENT_ARRAY_BUFFER, this->m_puppetDrawBuffer);
	    DrawStats::elements (
		GL_TRIANGLES, this->m_puppetDrawCount, GL_UNSIGNED_SHORT,
		reinterpret_cast<const void*> (static_cast<uintptr_t> (this->m_puppetDrawOffset) * sizeof (GLushort))
	    );

	    if (!this->m_puppetDrawErrorChecked) {
		this->m_puppetDrawErrorChecked = true;
		GLint boundFBO = 0;
		GLint viewport[4] = {};
		GLint boundTexture = 0;
		glGetIntegerv (GL_DRAW_FRAMEBUFFER_BINDING, &boundFBO);
		glGetIntegerv (GL_VIEWPORT, viewport);
		glActiveTexture (GL_TEXTURE0);
		glGetIntegerv (GL_TEXTURE_BINDING_2D, &boundTexture);
		const GLenum err = glGetError ();
		const GLboolean cullEnabled = glIsEnabled (GL_CULL_FACE);
		const GLboolean depthEnabled = glIsEnabled (GL_DEPTH_TEST);
		const GLboolean scissorEnabled = glIsEnabled (GL_SCISSOR_TEST);
		const GLboolean blendEnabled = glIsEnabled (GL_BLEND);
		GLint cullFaceMode = 0, frontFace = 0;
		glGetIntegerv (GL_CULL_FACE_MODE, &cullFaceMode);
		glGetIntegerv (GL_FRONT_FACE, &frontFace);
		GLboolean colorMask[4] = {};
		glGetBooleanv (GL_COLOR_WRITEMASK, colorMask);
		sLog.out (
		    "Puppet draw result for ", this->getImage ().name, " (", this->getId (), "): glError=", err,
		    " boundFBO=", boundFBO, " sceneFBO=", this->getScene ().getFBO ()->getFramebuffer (), " viewport=(",
		    viewport[0], ",", viewport[1], ",", viewport[2], ",", viewport[3], ") boundTexture=", boundTexture,
		    " ownTextureReady=", (this->getTexture () != nullptr && this->getTexture ()->isReady ()),
		    " ownTextureID=", (this->getTexture () != nullptr ? this->getTexture ()->getTextureID (0) : 0),
		    " color4=(", this->getColor4 ().r, ",", this->getColor4 ().g, ",", this->getColor4 ().b, ",",
		    this->getColor4 ().a, ") alpha=", this->getUserAlpha (), " brightness=", this->getBrightness (),
		    " cullEnabled=", (int)cullEnabled, " cullFaceMode=", cullFaceMode, " frontFace=", frontFace,
		    " depthEnabled=", (int)depthEnabled, " scissorEnabled=", (int)scissorEnabled,
		    " blendEnabled=", (int)blendEnabled, " colorMask=(", (int)colorMask[0], ",", (int)colorMask[1], ",",
		    (int)colorMask[2], ",", (int)colorMask[3], ")"
		);
	    }
	},
	[pass] () {
	    for (const char* name : { "a_Position", "a_TexCoord", "a_BlendWeights", "a_LweShadowHeight" }) {
		if (const GLint location = glGetAttribLocation (pass->getProgramID (), name); location >= 0) {
		    glDisableVertexAttribArray (location);
		}
	    }
	}
    );
}

bool CImage::litDrawsDirect () const {
    return this->hasLitMaterial () && !this->getImage ().shape && this->m_passes.size () == 1
	&& this->m_passes.front () == this->m_allPasses.front () && this->m_passesDrawToScreen
	&& this->m_blendMap.pass == nullptr && this->m_puppetPrelight.pass == nullptr
	&& this->m_puppetClipTargetPass == nullptr;
}

namespace {
// WE 2.9 draws a lit puppet with virtual depth through a PUPPET_VIRTUAL_DEPTH copy of its material
void addVirtualDepthCombos (ComboMap& combos) {
    combos.insert_or_assign ("PUPPET_VIRTUAL_DEPTH", 1);
    combos.insert_or_assign ("LWE_PUPPET_SHADOW", 1);
}
}

void CImage::setupDirectLitPass () {
    if (!this->litDrawsDirect ()) {
	return;
    }

    auto* base = this->m_allPasses.front ();
    const bool meshPass = base == this->m_puppetMeshPass;
    ComboMap combos;

    if (meshPass && this->m_materials.puppetVertexAlpha != nullptr) {
	combos = this->m_materials.puppetVertexAlpha->combos;
    }

    combos.insert_or_assign ("PRELIGHTING", 0);

    if (meshPass && this->m_puppetFrame) {
	combos.insert_or_assign ("LWE_SKINNED_FRAME", 1);
    }

    const bool ribbon = base == this->m_pathDeform.pass;

    if (ribbon) {
	combos.insert_or_assign ("PATHDEFORMATION", 1);
    }

    const bool virtualDepth = meshPass && this->puppetVirtualDepth ();

    if (virtualDepth) {
	addVirtualDepthCombos (combos);
    }

    this->m_materials.directLit = std::make_unique<ImageEffectPassOverride> (ImageEffectPassOverride {
	.id = -1,
	.combos = std::move (combos),
	.constants = {},
	.textures = {},
    });

    auto* pass = new CPass (
	*this, std::make_shared<FBOProvider> (this), base->getPass (), *this->m_materials.directLit, std::nullopt,
	std::nullopt
    );
    pass->addUniform ("g_NormalModelMatrix", &this->m_lightingNormal);

    if (virtualDepth) {
	pass->addUniform ("g_LwePuppetShadowHeightScale", &this->m_puppetShadowHeightScale);
    }

    delete base;
    this->m_allPasses.front () = pass;
    this->m_directLitPass = pass;

    if (meshPass) {
	this->m_puppetMeshPass = pass;
    }

    if (ribbon) {
	this->m_pathDeform.pass = pass;
    }

    this->rebuildActivePasses ();
}

// lit layers drawn again later get a PRELIGHTING/SKINNING/MORPHING draw into the layer buffer, placed by
// a_PositionC1; morphs on the CPU
void CImage::setupPuppetPrelight () {
    this->m_puppetPrelight.pass = nullptr;

    if (!this->m_hasPuppetMesh || this->m_passes.empty () || this->m_puppetMeshPass == this->m_passes.front ()
	|| !this->hasLitMaterial () || this->m_rig.bones.empty () || this->m_puppetBlendIndices.empty ()
	|| this->getImage ().model->passthrough) {
	return;
    }

    this->m_materials.puppetPrelight = std::make_unique<ImageEffectPassOverride> (ImageEffectPassOverride {
	.id = -1,
	.combos = {
	    { "SKINNING", 1 },
	    { "BONECOUNT", static_cast<int> (this->m_rig.bones.size ()) },
	    { "PRELIGHTINGDUALVERTEX", 1 },
	},
	.constants = {},
	.textures = {},
    });

    const bool virtualDepth = this->puppetVirtualDepth ();

    if (virtualDepth) {
	addVirtualDepthCombos (this->m_materials.puppetPrelight->combos);
    }

    auto* pass = this->replaceBasePass (*this->m_materials.puppetPrelight);
    this->m_puppetPrelight.pass = pass;

    if (virtualDepth) {
	pass->addUniform ("g_LwePuppetShadowHeightScale", &this->m_puppetShadowHeightScale);
    }

    packPuppetBones (
	std::vector<glm::mat4> (this->m_rig.bones.size (), glm::mat4 (1.0f)), this->m_puppetPrelight.bones
    );
    this->uploadPuppetPrelightBuffers ();

    pass->setGeometryCallback (
	[this, pass] () {
	    const auto& prelight = this->m_puppetPrelight;
	    const GLuint program = pass->getProgramID ();
	    const GLint flat = glGetAttribLocation (program, "a_PositionC1");
	    const auto bind = [program] (const char* name, GLuint buffer, GLint size) {
		bindAttribute (glGetAttribLocation (program, name), buffer, size);
	    };

	    bind (
		"a_Position",
		flat >= 0 && !prelight.morphedData.empty () ? prelight.morphedPositions : prelight.bindPositions, 3
	    );
	    bind ("a_PositionC1", prelight.flatPositions, 3);
	    bind ("a_TexCoord", this->m_puppetTexCoord, 2);
	    bind ("a_BlendWeights", prelight.blendWeights, 4);

	    if (this->m_puppetShadowHeight.id != GL_NONE) {
		bind ("a_LweShadowHeight", this->m_puppetShadowHeight.id, 1);
	    }

	    if (const GLint location = glGetAttribLocation (program, "a_BlendIndices"); location >= 0) {
		glEnableVertexAttribArray (location);
		glBindBuffer (GL_ARRAY_BUFFER, prelight.blendIndices);
		glVertexAttribIPointer (location, 4, GL_UNSIGNED_INT, 0, nullptr);
	    }

	    if (const GLint location = glGetAttribLocation (program, "a_Normal"); location >= 0) {
		if (prelight.normals != GL_NONE) {
		    bind ("a_Normal", prelight.normals, 3);
		} else {
		    glDisableVertexAttribArray (location);
		    glVertexAttrib3f (location, 0.0f, 0.0f, 1.0f);
		}
	    }

	    if (const GLint location = glGetAttribLocation (program, "a_Tangent4"); location >= 0) {
		if (prelight.tangents != GL_NONE) {
		    bind ("a_Tangent4", prelight.tangents, 4);
		} else {
		    glDisableVertexAttribArray (location);
		    glVertexAttrib4f (location, 1.0f, 0.0f, 0.0f, 1.0f);
		}
	    }

	    if (const GLint location = glGetUniformLocation (program, "g_Bones"); location >= 0) {
		glUniformMatrix4x3fv (
		    location, static_cast<GLsizei> (prelight.bones.size () / 12), GL_FALSE, prelight.bones.data ()
		);
	    }

	    glDisable (GL_CULL_FACE);
	},
	[this] () {
	    clearColor ();

	    glBindBuffer (GL_ELEMENT_ARRAY_BUFFER, this->m_puppetIndices);
	    DrawStats::elements (GL_TRIANGLES, this->m_puppetIndexCount, GL_UNSIGNED_SHORT, nullptr);
	},
	[pass] () {
	    for (const char* name : { "a_Position", "a_PositionC1", "a_TexCoord", "a_BlendWeights", "a_BlendIndices",
				      "a_Normal", "a_Tangent4", "a_LweShadowHeight" }) {
		if (const GLint location = glGetAttribLocation (pass->getProgramID (), name); location >= 0) {
		    glDisableVertexAttribArray (location);
		}
	    }
	}
    );
}

void CImage::uploadPuppetPrelightBuffers () {
    auto& prelight = this->m_puppetPrelight;
    const size_t vertexCount = this->m_puppetRawPositions.size () / 3;
    const auto upload = [] (GLuint& buffer, const void* data, size_t bytes, GLenum usage) {
	if (buffer == GL_NONE) {
	    glGenBuffers (1, &buffer);
	}

	glBindBuffer (GL_ARRAY_BUFFER, buffer);
	glBufferData (GL_ARRAY_BUFFER, static_cast<GLsizeiptr> (bytes), data, usage);
    };
    const auto& raw = this->m_puppetRawPositions;
    const auto& flat = prelight.auxPositions.size () == raw.size () ? prelight.auxPositions : raw;

    upload (prelight.bindPositions, raw.data (), raw.size () * sizeof (GLfloat), GL_STATIC_DRAW);
    upload (prelight.morphedPositions, raw.data (), raw.size () * sizeof (GLfloat), GL_DYNAMIC_DRAW);
    upload (prelight.flatPositions, flat.data (), flat.size () * sizeof (GLfloat), GL_STATIC_DRAW);

    if (prelight.normalData.size () == vertexCount * 3) {
	upload (
	    prelight.normals, prelight.normalData.data (), prelight.normalData.size () * sizeof (GLfloat),
	    GL_STATIC_DRAW
	);
    }

    if (prelight.tangentData.size () == vertexCount * 4) {
	upload (
	    prelight.tangents, prelight.tangentData.data (), prelight.tangentData.size () * sizeof (GLfloat),
	    GL_STATIC_DRAW
	);
    }

    std::vector<glm::uvec4> indices (vertexCount, glm::uvec4 (0));
    std::vector<glm::vec4> weights (vertexCount, glm::vec4 (0.0f));
    std::copy_n (
	this->m_puppetBlendIndices.begin (), std::min (vertexCount, this->m_puppetBlendIndices.size ()),
	indices.begin ()
    );
    std::copy_n (
	this->m_puppetBlendWeights.begin (), std::min (vertexCount, this->m_puppetBlendWeights.size ()),
	weights.begin ()
    );

    upload (prelight.blendIndices, indices.data (), indices.size () * sizeof (glm::uvec4), GL_STATIC_DRAW);
    upload (prelight.blendWeights, weights.data (), weights.size () * sizeof (glm::vec4), GL_STATIC_DRAW);
}

// a puppet with clipping records gets clippingmaskimage4 for its masks and its own
// material again with CLIPPINGUVS and CLIPPINGTARGET for what they clip
void CImage::setupPuppetClipping () {
    if (!this->m_puppetClipping.has_value () || this->m_puppetMeshPass == nullptr) {
	return;
    }

    const auto& project = this->getScene ().getScene ().project;
    const auto& records = this->m_puppetClipping->records;
    auto& overrides = this->m_materials.clippingOverrides;
    const auto fboProvider = std::make_shared<FBOProvider> (this);

    // the mesh pass's combos, WE adds the clipping ones
    overrides.push_back (
	std::make_unique<ImageEffectPassOverride> (ImageEffectPassOverride {
	    .id = -1,
	    .combos = this->m_materials.puppetVertexAlpha != nullptr ? this->m_materials.puppetVertexAlpha->combos
								     : this->puppetVertexAlphaCombos (),
	    .constants = {},
	    .textures = {},
	})
    );
    overrides.back ()->combos.insert_or_assign ("CLIPPINGUVS", 1);
    overrides.back ()->combos.insert_or_assign ("CLIPPINGTARGET", 1);
    this->m_puppetClipTargetPass = new CPass (
	*this, fboProvider, this->m_puppetMeshPass->getPass (), *overrides.back (), std::nullopt, std::nullopt
    );
    this->m_puppetClipTargetPass->setTexture (8, this->getScene ().requireAlphaMaskFrameBuffer (false));
    this->setupPuppetGeometryCallback (this->m_puppetClipTargetPass);

    ComboMap maskCombos = this->puppetVertexAlphaCombos ();
    const auto& imagePasses = this->getImage ().model->material->passes;

    if (!imagePasses.empty () && imagePasses.front ()->blending == BlendingMode_AlphaToCoverage) {
	Wallpapers::CScene::addBlendingCombos (
	    maskCombos, BlendingMode_AlphaToCoverage, this->getScene ().getLightingV1 ().clustered
	);
    }

    this->m_materials.clippingMask = MaterialParser::load (project, "materials/util/clippingmaskimage4.json");

    for (const auto& record : records) {
	overrides.push_back (
	    std::make_unique<ImageEffectPassOverride> (ImageEffectPassOverride {
		.id = -1,
		.combos = maskCombos,
		.constants = {},
		.textures = { { 1, record.mask } },
	    })
	);

	auto* pass = new CPass (
	    *this, fboProvider, **this->m_materials.clippingMask->passes.begin (), *overrides.back (), std::nullopt,
	    std::nullopt
	);
	pass->addUniform ("g_RenderVar0", &this->m_puppetClipRenderVar0);
	pass->setClearColor (&this->m_puppetClipClearColor);
	this->setupPuppetGeometryCallback (pass);
	this->m_puppetClipMaskPasses.push_back (pass);
    }

    if (std::ranges::none_of (records, [] (const PuppetClipping::Record& record) { return record.parent != -1; })) {
	return;
    }

    // nested masks: the intermediate goes through flattexture onto _rt_FullAlphaMask with identity matrices
    constexpr GLfloat positions[] = { -1.0f, -1.0f, 0.0f, 1.0f, -1.0f, 0.0f, -1.0f, 1.0f, 0.0f, 1.0f, 1.0f, 0.0f };
    constexpr GLfloat texcoords[] = { 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f };

    glGenBuffers (1, &this->m_puppetClipComposePosition);
    glBindBuffer (GL_ARRAY_BUFFER, this->m_puppetClipComposePosition);
    glBufferData (GL_ARRAY_BUFFER, sizeof (positions), positions, GL_STATIC_DRAW);
    glGenBuffers (1, &this->m_puppetClipComposeTexCoord);
    glBindBuffer (GL_ARRAY_BUFFER, this->m_puppetClipComposeTexCoord);
    glBufferData (GL_ARRAY_BUFFER, sizeof (texcoords), texcoords, GL_STATIC_DRAW);

    this->m_materials.clippingCompose = MaterialParser::load (project, "materials/util/flattexture.json");
    auto* compose = new CPass (
	*this, fboProvider, **this->m_materials.clippingCompose->passes.begin (), std::nullopt, std::nullopt,
	std::nullopt
    );
    compose->setDestination (this->getScene ().requireAlphaMaskFrameBuffer (false));
    compose->setInput (this->getScene ().requireAlphaMaskFrameBuffer (true));
    compose->setKeepDestination (true);
    compose->setModelViewProjectionMatrix (&this->m_puppetClipIdentity);
    compose->setModelViewProjectionMatrixInverse (&this->m_puppetClipIdentity);
    compose->setModelMatrix (&this->m_puppetClipIdentity);
    compose->setViewProjectionMatrix (&this->m_puppetClipIdentity);
    static const glm::mat3 identityNormal (1.0f);
    compose->setLightingTransform (&this->m_puppetClipIdentity, &identityNormal, &this->m_puppetClipIdentity);
    compose->setEffectTextureProjectionMatrix (&this->m_puppetClipIdentity, &this->m_puppetClipIdentity);
    // WE sets the renderer alpha to 1 for it
    compose->addUniform ("g_Alpha", &this->m_puppetClipComposeAlpha);
    compose->setGeometryCallback (
	[this, compose] () {
	    const GLuint program = compose->getProgramID ();

	    bindAttribute (glGetAttribLocation (program, "a_Position"), this->m_puppetClipComposePosition, 3);
	    bindAttribute (glGetAttribLocation (program, "a_TexCoord"), this->m_puppetClipComposeTexCoord, 2);
	},
	[] () {
	    // translucent with renderer flag 0x100: the source color becomes DEST_COLOR, alpha ONE/ONE,
	    // rgb written only, so the intermediate multiplies into the mask
	    GLboolean colorMask[4] = {};
	    glGetBooleanv (GL_COLOR_WRITEMASK, colorMask);
	    glEnable (GL_BLEND);
	    glBlendFuncSeparate (GL_DST_COLOR, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE);
	    glColorMask (true, true, true, false);
	    DrawStats::arrays (GL_TRIANGLE_STRIP, 0, 4);
	    glColorMask (colorMask[0], colorMask[1], colorMask[2], colorMask[3]);
	},
	[compose] () {
	    for (const char* name : { "a_Position", "a_TexCoord" }) {
		const GLint location = glGetAttribLocation (compose->getProgramID (), name);

		if (location >= 0) {
		    glDisableVertexAttribArray (location);
		}
	    }
	}
    );
    this->m_puppetClipComposePass = compose;
}

void CImage::loadPuppetBlendMesh (const std::vector<char>& data) {
    std::optional<PuppetBlendMesh> mesh;

    try {
	mesh = readPuppetBlendMesh (data);
    } catch (const std::exception& ex) {
	sLog.error ("Could not read the blend map mesh of ", *this->getImage ().model->puppet, ": ", ex.what ());
	return;
    }

    if (!mesh.has_value ()) {
	return;
    }

    const uint32_t stride = CMesh::vertexStride (mesh->format);

    if (stride == 0 || mesh->vertexBytes % stride != 0 || mesh->material.empty ()
	|| !CMesh::vertexComponentOffset (mesh->format, 0x1).has_value ()) {
	sLog.error (
	    "Ignoring the blend map mesh of ", *this->getImage ().model->puppet, ": vertex format ", mesh->format,
	    " doesn't match its data"
	);
	return;
    }

    glGenBuffers (1, &this->m_blendMap.vertices);
    glBindBuffer (GL_ARRAY_BUFFER, this->m_blendMap.vertices);
    glBufferData (GL_ARRAY_BUFFER, mesh->vertexBytes, data.data () + mesh->vertices, GL_STATIC_DRAW);
    glGenBuffers (1, &this->m_blendMap.indices);
    glBindBuffer (GL_ELEMENT_ARRAY_BUFFER, this->m_blendMap.indices);
    glBufferData (GL_ELEMENT_ARRAY_BUFFER, mesh->indexBytes, data.data () + mesh->indices, GL_STATIC_DRAW);

    this->m_blendMap.indexCount = static_cast<GLsizei> (mesh->indexBytes / sizeof (GLushort));
    this->m_blendMap.format = mesh->format;
    this->m_blendMap.stride = stride;
    // g_BlendMap rows from puppet +848
    this->m_blendMap.rows = std::min<uint32_t> (mesh->rows, this->m_rig.blendMap.size () / 4);
    this->m_blendMap.material = mesh->material;
}

// pass flags 0x10 LIGHTING / 0x8 REFLECTION
bool CImage::hasLitMaterial () const {
    const auto& materialPasses = this->getImage ().model->material->passes;

    if (materialPasses.empty ()) {
	return false;
    }

    const auto& combos = materialPasses.front ()->combos;
    const auto enabled = [&combos] (const char* name) {
	const auto combo = combos.find (name);
	return combo != combos.end () && combo->second != 0;
    };

    return enabled ("LIGHTING") || enabled ("REFLECTION");
}

// lit materials draw texture + flag 2 mesh into _rt_imageLayerAlbedo_<id>, else an offscreen layer's
// base draw puts the mesh over the texture. Never for layers drawn straight to the scene
void CImage::setBlendMapMatrices (Effects::CPass* pass, const glm::mat4* projection) {
    static const glm::mat3 identityNormal (1.0f);
    pass->setModelViewProjectionMatrix (projection);
    pass->setModelViewProjectionMatrixInverse (&this->m_puppetClipIdentity);
    pass->setModelMatrix (&this->m_puppetClipIdentity);
    pass->setViewProjectionMatrix (&this->m_puppetClipIdentity);
    pass->setLightingTransform (&this->m_puppetClipIdentity, &identityNormal, &this->m_puppetClipIdentity);
    pass->setEffectTextureProjectionMatrix (&this->m_puppetClipIdentity, &this->m_puppetClipIdentity);
}

void CImage::createBlendMapCopyPass (
    const std::shared_ptr<FBOProvider>& fboProvider, const std::shared_ptr<const TextureProvider>& texture
) {
    ComboMap copyCombos;

    if (texture->isAnimated () && this->materialUsesSpriteSheet ()) {
	copyCombos.emplace ("SPRITESHEET", 1);
    }

    const auto& copyConfig = *this->m_virtualPassess.emplace_back (
	std::make_unique<MaterialPass> (MaterialPass {
	    .blending = BlendingMode_Normal,
	    .cullmode = CullingMode_Disable,
	    .depthtest = DepthtestMode_Disabled,
	    .depthwrite = DepthwriteMode_Disabled,
	    .shader = "passthrough",
	    .textures = {},
	    .usertextures = {},
	    .combos = copyCombos,
	    .constants = {},
	})
    );

    auto* copy = new CPass (*this, fboProvider, copyConfig, std::nullopt, std::nullopt, std::nullopt);
    copy->setInput (texture);
    copy->setDestination (this->m_blendMap.albedo);
    this->setBlendMapMatrices (copy, &this->m_puppetClipIdentity);
    copy->setGeometryCallback (
	[this, copy] () {
	    const GLint position = glGetAttribLocation (copy->getProgramID (), "a_Position");
	    const GLint texCoord = glGetAttribLocation (copy->getProgramID (), "a_TexCoord");

	    glBindBuffer (GL_ARRAY_BUFFER, this->m_blendMap.quad);

	    if (position >= 0) {
		glEnableVertexAttribArray (position);
		glVertexAttribPointer (position, 3, GL_FLOAT, GL_FALSE, sizeof (GLfloat) * 5, nullptr);
	    }

	    if (texCoord >= 0) {
		glEnableVertexAttribArray (texCoord);
		glVertexAttribPointer (
		    texCoord, 2, GL_FLOAT, GL_FALSE, sizeof (GLfloat) * 5,
		    reinterpret_cast<const void*> (sizeof (GLfloat) * 3)
		);
	    }
	},
	[] () { DrawStats::arrays (GL_TRIANGLE_STRIP, 0, 4); },
	[copy] () {
	    for (const char* name : { "a_Position", "a_TexCoord" }) {
		if (const GLint location = glGetAttribLocation (copy->getProgramID (), name); location >= 0) {
		    glDisableVertexAttribArray (location);
		}
	    }
	}
    );
    this->m_blendMap.copyPass = copy;
}

void CImage::createBlendMapPass (
    const std::shared_ptr<FBOProvider>& fboProvider, const std::shared_ptr<const TextureProvider>& texture
) {
    this->m_materials.blendMapOverride = std::make_unique<ImageEffectPassOverride> (ImageEffectPassOverride {
	.id = -1,
	.combos = { { "BLENDROWCOUNT", static_cast<int> (this->m_blendMap.rows) } },
	.constants = {},
	.textures = {},
    });

    auto* pass = new CPass (
	*this, fboProvider, **this->m_materials.blendMap->passes.begin (), *this->m_materials.blendMapOverride,
	std::nullopt, std::nullopt
    );
    pass->setInput (texture);
    pass->setDestination (this->m_blendMap.albedo);
    pass->setKeepDestination (true);
    this->setBlendMapMatrices (pass, &this->m_blendMap.projection);
    pass->setGeometryCallback (
	[this, pass] () {
	    const GLuint program = pass->getProgramID ();
	    const auto stride = static_cast<GLsizei> (this->m_blendMap.stride);
	    const auto attribute = [&] (const char* name, uint32_t bit, GLint size, bool integer) {
		const GLint location = glGetAttribLocation (program, name);
		const auto offset = CMesh::vertexComponentOffset (this->m_blendMap.format, bit);

		if (location < 0) {
		    return;
		}

		if (!offset.has_value ()) {
		    glDisableVertexAttribArray (location);
		    return;
		}

		const auto* pointer = reinterpret_cast<const void*> (static_cast<uintptr_t> (*offset));
		glEnableVertexAttribArray (location);

		if (integer) {
		    glVertexAttribIPointer (location, size, GL_UNSIGNED_INT, stride, pointer);
		} else {
		    glVertexAttribPointer (location, size, GL_FLOAT, GL_FALSE, stride, pointer);
		}
	    };

	    glBindBuffer (GL_ARRAY_BUFFER, this->m_blendMap.vertices);
	    attribute ("a_Position", 0x1, 3, false);
	    attribute ("a_BlendIndices", 0x800000, 4, true);
	    attribute ("a_TexCoordVec4", 0x20, 4, false);

	    if (const GLint location = glGetUniformLocation (program, "g_BlendMap");
		location >= 0 && this->m_blendMap.rows > 0) {
		glUniform4fv (location, static_cast<GLsizei> (this->m_blendMap.rows), this->m_rig.blendMap.data ());
	    }
	},
	[this] () {
	    glBindBuffer (GL_ELEMENT_ARRAY_BUFFER, this->m_blendMap.indices);
	    DrawStats::elements (GL_TRIANGLES, this->m_blendMap.indexCount, GL_UNSIGNED_SHORT, nullptr);
	},
	[pass] () {
	    for (const char* name : { "a_Position", "a_BlendIndices", "a_TexCoordVec4" }) {
		if (const GLint location = glGetAttribLocation (pass->getProgramID (), name); location >= 0) {
		    glDisableVertexAttribArray (location);
		}
	    }
	}
    );
    this->m_blendMap.pass = pass;
}

void CImage::setupPuppetBlendMap (bool offscreen) {
    if (this->m_blendMap.indexCount == 0 || this->m_passes.empty () || this->m_texture == nullptr) {
	return;
    }

    if (!this->hasLitMaterial () && !offscreen) {
	return;
    }

    const auto& project = this->getScene ().getScene ().project;
    const auto fboProvider = std::make_shared<FBOProvider> (this);
    const auto& texture = this->m_texture;

    try {
	this->m_materials.blendMap = MaterialParser::load (project, this->m_blendMap.material);
    } catch (const std::exception& ex) {
	sLog.error ("Cannot load the blend map material ", this->m_blendMap.material, ": ", ex.what ());
	return;
    }

    if (this->m_materials.blendMap->passes.empty ()) {
	return;
    }

    this->m_blendMap.albedo = std::make_shared<CFBO> (
	"_rt_imageLayerAlbedo_" + std::to_string (this->getId ()), TextureFormat_ARGB8888, texture->getFlags (), 1.0f,
	texture->getRealWidth (), texture->getRealHeight (), static_cast<uint32_t> (texture->getResolution ()->x),
	static_cast<uint32_t> (texture->getResolution ()->y)
    );

    const glm::vec2 albedoSize (texture->getResolution ()->x, texture->getResolution ()->y);
    // mesh is in texture pixels, y up
    this->m_blendMap.projection = DepthRange::toClip (glm::ortho (0.0f, albedoSize.x, albedoSize.y, 0.0f, -1.0f, 1.0f));

    constexpr GLfloat quad[] = { -1.0f, -1.0f, 0.0f, 0.0f, 0.0f, 1.0f, -1.0f, 0.0f, 1.0f, 0.0f,
				 -1.0f, 1.0f,  0.0f, 0.0f, 1.0f, 1.0f, 1.0f,  0.0f, 1.0f, 1.0f };

    glGenBuffers (1, &this->m_blendMap.quad);
    glBindBuffer (GL_ARRAY_BUFFER, this->m_blendMap.quad);
    glBufferData (GL_ARRAY_BUFFER, sizeof (quad), quad, GL_STATIC_DRAW);

    this->createBlendMapCopyPass (fboProvider, texture);
    this->createBlendMapPass (fboProvider, texture);

    this->m_passes.front ()->setTexture (0, this->m_blendMap.albedo);

    if (this->m_puppetClipTargetPass != nullptr && this->m_puppetMeshPass == this->m_passes.front ()) {
	this->m_puppetClipTargetPass->setTexture (0, this->m_blendMap.albedo);
    }
}

void CImage::selectPuppetDraw (const int draw) {
    if (draw < 0 || !this->m_puppetClipping.has_value ()
	|| static_cast<size_t> (draw) >= this->m_puppetClipping->draws.size ()) {
	this->m_puppetDrawBuffer = this->m_puppetIndices;
	this->m_puppetDrawOffset = 0;
	this->m_puppetDrawCount = draw < 0 ? this->m_puppetIndexCount : 0;
	return;
    }

    const auto& range = this->m_puppetClipping->draws[draw];
    this->m_puppetDrawBuffer = this->m_puppetClipIndices;
    this->m_puppetDrawOffset = static_cast<GLsizei> (range.offset);
    this->m_puppetDrawCount = static_cast<GLsizei> (range.count);
}

void CImage::renderPuppetClipMask (
    const Effects::CPass& meshPass, const int record, const int draw, const bool intermediate
) {
    auto& scene = this->getScene ();
    auto* pass = this->m_puppetClipMaskPasses[record];
    const bool inverted = this->m_puppetClipping->records[record].flags & PuppetClipping::Inverted;

    pass->copyBindings (meshPass);
    pass->setDestination (scene.requireAlphaMaskFrameBuffer (intermediate));
    // a mesh going onto the scene may be drawn into a passthrough layer, the mask has to be laid out the same way
    pass->setFollowLayerTarget (meshPass.getDestination () == scene.getFBO ());
    pass->setKeepDestination (false);
    this->m_puppetClipClearColor = glm::vec4 (inverted ? 1.0f : 0.0f);
    this->m_puppetClipRenderVar0.x = inverted ? 1.0f : 0.0f;

    this->selectPuppetDraw (draw);
    DrawStats::clippingPass ();
    pass->render ();

    if (intermediate && this->m_puppetClipComposePass != nullptr) {
	this->m_puppetClipComposePass->render ();
    }
}

void CImage::renderPuppetClipped (Effects::CPass* meshPass) {
    const auto& commands = this->m_puppetClipping->commands;
    const auto& records = this->m_puppetClipping->records;
    auto* target = this->m_puppetClipTargetPass;
    int draw = 0;
    bool drawn = false;

    target->copyBindings (*meshPass);

    const auto drawMesh = [&] (Effects::CPass* pass, const int index) {
	this->selectPuppetDraw (index);
	this->m_puppetDrawKeep = drawn;
	pass->setKeepDestination (drawn);
	pass->render ();
	drawn = true;
    };

    const auto drawTargets = [&] (const int record, const int index) {
	target->setBlendingMode (
	    records[record].flags & PuppetClipping::Additive ? BlendingMode_Additive : BlendingMode_Translucent
	);
	drawMesh (target, index);
    };

    for (size_t i = 0; i < commands.size (); i++) {
	switch (commands[i]) {
	    case PuppetClipping::PlainDraw:
		drawMesh (meshPass, draw++);
		break;

	    case PuppetClipping::Mask:
		{
		    const int record = commands[++i];

		    if (static_cast<size_t> (record) < records.size ()) {
			this->renderPuppetClipMask (*meshPass, record, draw, false);
			drawTargets (record, draw + 1);
		    }

		    draw += 2;
		    break;
		}

	    case PuppetClipping::NestedMask:
		{
		    const int chain = commands[++i];

		    for (int link = 0; link < chain; link++) {
			const int parent = commands[++i];
			const int parentDraw = commands[++i];
			this->renderPuppetClipMask (*meshPass, parent, parentDraw, link != 0);
		    }

		    const int record = commands[++i];
		    this->renderPuppetClipMask (*meshPass, record, draw, true);
		    drawTargets (record, draw + 1);
		    draw += 2;
		    break;
		}

	    default:
		break;
	}
    }

    meshPass->setKeepDestination (false);
    this->m_puppetDrawKeep = false;
    this->selectPuppetDraw (-1);
}
