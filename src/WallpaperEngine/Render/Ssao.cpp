#include "Ssao.h"
#include "WallpaperEngine/Application/ApplicationContext.h"
#include "WallpaperEngine/Application/WallpaperApplication.h"
#include "WallpaperEngine/Render/DepthRange.h"
#include "WallpaperEngine/Render/DepthResolve.h"
#include "WallpaperEngine/Render/DrawStats.h"
#include "WallpaperEngine/Render/GlStateScope.h"
#include "WallpaperEngine/Render/Helpers/ShaderCompile.h"
#include "WallpaperEngine/Render/RenderContext.h"
#include "WallpaperEngine/Render/ShadowMapping.h"
#include "WallpaperEngine/Render/Wallpapers/CScene.h"

#include <algorithm>
#include <cmath>
#include <string>

using namespace WallpaperEngine::Render;

namespace {
// the HLSL dialect ssao.frag is written in, as GLSL (the GLSL branches of the shader, GL's bottom up texture space)
const char* kDialect = R"(#version 330
#define GLSL 1
#define HLSL 0
#define frac fract
#define atan2 atan
#define texSample2D texture
#define texSample2DLod textureLod
#define CAST2(x) vec2(x)
#define CAST3(x) vec3(x)
#define CAST4(x) vec4(x)
#define saturate(x) clamp(x, 0.0, 1.0)
#define varying in
out vec4 lweFragColor;
#define gl_FragColor lweFragColor
)";

}

Ssao::Ssao (Wallpapers::CScene& scene) :
    m_scene (scene), m_quality (scene.getContext ().getApp ().getContext ().settings.general.ssaoQuality) {
    // WE: ssao level (renderer +478) 2 and up, not for orthographic scenes (render flags 0x500)
    if (this->m_quality < 2 || !scene.getCamera ().isPerspective ()) {
	return;
    }

    try {
	this->m_active
	    = scene.getScene ().project.assetLocator->fragmentShader ("ssao").find ("CalculateAmbientVisibility")
	    != std::string::npos;
    } catch (const std::exception&) {
	this->m_active = false;
    }
}

Ssao::~Ssao () {
    this->release ();

    for (const GLuint program : { this->m_aoProgram, this->m_blurProgram }) {
	if (program != GL_NONE) {
	    glDeleteProgram (program);
	}
    }

    if (this->m_vao != GL_NONE) {
	glDeleteVertexArrays (1, &this->m_vao);
    }
}

GLuint Ssao::compile (const bool blur) const {
    const auto& assets = *this->m_scene.getScene ().project.assetLocator;
    std::string fragment = assets.fragmentShader ("ssao");
    const std::string include = "#include \"common_depth.h\"";

    if (const auto at = fragment.find (include); at != std::string::npos) {
	fragment.replace (at, include.size (), assets.includeShader ("common_depth"));
    }

    std::string defines = std::string (kDialect) + "#define SSAOQUALITY " + std::to_string (this->m_quality) + "\n";

    if (blur) {
	defines += "#define SSAOBLUR 1\n";
    }
    if (DepthRange::supported ()) {
	defines += "#define REVERSEDEPTH 1\n";
    }

    return Helpers::linkLogged (Helpers::kScreenVertex, (defines + fragment).c_str (), "SSAO shader");
}

bool Ssao::setup () {
    this->m_aoProgram = this->compile (false);
    this->m_blurProgram = this->compile (true);

    if (this->m_aoProgram == GL_NONE || this->m_blurProgram == GL_NONE) {
	return false;
    }

    glGenVertexArrays (1, &this->m_vao);

    const auto ao = [this] (const char* name) { return glGetUniformLocation (this->m_aoProgram, name); };

    this->m_aoUniforms = {
	.resolution = ao ("g_Texture0Resolution"),
	.projectionScale = ao ("g_RenderVar0"),
	.params = ao ("g_RenderVar1"),
	.linearize = ao ("g_DepthLinearizeParams"),
	.right = ao ("g_ViewRight"),
	.up = ao ("g_ViewUp"),
	.forward = ao ("g_ViewForward"),
    };
    this->m_blurResolution = glGetUniformLocation (this->m_blurProgram, "g_Texture0Resolution");

    DrawStats::useProgram (this->m_aoProgram);
    glUniform1i (ao ("g_Texture0"), 0);
    glUniform1i (ao ("g_Texture1"), 1);
    glUniform1f (ao ("g_Radius"), 1.0f);
    DrawStats::useProgram (this->m_blurProgram);
    glUniform1i (glGetUniformLocation (this->m_blurProgram, "g_Texture0"), 0);
    return true;
}

