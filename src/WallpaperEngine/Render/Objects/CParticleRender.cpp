#include "CImage.h"
#include "CParticle.h"
#include "CParticleDetail.h"
#include "CText.h"
#include "WallpaperEngine/Render/DrawStats.h"
#include "WallpaperEngine/Render/Utils/NoiseUtils.h"

#include "WallpaperEngine/Logging/Log.h"

#include <GL/glew.h>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <ctime>

extern float g_Time;
extern float g_RealTime;

using namespace WallpaperEngine::Render::Objects;
using namespace WallpaperEngine::Render::Utils;
using namespace WallpaperEngine::Data::Model;
using namespace WallpaperEngine::Render::Objects::ParticleDetail;

void CParticle::setupPassCombos () {
    m_passOverride = std::make_unique<ImageEffectPassOverride> ();
    m_passOverride->combos["THICKFORMAT"] = 1;
    if (m_useRopeRenderer) {
	m_passOverride->shaderOverride = "genericropeparticle";
	// WE's renderer always defines GS_ENABLED (sub_140110630 sets renderer flag 8, sub_140162AC0 adds the define):
	// each segment is one point the geometry shader turns into a strip, curved with TRAILSUBDIVISION midpoints
	// (sub_1401D2340 cases 3 and 4)
	m_passOverride->combos["GS_ENABLED"] = 1;
	m_passOverride->combos["TRAILSUBDIVISION"] = m_ropeSubdivision;
	// the renderer's orientation (0 screen, 1 upright, 2 fixed) picks the shader's facing; the geometry shader
	// uses the eye direction only for 0 and g_OrientationForward otherwise (sub_1401D2340, both rope cases)
	m_passOverride->combos["ORIENTATION"] = m_particle.renderers.empty () ? 0 : m_particle.renderers[0].orientation;
    }
    if (m_spritesheetFrames > 0) {
	m_passOverride->combos["SPRITESHEET"] = 1;
	m_passOverride->combos["SPRITESHEETBLEND"] = (m_particle.flags & 2) == 0 && !m_randomFrame ? 1 : 0;
	if (const auto texture = getTexture ()) {
	    const glm::vec4* res = texture->getResolution ();
	    m_passOverride->combos["SPRITESHEETBLENDNPOT"] = res->z < res->x ? 1 : 0;
	}
    }
    if (m_useTrailRenderer) {
	m_passOverride->combos["TRAILRENDERER"] = 1;
    }
    if (m_useRopeRenderer && m_useTrailRenderer) {
	// sub_1401D2340 case 4. WE leaves THICKFORMAT off here and packs a single size and color per point, the
	// THICKFORMAT layout below repeats them as the end values, which the shader treats the same way
	if (m_ropeUVScrolling) {
	    m_passOverride->combos["TRAILSCROLLALPHA"] = 1;
	}
	if (m_trailFadeAlpha) {
	    m_passOverride->combos["TRAILFADEALPHA"] = 1;
	}
	if (m_trailFadeSize) {
	    m_passOverride->combos["TRAILFADESIZE"] = 1;
	}
    }
}

void CParticle::setupRefractCopy () {
    // REFRACT reads _rt_FullFrameBuffer while drawing into the scene FBO (undefined, black on NVIDIA), so a copy is
    // registered under that name and blitted before each render
    if (m_hasRefract) {
	auto sceneFBO = getScene ().getFBO ();
	auto w = static_cast<float> (sceneFBO->getRealWidth ());
	auto h = static_cast<float> (sceneFBO->getRealHeight ());
	m_refractFBO = m_passFBOProvider->create (
	    "_rt_FullFrameBuffer", TextureFormat_ARGB8888, TextureFlags_ClampUVs, 1.0f, { w, h }, { w, h }
	);
	getScene ().followOutputSize (m_refractFBO, 1);
    }
}

