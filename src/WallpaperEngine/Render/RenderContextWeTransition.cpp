#include "WallpaperEngine/Render/DrawStats.h"
#include <GL/glew.h>

#include "GlStateScope.h"
#include "ImageDecoder.h"
#include "RenderContext.h"
#include "WeTransitions.h"

#include "WallpaperEngine/Data/Utils/FileIo.h"
#include "WallpaperEngine/Logging/Log.h"
#include "WallpaperEngine/Render/Helpers/ShaderCompile.h"

#include <algorithm>
#include <iterator>
#include <vector>

using namespace WallpaperEngine::Render;

namespace {
GLuint loadAssetTexture (const std::filesystem::path& path) {
    const auto bytes = WallpaperEngine::Data::Utils::tryReadBytes (path);

    if (!bytes) {
	sLog.error ("WE transition: cannot read ", path.string ());
	return GL_NONE;
    }

    int width = 0;
    int height = 0;
    stbi_uc* pixels = decodeImageRGBA (bytes->data (), bytes->size (), width, height);

    if (pixels == nullptr) {
	sLog.error ("WE transition: cannot decode ", path.string ());
	return GL_NONE;
    }

    GLuint texture = GL_NONE;

    glGenTextures (1, &texture);
    glBindTexture (GL_TEXTURE_2D, texture);
    glPixelStorei (GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D (GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    stbi_image_free (pixels);
    return texture;
}

const char* COMPOSITE_VERTEX = R"(#version 330
void main () {
    vec2 corner = vec2 (float (gl_VertexID & 1), float ((gl_VertexID >> 1) & 1));
    gl_Position = vec4 (corner * 2.0 - 1.0, 0.0, 1.0);
}
)";

const char* COMPOSITE_FRAGMENT = R"(#version 330
uniform sampler2D u_Shards;
uniform ivec2 u_Offset;
out vec4 outColor;
void main () {
    outColor = texelFetch (u_Shards, ivec2 (gl_FragCoord.xy) - u_Offset, 0);
}
)";
}

int RenderContext::weRand () { return static_cast<int> (this->m_weRandom () % 32768u); }

const RenderContext::WeProgram& RenderContext::ensureWeProgram (const int effect) {
    if (const auto found = this->m_wePrograms.find (effect); found != this->m_wePrograms.end ()) {
	return found->second;
    }

    const std::string vertex = WeTransition::withEffect (WeTransition::vertexShaderSource (), effect);
    const std::string fragment = WeTransition::withEffect (WeTransition::fragmentShaderSource (), effect);
    WeProgram program { .id = Helpers::linkLogged (vertex.c_str (), fragment.c_str (), "WE transition shader") };

    if (program.id == GL_NONE) {
	sLog.error ("The transition ", WeTransition::label (effect), " is not available on this driver");
    } else {
	const auto where = [&program] (const char* name) { return glGetUniformLocation (program.id, name); };

	program.old = where ("u_Old");
	program.noise = where ("u_Noise");
	program.clouds = where ("u_Clouds");
	program.progress = where ("g_Progress");
	program.hash = where ("g_Hash");
	program.hash2 = where ("g_Hash2");
	program.random = where ("g_Random");
	program.aspectRatio = where ("g_AspectRatio");
	program.width = where ("g_Width");
	program.height = where ("g_Height");
	program.viewProjection = where ("u_ViewProjection");
    }

    return this->m_wePrograms.emplace (effect, program).first->second;
}

bool RenderContext::ensureWeTextures () {
    if (!this->m_weTexturesTried) {
	this->m_weTexturesTried = true;

	const GlStateScope restoreState;
	const auto& assets = this->m_app.getContext ().settings.general.assets;

	this->m_weNoise = loadAssetTexture (assets / "materials" / "util" / "noise.png");
	this->m_weClouds = loadAssetTexture (assets / "materials" / "util" / "clouds_256.png");
    }

    return this->m_weNoise != GL_NONE && this->m_weClouds != GL_NONE;
}

void RenderContext::releaseWeTransition (const std::string& display) {
    const auto state = this->m_weTransitions.find (display);

    if (state == this->m_weTransitions.end ()) {
	return;
    }

    glDeleteBuffers (1, &state->second.mesh);
    glDeleteVertexArrays (1, &state->second.vao);
    glDeleteFramebuffers (1, &state->second.framebuffer);
    glDeleteTextures (1, &state->second.shardColor);
    glDeleteTextures (1, &state->second.shardDepth);
    this->m_weTransitions.erase (state);
}