void Ssao::allocate (const glm::ivec2 size) {
    this->release ();
    this->m_size = size;

    // half the output, at most 1280x720 (720x1280 upright) scaled down as a whole
    const glm::vec2 limit = size.x < size.y ? glm::vec2 (720.0f, 1280.0f) : glm::vec2 (1280.0f, 720.0f);
    glm::ivec2 ao = glm::max (size / 2, glm::ivec2 (2));
    glm::vec2 stride (2.0f);

    if (ao.x > static_cast<int> (limit.x) || ao.y > static_cast<int> (limit.y)) {
	const float scale = std::min (limit.x / static_cast<float> (size.x), limit.y / static_cast<float> (size.y));

	ao = glm::max (
	    glm::ivec2 (
		static_cast<int> (std::round (static_cast<float> (size.x) * scale)),
		static_cast<int> (std::round (static_cast<float> (size.y) * scale))
	    ),
	    glm::ivec2 (2)
	);
	stride = glm::vec2 (size) / glm::vec2 (ao);
    }

    this->m_aoSize = ao;
    this->m_texel = glm::vec4 (
	glm::vec2 (ao), glm::min (stride, glm::vec2 (static_cast<float> (size.x - 1), static_cast<float> (size.y - 1)))
    );

    createTarget (this->m_depth, size, GL_DEPTH_COMPONENT32F, GL_FLOAT, GL_DEPTH_COMPONENT);

    // ultra: _rt_SSAONormals, the prepass's octahedral world normals, RG8 zero for a depth only occluder
    if (this->m_quality >= 4) {
	createTexture (this->m_normals, size, GL_RG8, GL_UNSIGNED_BYTE, GL_RG);
	glFramebufferTexture2D (GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, this->m_normals, 0);
	glDrawBuffer (GL_COLOR_ATTACHMENT0);
    } else {
	glDrawBuffer (GL_NONE);
    }

    glReadBuffer (GL_NONE);

    // WE draws the prepass into _rt_FullFrameBufferMultiSampled's depth (and _rt_SSAONormals made like it)
    this->m_samples = std::max (1, this->m_scene.getMsaaSamples ());

    if (this->m_samples > 1) {
	const auto multisampled = [this, size] (GLuint& texture, const GLenum format) {
	    glGenTextures (1, &texture);
	    glBindTexture (GL_TEXTURE_2D_MULTISAMPLE, texture);
	    glTexImage2DMultisample (GL_TEXTURE_2D_MULTISAMPLE, this->m_samples, format, size.x, size.y, GL_TRUE);
	};

	glGenFramebuffers (1, &this->m_msFramebuffer);
	DrawStats::bindFramebuffer (GL_FRAMEBUFFER, this->m_msFramebuffer);
	multisampled (this->m_msDepth, GL_DEPTH_COMPONENT32F);
	glFramebufferTexture2D (GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D_MULTISAMPLE, this->m_msDepth, 0);

	if (this->m_normals != GL_NONE) {
	    multisampled (this->m_msNormals, GL_RG8);
	    glFramebufferTexture2D (
		GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D_MULTISAMPLE, this->m_msNormals, 0
	    );
	    glDrawBuffer (GL_COLOR_ATTACHMENT0);
	} else {
	    glDrawBuffer (GL_NONE);
	}

	glReadBuffer (GL_NONE);
	glBindTexture (GL_TEXTURE_2D_MULTISAMPLE, 0);
	this->m_msSample = DepthResolve::firstSample (this->m_samples);
    }

    createTarget (this->m_raw, ao, GL_RG16F, GL_HALF_FLOAT, GL_RG);
    createTarget (this->m_ao, ao, GL_RG16F, GL_HALF_FLOAT, GL_RG);
}

void Ssao::release () {
    for (RenderTarget* target : { &this->m_depth, &this->m_raw, &this->m_ao }) {
	destroyTarget (*target);
    }

    for (GLuint* texture : { &this->m_normals, &this->m_msDepth, &this->m_msNormals }) {
	glDeleteTextures (1, texture);
	*texture = GL_NONE;
    }

    glDeleteFramebuffers (1, &this->m_msFramebuffer);
    this->m_msFramebuffer = GL_NONE;
}