void CParticle::setupPass () {
    if (!m_particle.material || !m_particle.material->material || m_particle.material->material->passes.empty ()) {
	sLog.error ("No valid material for particle ", m_particle.name);
	return;
    }

    const auto& firstPass = **m_particle.material->material->passes.begin ();

    this->setupPassCombos ();

    // texture 0 is the particle texture, not the shader's util/white default
    m_passBinds = { { 0, "previous" } };

    auto refractIt = firstPass.combos.find ("REFRACT");
    m_hasRefract = refractIt != firstPass.combos.end () && refractIt->second != 0;

    m_passFBOProvider = std::make_shared<FBOProvider> (this);

    this->setupRefractCopy ();

    m_pass = new Effects::CPass (*this, m_passFBOProvider, firstPass, *m_passOverride, m_passBinds, std::nullopt);
    m_geometryStage = m_useRopeRenderer && m_pass->hasGeometryStage ();

    m_pass->setDestination (getScene ().getFBO ());
    m_pass->setInput (getTexture ());

    m_pass->setModelViewProjectionMatrix (&m_mvpMatrix);
    m_pass->setModelViewProjectionMatrixInverse (&m_mvpMatrixInverse);
    m_pass->setModelMatrix (&m_worldModelMatrix);
    m_pass->setViewProjectionMatrix (&m_viewProjectionMatrix);

    GLint prevVAO = 0;
    glGetIntegerv (GL_VERTEX_ARRAY_BINDING, &prevVAO);

    glGenVertexArrays (1, &m_vao);
    glGenBuffers (1, &m_vbo);
    glGenBuffers (1, &m_ebo);

    glBindVertexArray (m_vao);
    glBindBuffer (GL_ARRAY_BUFFER, m_vbo);
    glBindBuffer (GL_ELEMENT_ARRAY_BUFFER, m_ebo);

    const GLuint program = m_pass->getProgramID ();

    if (m_useRopeRenderer) {
	CParticle::setupRopeAttributes (program);
    } else {
	glBufferData (
	    GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr> (m_indices.size () * sizeof (uint32_t)), m_indices.data (),
	    GL_STATIC_DRAW
	);
	CParticle::setupSpriteAttributes (program);
    }

    glBindVertexArray (prevVAO);

    setupGeometryCallbacks ();
    setupParticleUniforms ();

    if (m_hasTrailPass) {
	this->setupTrailPass (firstPass);
    }
}

void CParticle::setupRopeAttributes (GLuint program) {
    // rope vertex: a_PositionVec4, a_TexCoordVec4, C1, C2, C3 (4 each), a_TexCoordC4 (2), a_Color (4) = 26 floats
    const GLsizei stride = sizeof (float) * ROPE_FLOATS_PER_VERTEX;
    const struct {
	const char* name;
	GLint size;
	size_t offset;
    } attributes[] = { { "a_PositionVec4", 4, 0 },    { "a_TexCoordVec4", 4, 4 },    { "a_TexCoordVec4C1", 4, 8 },
		       { "a_TexCoordVec4C2", 4, 12 }, { "a_TexCoordVec4C3", 4, 16 }, { "a_TexCoordC4", 2, 20 },
		       { "a_Color", 4, 22 } };

    for (const auto& attribute : attributes) {
	if (const GLint location = glGetAttribLocation (program, attribute.name); location >= 0) {
	    glEnableVertexAttribArray (location);
	    glVertexAttribPointer (
		location, attribute.size, GL_FLOAT, GL_FALSE, stride, (void*)(sizeof (float) * attribute.offset)
	    );
	}
    }
}

void CParticle::setupSpriteAttributes (GLuint program) {
    // sprite vertex: a_Position (3), a_TexCoordVec4 (4), a_Color (4), a_TexCoordVec4C1 (4), a_TexCoordC2 (2)
    const GLsizei stride = sizeof (float) * SPRITE_FLOATS_PER_VERTEX;
    const struct {
	const char* name;
	GLint size;
	size_t offset;
    } attributes[] = { { "a_Position", 3, 0 },
		       { "a_TexCoordVec4", 4, 3 },
		       { "a_Color", 4, 7 },
		       { "a_TexCoordVec4C1", 4, 11 },
		       { "a_TexCoordC2", 2, 15 } };

    for (const auto& attribute : attributes) {
	if (const GLint location = glGetAttribLocation (program, attribute.name); location >= 0) {
	    glEnableVertexAttribArray (location);
	    glVertexAttribPointer (
		location, attribute.size, GL_FLOAT, GL_FALSE, stride, (void*)(sizeof (float) * attribute.offset)
	    );
	}
    }
}

