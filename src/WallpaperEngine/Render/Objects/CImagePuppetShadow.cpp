#include "CImage.h"
#include "CImageDetail.h"

#include <algorithm>
#include <cmath>

#include "WallpaperEngine/Data/Model/Material.h"
#include "WallpaperEngine/Data/Model/Model.h"
#include "WallpaperEngine/Data/Model/Object.h"
#include "WallpaperEngine/Data/Model/UserSetting.h"
#include "WallpaperEngine/Render/DrawStats.h"
#include "WallpaperEngine/Render/Objects/CMesh.h"
#include "WallpaperEngine/Render/Wallpapers/CScene.h"

extern double g_Time;

using namespace WallpaperEngine::Render::Objects;
using namespace WallpaperEngine::Render::Objects::ImageDetail;

namespace {
constexpr uint32_t FORMAT_PUPPET_SHADOW = 0x4000000;
}

// WE 2.9: a skinned puppet with its MDLS bone orders, a texture and the genericimage4 shader, not fullscreen,
// passthrough or a project layer, without clipping masks or a blend map mesh
bool CImage::puppetShadowEligible () const {
    const auto& model = *this->getImage ().model;

    if (!this->m_hasPuppetMesh || this->m_rig.bones.empty () || model.fullscreen || model.passthrough
	|| model.projectlayer || this->getTexture () == nullptr) {
	return false;
    }

    if (this->m_puppetClipping.has_value () && !this->m_puppetClipping->records.empty ()) {
	return false;
    }

    if (this->m_blendMap.vertices != GL_NONE) {
	return false;
    }

    if (this->m_rig.boneDrawOrder.size () != this->m_rig.bones.size ()
	&& this->m_rig.boneHitOrder.size () != this->m_rig.bones.size ()) {
	return false;
    }

    const auto& passes = model.material->passes;
    return !passes.empty () && passes.front ()->shader == "genericimage4";
}

bool CImage::castsPuppetShadow () const {
    return this->getImage ().renderable.castShadow->value->getBool () && this->puppetShadowEligible ();
}

bool CImage::puppetVirtualDepth () const {
    return this->castsPuppetShadow () && this->getImage ().puppetShadowDepth->value->getFloat () > 0.0f
	&& (this->m_puppetMeshFormat & FORMAT_PUPPET_SHADOW) != 0
	&& this->m_rig.boneDrawOrder.size () == this->m_rig.bones.size ()
	&& this->m_puppetShadowData.size () == this->m_puppetRawPositions.size () / 3 * 2;
}

void CImage::updatePuppetShadow () {
    if (this->m_puppetShadowTime == g_Time) {
	return;
    }

    this->m_puppetShadowTime = g_Time;

    const auto& positions
	= !this->m_puppetSkinnedPositions.empty () ? this->m_puppetSkinnedPositions : this->m_puppetRawPositions;
    const size_t vertexCount = positions.size () / 3;

    this->m_puppetShadowPositionData = positions;
    this->m_puppetShadowHeightData.assign (vertexCount, 0.0f);

    if (this->puppetVirtualDepth ()) {
	// g_PuppetShadowHeightScale: the smaller model side times puppetshadowdepth in 0..1
	const glm::vec2 side = this->puppetModelSize ();
	const float depth = std::clamp (this->getImage ().puppetShadowDepth->value->getFloat (), 0.0f, 1.0f);
	const std::vector<float> heights = this->m_rig.boneShadowHeights ();

	this->m_puppetShadowHeightScale = std::min (std::abs (side.x), std::abs (side.y)) * depth;

	for (size_t vertex = 0; vertex < vertexCount; vertex++) {
	    const float boneValue = this->m_puppetShadowData[vertex * 2];
	    const auto bone = boneValue > 0.0f ? static_cast<size_t> (boneValue) : 0;
	    const float boneHeight = bone < heights.size () ? heights[bone] : 0.0f;
	    const float height
		= (boneHeight + this->m_puppetShadowData[vertex * 2 + 1]) * this->m_puppetShadowHeightScale;

	    this->m_puppetShadowHeightData[vertex] = height;
	    this->m_puppetShadowPositionData[vertex * 3 + 2] += height;
	}
    } else {
	this->m_puppetShadowHeightScale = 0.0f;
    }

    // only the virtual depth's shader reads the heights
    if (this->m_puppetShadowHeightScale > 0.0f || this->m_puppetShadowHeight.id != GL_NONE) {
	uploadDynamic (this->m_puppetShadowHeight, this->m_puppetShadowHeightData);
    }

    uploadDynamic (this->m_puppetShadowPosition, this->m_puppetShadowPositionData);
}