RenderContext::WeTransitionState&
RenderContext::weTransitionState (const std::string& display, const int effect, const float aspect) {
    auto state = this->m_weTransitions.find (display);

    if (state == this->m_weTransitions.end ()) {
	WeTransitionState fresh;

	fresh.effect = effect;
	fresh.hash = static_cast<float> (this->weRand ()) / 32767.0f;
	fresh.hash2 = static_cast<float> (this->weRand ()) / 32767.0f;

	if (effect == WeTransition::GlassShatter) {
	    const auto mesh = WeTransition::glassShatterMesh (aspect, [this] { return this->weRand (); });

	    fresh.meshVertices = static_cast<GLsizei> (mesh.size () / WeTransition::ShardVertexFloats);
	    GLint previousBuffer = 0;

	    glGetIntegerv (GL_ARRAY_BUFFER_BINDING, &previousBuffer);
	    glGenBuffers (1, &fresh.mesh);
	    glBindBuffer (GL_ARRAY_BUFFER, fresh.mesh);
	    glBufferData (
		GL_ARRAY_BUFFER, static_cast<GLsizeiptr> (mesh.size () * sizeof (float)), mesh.data (), GL_STATIC_DRAW
	    );
	    glBindBuffer (GL_ARRAY_BUFFER, static_cast<GLuint> (previousBuffer));
	}

	state = this->m_weTransitions.emplace (display, fresh).first;
    }

    return state->second;
}

void RenderContext::prepareOldFrame (const HeldFrame& held, const int effect, WeTransitionState& transition) const {
    glActiveTexture (GL_TEXTURE0);
    glBindTexture (GL_TEXTURE_2D, held.texture);

    const bool needsMips = effect == WeTransition::Crt || effect == WeTransition::Ice;

    if (needsMips && !transition.mipmapped) {
	glGenerateMipmap (GL_TEXTURE_2D);
	transition.mipmapped = true;
    }

    if (!transition.sampled) {
	glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, needsMips ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
	glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	transition.sampled = true;
    }

    if (effect == WeTransition::Boilover) {
	glActiveTexture (GL_TEXTURE1);
	glBindTexture (GL_TEXTURE_2D, this->m_weNoise);
	glActiveTexture (GL_TEXTURE2);
	glBindTexture (GL_TEXTURE_2D, this->m_weClouds);
    }
}