void CParticle::setupTrailPass (const MaterialPass& firstPass) {
    // the particle's override only ever carries combos and a shader name
    m_trailPassOverride = std::make_unique<ImageEffectPassOverride> ();
    m_trailPassOverride->combos = m_passOverride->combos;
    m_trailPassOverride->shaderOverride = m_passOverride->shaderOverride;
    m_trailPassOverride->combos["TRAILRENDERER"] = 1;

    m_trailPass
	= new Effects::CPass (*this, m_passFBOProvider, firstPass, *m_trailPassOverride, m_passBinds, std::nullopt);
    m_trailPass->setDestination (getScene ().getFBO ());
    m_trailPass->setInput (getTexture ());
    m_trailPass->setModelViewProjectionMatrix (&m_mvpMatrix);
    m_trailPass->setModelViewProjectionMatrixInverse (&m_mvpMatrixInverse);
    m_trailPass->setModelMatrix (&m_worldModelMatrix);
    m_trailPass->setViewProjectionMatrix (&m_viewProjectionMatrix);

    GLint prevVAO = 0;
    glGetIntegerv (GL_VERTEX_ARRAY_BINDING, &prevVAO);

    glGenVertexArrays (1, &m_trailVao);
    glBindVertexArray (m_trailVao);
    glBindBuffer (GL_ARRAY_BUFFER, m_vbo);
    glBindBuffer (GL_ELEMENT_ARRAY_BUFFER, m_ebo);
    CParticle::setupSpriteAttributes (m_trailPass->getProgramID ());
    glBindVertexArray (prevVAO);

    m_trailPass->setGeometryCallback (
	[this] () {
	    glGetIntegerv (GL_VERTEX_ARRAY_BINDING, &m_trailPrevVAO);
	    glBindVertexArray (m_trailVao);
	    glFrontFace (GL_CW);
	},
	[this] () { DrawStats::elements (GL_TRIANGLES, m_activeIndexCount, GL_UNSIGNED_INT, nullptr); },
	[this] () {
	    glFrontFace (GL_CCW);
	    glBindVertexArray (m_trailPrevVAO);
	}
    );

    this->addParticleUniforms (*m_trailPass, &m_trailRenderVar0);
}

void CParticle::setupGeometryCallbacks () {
    m_pass->setGeometryCallback (
	[this] () {
	    glGetIntegerv (GL_VERTEX_ARRAY_BINDING, &m_prevVAO);
	    glBindVertexArray (m_vao);
	    // WE has one rasterizer state for all objects (sub_140099050)
	    glFrontFace (GL_CW);
	},
	[this] () {
	    if (m_geometryStage) {
		DrawStats::arrays (GL_POINTS, 0, m_activeIndexCount);
	    } else {
		DrawStats::elements (GL_TRIANGLES, m_activeIndexCount, GL_UNSIGNED_INT, nullptr);
	    }
	},
	[this] () {
	    glFrontFace (GL_CCW);
	    glBindVertexArray (m_prevVAO);
	}
    );
}

void CParticle::setupParticleUniforms () { this->addParticleUniforms (*m_pass, &m_renderVar0); }

void CParticle::addParticleUniforms (Effects::CPass& pass, const glm::vec4* renderVar0) {
    pass.addUniform ("g_ModelMatrixInverse", &m_modelMatrixInverse);
    pass.addUniform ("g_OrientationUp", &m_orientationUp);
    pass.addUniform ("g_OrientationRight", &m_orientationRight);
    pass.addUniform ("g_OrientationForward", &m_orientationForward);
    pass.addUniform ("g_ViewUp", &m_viewUp);
    pass.addUniform ("g_ViewRight", &m_viewRight);
    pass.addUniform ("g_EyePosition", &m_eyePosition);
    pass.addUniform ("g_RenderVar0", renderVar0);
    pass.addUniform ("g_RenderVar1", &m_renderVar1);

    if (m_hasRefract) {
	pass.addUniform ("g_RefractAmount", &m_refractAmount);
    }
}