glm::vec2 CImage::puppetModelSize () const {
    const auto& model = *this->getImage ().model;

    return model.width.has_value () && model.height.has_value ()
	? glm::vec2 (static_cast<float> (*model.width), static_cast<float> (*model.height))
	: this->m_size;
}

PuppetCasterLocations CImage::puppetCasterLocations (const GLuint program) {
    const auto attribute = [program] (const char* name) { return glGetAttribLocation (program, name); };
    const auto uniform = [program] (const char* name) { return glGetUniformLocation (program, name); };

    return { .position = attribute ("a_Position"),
	     .texCoord = attribute ("a_TexCoord"),
	     .vertexAlpha = attribute ("a_LweVertexAlpha"),
	     .meshAttributes = { attribute ("a_Normal"), attribute ("a_BlendIndices"), attribute ("a_BlendWeights") },
	     .meshSwitches = { uniform ("u_Skinning"), uniform ("u_Morphing"), uniform ("u_Foliage"),
			       uniform ("u_WriteNormal"), uniform ("u_SpriteQuad"), uniform ("u_Billboard") },
	     .modelViewProjection = uniform ("u_ModelViewProjection"),
	     .alphaTest = uniform ("u_AlphaTest"),
	     .alphaScale = uniform ("u_AlphaScale") };
}

void CImage::renderPuppetShadowCaster (
    const PuppetCasterLocations& at, const glm::mat4& viewProjection, const glm::mat4& direct3D
) {
    if (this->m_puppetDrawCount <= 0) {
	return;
    }

    // a perspective scene skips shadow viewports that have the sphere around the model's rectangle (centre at the
    // layer's origin) outside a plane, an orthographic one draws into every viewport
    if (this->getScene ().getCamera ().isPerspective ()) {
	const glm::mat4 world = this->worldMatrix ();
	const float radius = glm::length (glm::vec3 (world * glm::vec4 (this->puppetModelSize () * 0.5f, 0.0f, 0.0f)));

	if (CMesh::sphereOutsideFrustum (direct3D, glm::vec3 (world[3]), radius)) {
	    return;
	}
    }

    // WE skins on the GPU with this frame's bones, the shadow pass runs before the layer's draw
    this->updatePuppetSkinning ();
    this->updatePuppetShadow ();

    if (this->m_puppetShadowVAO == GL_NONE) {
	glGenVertexArrays (1, &this->m_puppetShadowVAO);
    }

    glBindVertexArray (this->m_puppetShadowVAO);
    bindAttribute (at.position, this->m_puppetShadowPosition.id, 3);
    bindAttribute (at.texCoord, this->m_puppetTexCoord, 2);

    for (const GLint location : at.meshAttributes) {
	if (location >= 0) {
	    glDisableVertexAttribArray (location);
	}
    }

    if (const GLint location = at.vertexAlpha; location >= 0) {
	if (this->m_puppetVertexAlpha && this->m_puppetVertexAlphaWeights.id != GL_NONE) {
	    glBindBuffer (GL_ARRAY_BUFFER, this->m_puppetVertexAlphaWeights.id);
	    glEnableVertexAttribArray (location);
	    glVertexAttribPointer (location, 1, GL_FLOAT, GL_FALSE, sizeof (GLfloat) * 4, nullptr);
	} else {
	    glDisableVertexAttribArray (location);
	    glVertexAttrib1f (location, 1.0f);
	}
    }

    for (const GLint location : at.meshSwitches) {
	glUniform1i (location, 0);
    }

    glUniform1i (at.alphaTest, 2);
    glUniform1f (at.alphaScale, this->getColor4 ().a);

    const glm::mat4 matrix = viewProjection * this->worldMatrix ();
    glUniformMatrix4fv (at.modelViewProjection, 1, GL_FALSE, &matrix[0][0]);

    glActiveTexture (GL_TEXTURE0);
    glBindTexture (GL_TEXTURE_2D, this->getTexture ()->getTextureID (0));

    glBindBuffer (GL_ELEMENT_ARRAY_BUFFER, this->m_puppetDrawBuffer);
    DrawStats::elements (
	GL_TRIANGLES, this->m_puppetDrawCount, GL_UNSIGNED_SHORT,
	reinterpret_cast<const void*> (static_cast<uintptr_t> (this->m_puppetDrawOffset) * sizeof (GLushort))
    );
}