void Ssao::render () {
    if (!this->m_active) {
	return;
    }

    // without its shaders the texel size stays 0, which the lit materials take for no occlusion
    if (this->m_vao == GL_NONE && !this->setup ()) {
	this->m_active = false;
	return;
    }

    const auto fbo = this->m_scene.getFBO ();
    const glm::ivec2 size (static_cast<int> (fbo->getRealWidth ()), static_cast<int> (fbo->getRealHeight ()));

    const GlTargetScope target;

    if (size != this->m_size || std::max (1, this->m_scene.getMsaaSamples ()) != this->m_samples) {
	this->allocate (size);
    }

    const bool multisampled = this->m_msFramebuffer != GL_NONE;
    DrawStats::bindFramebuffer (GL_FRAMEBUFFER, multisampled ? this->m_msFramebuffer : this->m_depth.framebuffer);
    glViewport (0, 0, size.x, size.y);
    const bool normals = this->m_normals != GL_NONE;
    glDepthMask (GL_TRUE);
    glColorMask (GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    clearDepth (static_cast<GLfloat> (DepthRange::farDepth ()));

    if (normals) {
	clearColor ();
    }

    glColorMask (normals, normals, GL_FALSE, GL_FALSE);
    glDisable (GL_BLEND);
    glEnable (GL_DEPTH_TEST);
    glDepthFunc (DepthRange::depthFunc (GL_LEQUAL));
    // the scene's matrices draw the buffer upside down, D3D's clockwise front faces stay clockwise
    glFrontFace (GL_CW);
    this->m_scene.getShadowMapping ().renderSceneDepth (
	this->m_scene.getWorldViewProjection (), this->m_scene.getCullViewProjection (), normals
    );
    glFrontFace (GL_CCW);
    glDisable (GL_CULL_FACE);
    glColorMask (GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDisable (GL_DEPTH_TEST);
    glDepthFunc (GL_LESS);

    if (multisampled) {
	DrawStats::bindFramebuffer (GL_FRAMEBUFFER, this->m_depth.framebuffer);
	this->m_scene.getDepthResolve ().resolve (this->m_msDepth, this->m_msNormals, this->m_msSample);
    }

    // g_RenderVar0: the projection's scale (P00, P11) and offset (P20, P21)
    const glm::mat4& projection = this->m_scene.getCamera ().getPerspective ();
    const glm::vec4 projectionScale (projection[0][0], projection[1][1], projection[2][0], projection[2][1]);
    const glm::vec4 linearize = DepthRange::linearizeParams (projection);
    const auto& view = this->m_scene.getCamera ().getView ();
    const glm::vec3 right (view[0][0], view[1][0], view[2][0]);
    const glm::vec3 up (view[0][1], view[1][1], view[2][1]);
    const glm::vec3 forward = this->m_scene.getCamera ().getForward ();

    glBindVertexArray (this->m_vao);
    glViewport (0, 0, this->m_aoSize.x, this->m_aoSize.y);

    DrawStats::bindFramebuffer (GL_FRAMEBUFFER, this->m_raw.framebuffer);
    DrawStats::useProgram (this->m_aoProgram);
    glActiveTexture (GL_TEXTURE1);
    glBindTexture (GL_TEXTURE_2D, this->m_normals);
    glActiveTexture (GL_TEXTURE0);
    glBindTexture (GL_TEXTURE_2D, this->m_depth.texture);
    glUniform4f (
	this->m_aoUniforms.resolution, static_cast<float> (size.x), static_cast<float> (size.y),
	1.0f / static_cast<float> (size.x), 1.0f / static_cast<float> (size.y)
    );
    glUniform4fv (this->m_aoUniforms.projectionScale, 1, &projectionScale[0]);
    glUniform4fv (this->m_aoUniforms.params, 1, &this->m_texel[0]);
    glUniform4fv (this->m_aoUniforms.linearize, 1, &linearize[0]);
    glUniform3fv (this->m_aoUniforms.right, 1, &right[0]);
    glUniform3fv (this->m_aoUniforms.up, 1, &up[0]);
    glUniform3fv (this->m_aoUniforms.forward, 1, &forward[0]);
    DrawStats::arrays (GL_TRIANGLES, 0, 3);

    DrawStats::bindFramebuffer (GL_FRAMEBUFFER, this->m_ao.framebuffer);
    DrawStats::useProgram (this->m_blurProgram);
    glBindTexture (GL_TEXTURE_2D, this->m_raw.texture);
    glUniform4f (
	this->m_blurResolution, static_cast<float> (this->m_aoSize.x), static_cast<float> (this->m_aoSize.y),
	1.0f / static_cast<float> (this->m_aoSize.x), 1.0f / static_cast<float> (this->m_aoSize.y)
    );
    DrawStats::arrays (GL_TRIANGLES, 0, 3);
}