void CParticle::updateMatrices () {
    // g_ModelMatrix is WE's world matrix (lighting, fog, eye), m_modelMatrix adds the 2D scene space
    m_modelMatrixInverse = glm::inverse (m_worldModelMatrix);

    this->updateParticleViewProjection ();
    m_mvpMatrix = m_viewProjectionMatrix * m_modelMatrix;
    m_mvpMatrixInverse = glm::inverse (m_mvpMatrix);

    this->updateOrientation ();

    // g_ViewRight / g_ViewUp (uniforms 0x1B / 0x1C, sub_1400D8300) are renderer +364 / +376: rows 0 and 1 of the view,
    // the camera's right and up in the world (sub_14017FA70 0x1401801a0)
    m_viewRight = glm::vec3 (1.0f, 0.0f, 0.0f);
    m_viewUp = glm::vec3 (0.0f, 1.0f, 0.0f);

    if (const auto& camera = getScene ().getCamera (); camera.isPerspective ()) {
	const glm::mat4& view = camera.getView ();
	m_viewRight = glm::vec3 (view[0][0], view[1][0], view[2][0]);
	m_viewUp = glm::vec3 (view[0][1], view[1][1], view[2][1]);
    }

    this->updateParticleRenderVars ();
}

void CParticle::updateOrientation () {
    // sub_1402298B0: the camera's forward and up (renderer +352 / +376, -row 2 and row 1 of the view), the
    // system's world matrix as WE has it (local axes in its rows, so "v * M" is W * v here and "M * v" is
    // transpose (W) * v), forward and up worked out in the world and taken into the system's own frame
    const auto& camera = getScene ().getCamera ();
    glm::vec3 cameraForward (0.0f, 0.0f, -1.0f);
    glm::vec3 cameraUp (0.0f, 1.0f, 0.0f);

    if (camera.isPerspective ()) {
	const glm::mat4& view = camera.getView ();
	cameraForward = -glm::vec3 (view[0][2], view[1][2], view[2][2]);
	cameraUp = glm::vec3 (view[0][1], view[1][1], view[2][1]);
    }

    static const ParticleRenderer screen {};
    const ParticleRenderer& renderer = m_particle.renderers.empty () ? screen : m_particle.renderers[0];
    const glm::mat3 world (m_worldModelMatrix);
    glm::vec3 forward;
    glm::vec3 up;

    switch (renderer.orientation) {
	case 1:
	    {
		// upright: up along the axis, facing the camera around it
		up = renderer.orientationFlag ? glm::vec3 (0.0f, 1.0f, 0.0f) : world * renderer.axis;
		const glm::vec3 right = glm::cross (cameraForward, up);
		forward = glm::cross (right, up);
		break;
	    }
	case 2:
	    // fixed: the axis as forward, in the system's frame unless flags & 1
	    forward = renderer.orientationFlag ? renderer.axis : world * renderer.axis;
	    up = renderer.orientationFlag ? renderer.axisUp : world * renderer.axisUp;
	    break;
	default:
	    // screen: facing the camera, up the system's y axis (or the camera's up) made perpendicular to it
	    forward = -cameraForward;
	    up = renderer.orientationFlag ? cameraUp : world[1];
	    up -= forward * glm::dot (forward, up);
	    break;
    }

    forward = glm::transpose (world) * forward;
    up = glm::transpose (world) * up;

    m_orientationForward = glm::normalize (forward);
    m_orientationRight = glm::normalize (glm::cross (up, forward));
    m_orientationUp = glm::normalize (up);
}

void CParticle::updateParticleViewProjection () {
    const auto& camera = getScene ().getCamera ();

    if (camera.isPerspective ()) {
	m_viewProjectionMatrix = camera.getPerspective () * camera.getView ();
	m_eyePosition = camera.getEye ();
    } else {
	// particle file flags 4 (sub_1402366F0) and the object's "perspective" (sub_1402222A0) both switch to the
	// perspective layer camera (sub_1401E5B60)
	const bool perspective = (m_particle.flags & 4) != 0 || m_particle.perspective->value->getBool ();
	m_viewProjectionMatrix
	    = perspective ? camera.getPerspectiveLayerViewProjection () : camera.getProjection () * camera.getLookAt ();
	// g_EyePosition is the renderer eye like for every other pass, in 2D scenes 2000 units out over the scene
	// center plus the camera (end of sub_1401891A0). The trail shader's ComputeParticleTrailTangents crosses the
	// eye direction with the velocity, LIGHTING takes it as the sprite's normal
	m_eyePosition = getScene ().getFog ().eyeWorld;
    }
}