void RenderContext::bindWeDestination (const glm::ivec4& rect) {
    DrawStats::bindFramebuffer (GL_FRAMEBUFFER, this->m_app.getDestinationFramebuffer ());
    glViewport (rect.x, rect.y, rect.z, rect.w);
    glEnable (GL_SCISSOR_TEST);
    glScissor (rect.x, rect.y, rect.z, rect.w);
    glDisable (GL_DEPTH_TEST);
    glEnable (GL_BLEND);
    glBlendFuncSeparate (GL_ONE, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
    glColorMask (GL_TRUE, GL_TRUE, GL_TRUE, GL_FALSE);
}

bool RenderContext::prepareShardTarget (WeTransitionState& transition, const glm::ivec4& rect) {
    if (transition.shardSize != glm::ivec2 (rect.z, rect.w)) {
	glDeleteTextures (1, &transition.shardColor);
	glDeleteTextures (1, &transition.shardDepth);
	glGenTextures (1, &transition.shardColor);
	glGenTextures (1, &transition.shardDepth);
	glActiveTexture (GL_TEXTURE3);
	glBindTexture (GL_TEXTURE_2D, transition.shardColor);
	glTexImage2D (GL_TEXTURE_2D, 0, GL_RGBA16F, rect.z, rect.w, 0, GL_RGBA, GL_HALF_FLOAT, nullptr);
	glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	glBindTexture (GL_TEXTURE_2D, transition.shardDepth);
	glTexImage2D (GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, rect.z, rect.w, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
	glBindTexture (GL_TEXTURE_2D, GL_NONE);
	transition.shardSize = { rect.z, rect.w };
	transition.framebufferAttached = false;
	glActiveTexture (GL_TEXTURE0);
    }

    if (transition.framebuffer == GL_NONE) {
	glGenFramebuffers (1, &transition.framebuffer);
    }

    DrawStats::bindFramebuffer (GL_FRAMEBUFFER, transition.framebuffer);

    if (!transition.framebufferAttached) {
	glFramebufferTexture2D (GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, transition.shardColor, 0);
	glFramebufferTexture2D (GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, transition.shardDepth, 0);

	if (glCheckFramebufferStatus (GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
	    sLog.error ("The glass shatter transition has no framebuffer to draw its shards into");
	    transition.shardSize = {};
	    return false;
	}

	transition.framebufferAttached = true;
    }

    glViewport (0, 0, rect.z, rect.w);
    glDisable (GL_SCISSOR_TEST);
    glDisable (GL_BLEND);
    glColorMask (GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDepthMask (GL_TRUE);
    glClearColor (0.0f, 0.0f, 0.0f, 0.0f);
    glClearDepth (1.0);
    glClear (GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable (GL_DEPTH_TEST);
    glDepthFunc (GL_LESS);

    return true;
}

void RenderContext::drawWeGeometry (
    const WeProgram& program, WeTransitionState& transition, const int effect, const float progress, const float aspect,
    const glm::ivec4& rect
) {
    const bool shards = effect == WeTransition::GlassShatter;

    glDisable (GL_CULL_FACE);

    if (transition.vao == GL_NONE) {
	glGenVertexArrays (1, &transition.vao);
    }

    glBindVertexArray (transition.vao);

    DrawStats::useProgram (program.id);
    glUniform1i (program.old, 0);
    glUniform1i (program.noise, 1);
    glUniform1i (program.clouds, 2);
    glUniform1f (program.progress, progress);
    glUniform1f (program.hash, transition.hash);
    glUniform1f (program.hash2, transition.hash2);
    glUniform1f (program.random, static_cast<float> (this->weRand ()) / 32767.0f);
    glUniform1f (program.aspectRatio, aspect);
    glUniform1f (program.width, static_cast<float> (rect.z));
    glUniform1f (program.height, static_cast<float> (rect.w));

    if (shards) {
	const auto matrix = WeTransition::glassShatterViewProjection (aspect);

	glUniformMatrix4fv (program.viewProjection, 1, GL_FALSE, matrix.data ());
	glBindBuffer (GL_ARRAY_BUFFER, transition.mesh);

	constexpr GLsizei stride = WeTransition::ShardVertexFloats * sizeof (float);

	glEnableVertexAttribArray (0);
	glVertexAttribPointer (0, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*> (0));
	glEnableVertexAttribArray (1);
	glVertexAttribPointer (1, 2, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*> (3 * sizeof (float)));
	glEnableVertexAttribArray (2);
	glVertexAttribPointer (2, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*> (5 * sizeof (float)));
	glEnableVertexAttribArray (3);
	glVertexAttribPointer (3, 3, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void*> (8 * sizeof (float)));
	DrawStats::arrays (GL_TRIANGLES, 0, transition.meshVertices);
	glBindBuffer (GL_ARRAY_BUFFER, GL_NONE);
    } else if (effect == WeTransition::Bricks) {
	DrawStats::arraysInstanced (GL_TRIANGLE_STRIP, 0, 4, 28);
    } else {
	DrawStats::arrays (GL_TRIANGLE_STRIP, 0, 4);
    }
}

bool RenderContext::compositeShards (const WeTransitionState& transition, const glm::ivec4& rect) {
    if (this->m_weCompositeProgram == GL_NONE) {
	this->m_weCompositeProgram
	    = Helpers::linkLogged (COMPOSITE_VERTEX, COMPOSITE_FRAGMENT, "WE transition composite");

	if (this->m_weCompositeProgram != GL_NONE) {
	    this->m_weCompositeShards = glGetUniformLocation (this->m_weCompositeProgram, "u_Shards");
	    this->m_weCompositeOffset = glGetUniformLocation (this->m_weCompositeProgram, "u_Offset");
	}
    }

    if (this->m_weCompositeProgram == GL_NONE) {
	return false;
    }

    this->bindWeDestination (rect);
    glActiveTexture (GL_TEXTURE3);
    glBindTexture (GL_TEXTURE_2D, transition.shardColor);
    DrawStats::useProgram (this->m_weCompositeProgram);
    glUniform1i (this->m_weCompositeShards, 3);
    glUniform2i (this->m_weCompositeOffset, rect.x, rect.y);
    DrawStats::arrays (GL_TRIANGLE_STRIP, 0, 4);
    glBindTexture (GL_TEXTURE_2D, GL_NONE);
    glActiveTexture (GL_TEXTURE0);

    return true;
}

bool RenderContext::drawWeTransition (
    const std::string& display, const HeldFrame& held, const glm::ivec4& rect, const float progress, const int effect
) {
    const WeProgram& program = this->ensureWeProgram (effect);

    if (program.id == GL_NONE || (effect == WeTransition::Boilover && !this->ensureWeTextures ())) {
	return false;
    }

    const float aspect = rect.w > 0 ? static_cast<float> (rect.z) / static_cast<float> (rect.w) : 1.0f;
    WeTransitionState& transition = this->weTransitionState (display, effect, aspect);

    if (transition.effect != effect || (effect == WeTransition::GlassShatter && transition.meshVertices == 0)) {
	return false;
    }

    // every way out of here, the early failures included, puts the caller's GL state back
    const GlStateScope restoreState;
    const GlBindingsScope restoreBindings;

    this->prepareOldFrame (held, effect, transition);

    const bool shards = effect == WeTransition::GlassShatter;

    if (shards) {
	if (!RenderContext::prepareShardTarget (transition, rect)) {
	    return false;
	}
    } else {
	this->bindWeDestination (rect);
    }

    this->drawWeGeometry (program, transition, effect, progress, aspect, rect);

    if (shards && !this->compositeShards (transition, rect)) {
	return false;
    }

    return true;
}