void CParticle::updateParticleRenderVars () {
    if (m_useRopeRenderer && m_useTrailRenderer) {
	// sub_1402366F0 renderer type 4: z is how far the history timer got, w the segment count the UVs span
	const auto segments = static_cast<float> (m_ropeSegments);
	const float timeOffset = 1.0f - std::max (m_trailTimer, 0.0f) / m_trailInterval;
	m_renderVar0 = m_ropeUVScrolling
	    ? glm::vec4 (segments - 1.0f, 0.0f, timeOffset, (segments - 1.0f) / this->ropeUVScale ())
	    : glm::vec4 (0.0f, 0.0f, timeOffset, segments - 0.5f);
    } else {
	m_renderVar0 = glm::vec4 (m_trailLength, m_trailMaxLength, m_trailMinLength, 0.0f);
    }

    m_trailRenderVar0 = glm::vec4 (m_extraTrailLength, m_extraTrailMaxLength, m_extraTrailMinLength, 0.0f);

    if (m_spritesheetFrames > 0) {
	const auto texture = getTexture ();
	const auto& frame = *texture->getFrames ().front ();
	const float frameWidth = frame.width1 / static_cast<float> (texture->getTextureWidth (frame.frameNumber));
	const float frameHeight = frame.height1 / static_cast<float> (texture->getTextureHeight (frame.frameNumber));
	const glm::vec4* res = texture->getResolution ();
	m_renderVar1 = glm::vec4 (
	    frameWidth, frameHeight, static_cast<float> (m_spritesheetFrames),
	    res->y / res->x * (frameHeight / frameWidth)
	);
    } else {
	float textureRatio = 1.0f;
	if (const auto texture = getTexture ()) {
	    auto w = static_cast<float> (texture->getRealWidth ());
	    auto h = static_cast<float> (texture->getRealHeight ());
	    if (w > 0.0f) {
		textureRatio = h / w;
	    }
	}
	m_renderVar1 = glm::vec4 (0.0f, 0.0f, 0.0f, textureRatio);
    }
}

void CParticle::renderSprites () {
    if (m_particleCount == 0 || m_pass == nullptr) {
	return;
    }

    uint32_t aliveCount = 0;
    for (uint32_t i = 0; i < m_particleCount; i++) {
	if (m_particles[i].alive) {
	    aliveCount++;
	}
    }

    if (aliveCount == 0) {
	return;
    }

    // a_Position, a_TexCoordVec4 (uv, rotZ, size), a_Color, a_TexCoordVec4C1 (velocity, lifetime), a_TexCoordC2 (rotX,
    // rotY)
    uint32_t vertexIndex = 0;
    uint32_t indexOffset = 0;

    for (uint32_t i = 0; i < m_particleCount; i++) {
	const auto& p = m_particles[i];
	if (!p.alive) {
	    continue;
	}

	if (!std::isfinite (p.position.x) || !std::isfinite (p.position.y) || !std::isfinite (p.position.z)
	    || !std::isfinite (p.size) || p.size <= 0.0f || p.size > 10000.0f) {
	    continue;
	}

	// the CPU frame encoded as the lifetime ComputeSpriteFrame expects: floor(frac(lifetime) * frames), blend
	// frac(lifetime * frames)
	float lifetime = p.getLifetimePos ();

	if (m_spritesheetFrames > 0 && p.frame >= 0.0f) {
	    if (m_randomFrame) {
		// frame center, away from float edges
		lifetime = (p.frame + 0.5f) / static_cast<float> (m_spritesheetFrames);
	    } else {
		lifetime = p.frame / static_cast<float> (m_spritesheetFrames);
	    }
	}

	const glm::vec3& position = p.position;
	const glm::vec3& velocity = p.velocity;

	auto addVertex = [&] (float u, float v) {
	    const uint32_t base = vertexIndex * SPRITE_FLOATS_PER_VERTEX;
	    m_vertices[base + 0] = position.x;
	    m_vertices[base + 1] = position.y;
	    m_vertices[base + 2] = position.z;
	    m_vertices[base + 3] = u;
	    m_vertices[base + 4] = v;
	    m_vertices[base + 5] = p.rotation.z;
	    m_vertices[base + 6] = p.size;
	    m_vertices[base + 7] = p.color.r;
	    m_vertices[base + 8] = p.color.g;
	    m_vertices[base + 9] = p.color.b;
	    m_vertices[base + 10] = p.alpha;
	    m_vertices[base + 11] = velocity.x;
	    m_vertices[base + 12] = velocity.y;
	    m_vertices[base + 13] = velocity.z;
	    m_vertices[base + 14] = lifetime;
	    m_vertices[base + 15] = p.rotation.x;
	    m_vertices[base + 16] = p.rotation.y;
	    vertexIndex++;
	};

	addVertex (0.0f, 1.0f);
	addVertex (1.0f, 1.0f);
	addVertex (1.0f, 0.0f);
	addVertex (0.0f, 0.0f);

	// the indices of the packed quads are in the element buffer already
	indexOffset += 6;
    }

    m_activeIndexCount = static_cast<GLsizei> (indexOffset);
    if (m_activeIndexCount == 0) {
	return;
    }

#if !NDEBUG
    std::string str = "Particles ";
    str += this->getParticle ().name + " (" + std::to_string (this->getId ()) + ", " + this->getParticle ().particleFile
	+ ")";
    glPushDebugGroup (GL_DEBUG_SOURCE_APPLICATION, 0, -1, str.c_str ());
#endif

    glBindBuffer (GL_ARRAY_BUFFER, m_vbo);
    glBufferData (
	GL_ARRAY_BUFFER, static_cast<GLsizeiptr> (vertexIndex * SPRITE_FLOATS_PER_VERTEX * sizeof (float)),
	m_vertices.data (), GL_DYNAMIC_DRAW
    );

    updateMatrices ();

    // trail tangents have a z component that pushes 2D quads past the ortho near plane, clamp depth instead of clipping
    glEnable (GL_DEPTH_CLAMP);

    m_pass->render ();

    if (m_trailPass != nullptr) {
	m_trailPass->render ();
    }

    glDisable (GL_DEPTH_CLAMP);

#if !NDEBUG
    glPopDebugGroup ();
#endif
}

float CParticle::ropeUVScale () const { return m_ropeUVScale != 0.0f ? m_ropeUVScale : 1.0f; }

void CParticle::copyRefractSource () const {
    if (!m_hasRefract || !m_refractFBO) {
	return;
    }

    // WE resolves the bound target into _rt_FullFrameBuffer (sub_1402366F0 -> sub_1400D3310); under a passthrough layer
    // that's its buffer, which only copies at the window's size (same color format, sub_1400D2A20), otherwise the
    // texture keeps the scene from before the layer, our scene buffer
    std::shared_ptr<const CFBO> source = getScene ().getFBO ();

    if (const auto* layer = getScene ().getLayerTarget (); layer != nullptr) {
	const glm::ivec2 layerSize { std::max (layer->fbo->getRealWidth (), 4u),
				     std::max (layer->fbo->getRealHeight (), 4u) };
	const glm::ivec2 outputSize = glm::max (getScene ().getOutputSize (), glm::ivec2 (2));

	if (layerSize == outputSize) {
	    source = layer->fbo;
	}
    }

    if (source == getScene ().getFBO ()) {
	getScene ().resolveMultisample ();
    }

    const auto sw = static_cast<GLint> (source->getRealWidth ());
    const auto sh = static_cast<GLint> (source->getRealHeight ());
    const auto dw = static_cast<GLint> (m_refractFBO->getRealWidth ());
    const auto dh = static_cast<GLint> (m_refractFBO->getRealHeight ());

    // our copy is scene sized, the shader samples it with normalized coordinates only
    DrawStats::bindFramebuffer (GL_READ_FRAMEBUFFER, source->getFramebuffer ());
    DrawStats::bindFramebuffer (GL_DRAW_FRAMEBUFFER, m_refractFBO->getFramebuffer ());
    DrawStats::blit (0, 0, sw, sh, 0, 0, dw, dh, GL_COLOR_BUFFER_BIT, sw == dw && sh == dh ? GL_NEAREST : GL_LINEAR);
}

void CParticle::buildRopeTrail (uint32_t& vertexIndex, uint32_t& indexOffset) {
    // sub_1402308A0, the ropetrail vertex build without a geometry shader: every particle gets one strip through
    // its position and its history, a quad per segment whether that history is filled yet or not
    const int segments = m_ropeSegments;
    const float uvScaleInverse = 1.0f / this->ropeUVScale ();

    for (uint32_t i = 0; i < m_particleCount; i++) {
	const auto& p = m_particles[i];
	const glm::vec3* history = m_trailHistory.data () + static_cast<size_t> (i) * segments;
	const auto point = [&] (int index) -> const glm::vec3& { return index == 0 ? p.position : history[index - 1]; };
	const glm::vec4 color (p.color, p.alpha);
	const float trailLength = static_cast<float> (m_trailCount[i]) * uvScaleInverse;
	const auto scroll = static_cast<float> (m_trailScroll[i]);

	for (int k = 0; k < segments; k++) {
	    const glm::vec3& start = point (k);
	    const glm::vec3& end = point (k + 1);
	    const glm::vec3& before = point (std::max (k - 1, 0));
	    const glm::vec3& after = point (std::min (k + 2, segments));
	    // with uvscrolling the length slot carries the segment index and positions move back with every push
	    const float lengthSlot = m_ropeUVScrolling ? static_cast<float> (k) : trailLength;
	    const float position = m_ropeUVScrolling ? static_cast<float> (k) - scroll : static_cast<float> (k);

	    // sub_1402308A0 with a geometry shader: the same record once per segment, without the corner
	    if (m_geometryStage) {
		float* v = &m_vertices[static_cast<size_t> (vertexIndex++) * ROPE_FLOATS_PER_VERTEX];
		const float values[ROPE_FLOATS_PER_VERTEX] = {
		    start.x,  start.y,  start.z,  p.size,  end.x,   end.y,   end.z,   lengthSlot, before.x,
		    before.y, before.z, position, after.x, after.y, after.z, p.size,  color.r,    color.g,
		    color.b,  color.a,  0.0f,     0.0f,    color.r, color.g, color.b, color.a,
		};
		std::copy (std::begin (values), std::end (values), v);
		continue;
	    }

	    const uint32_t baseVertex = vertexIndex;
	    for (const glm::vec2 uv :
		 { glm::vec2 (0.0f, 0.0f), glm::vec2 (1.0f, 0.0f), glm::vec2 (1.0f, 1.0f), glm::vec2 (0.0f, 1.0f) }) {
		float* v = &m_vertices[static_cast<size_t> (vertexIndex++) * ROPE_FLOATS_PER_VERTEX];
		const float values[ROPE_FLOATS_PER_VERTEX] = {
		    start.x,  start.y,  start.z,  p.size,  end.x,   end.y,   end.z,   lengthSlot, before.x,
		    before.y, before.z, position, after.x, after.y, after.z, p.size,  color.r,    color.g,
		    color.b,  color.a,  uv.x,     uv.y,    color.r, color.g, color.b, color.a,
		};
		std::copy (std::begin (values), std::end (values), v);
	    }

	    for (const uint32_t corner : { 0u, 1u, 2u, 2u, 3u, 0u }) {
		m_indices[indexOffset++] = baseVertex + corner;
	    }
	}
    }
}

void CParticle::buildRopeSegments (uint32_t& vertexIndex, uint32_t& indexOffset) {
    // sub_1402308A0: a record per neighbouring pair with their neighbours as control points, UV length count / uvscale.
    // 2.8.42 zeroes the uvscrolling/uvsmoothing rate, scrolling gives -1 / uvscale shifted by dead particles
    const uint32_t count = m_particleCount;
    const float lengthSlot = (m_ropeUVScrolling ? -1.0f : static_cast<float> (count)) / this->ropeUVScale ();
    const float positionOffset = m_ropeUVScrolling ? static_cast<float> (m_ropeDeaths) : 0.0f;
    // a single segment: position 0, length the plain count
    const bool single = count <= 2;
    const auto position = [this, count] (uint32_t index) { return m_particles[std::min (index, count - 1)].position; };

    for (uint32_t k = 0; k + 1 < count; k++) {
	const auto& first = m_particles[k];
	const auto& second = m_particles[k + 1];
	const glm::vec3 start = position (k);
	const glm::vec3 end = position (k + 1);
	const glm::vec3 before = position (k == 0 ? 0 : k - 1);
	const glm::vec3 after = position (k + 2);

	const float segmentLength = single && m_geometryStage ? static_cast<float> (count) : lengthSlot;
	const float segmentPosition = single ? 0.0f : static_cast<float> (k) + positionOffset;

	const auto write = [&] (const glm::vec2& corner) {
	    float* v = &m_vertices[static_cast<size_t> (vertexIndex++) * ROPE_FLOATS_PER_VERTEX];
	    const float values[ROPE_FLOATS_PER_VERTEX] = {
		start.x,       start.y,       start.z,        first.size,     end.x,           end.y,        end.z,
		segmentLength, before.x,      before.y,       before.z,       segmentPosition, after.x,      after.y,
		after.z,       second.size,   second.color.r, second.color.g, second.color.b,  second.alpha, corner.x,
		corner.y,      first.color.r, first.color.g,  first.color.b,  first.alpha,
	    };
	    std::copy (std::begin (values), std::end (values), v);
	};

	if (m_geometryStage) {
	    write (glm::vec2 (0.0f));
	    continue;
	}

	const uint32_t baseVertex = vertexIndex;
	for (const glm::vec2 corner :
	     { glm::vec2 (0.0f, 0.0f), glm::vec2 (1.0f, 0.0f), glm::vec2 (1.0f, 1.0f), glm::vec2 (0.0f, 1.0f) }) {
	    write (corner);
	}
	for (const uint32_t corner : { 0u, 1u, 2u, 2u, 3u, 0u }) {
	    m_indices[indexOffset++] = baseVertex + corner;
	}
    }
}

void CParticle::renderRope () {
    if (m_pass == nullptr || m_particleCount < (m_useTrailRenderer ? 1u : 2u)) {
	return;
    }

    uint32_t vertexIndex = 0;
    uint32_t indexOffset = 0;

    if (m_useTrailRenderer) {
	this->buildRopeTrail (vertexIndex, indexOffset);
    } else {
	this->buildRopeSegments (vertexIndex, indexOffset);
    }

    m_activeIndexCount = static_cast<GLsizei> (m_geometryStage ? vertexIndex : indexOffset);
    if (m_activeIndexCount == 0) {
	return;
    }

#if !NDEBUG
    std::string str = "Rope particles ";
    str += this->getParticle ().name + " (" + std::to_string (this->getId ()) + ", " + this->getParticle ().particleFile
	+ ")";
    glPushDebugGroup (GL_DEBUG_SOURCE_APPLICATION, 0, -1, str.c_str ());
#endif

    glBindBuffer (GL_ARRAY_BUFFER, m_vbo);
    glBufferData (
	GL_ARRAY_BUFFER, static_cast<GLsizeiptr> (vertexIndex * ROPE_FLOATS_PER_VERTEX * sizeof (float)),
	m_vertices.data (), GL_DYNAMIC_DRAW
    );

    glBindBuffer (GL_ELEMENT_ARRAY_BUFFER, m_ebo);
    glBufferData (
	GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr> (indexOffset * sizeof (uint32_t)), m_indices.data (),
	GL_DYNAMIC_DRAW
    );

    updateMatrices ();

    glEnable (GL_DEPTH_CLAMP);
    m_pass->render ();
    glDisable (GL_DEPTH_CLAMP);

#if !NDEBUG
    glPopDebugGroup ();
#endif
}
