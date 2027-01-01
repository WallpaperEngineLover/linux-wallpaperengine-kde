#include "DepthResolve.h"

#include "WallpaperEngine/Render/DrawStats.h"
#include "WallpaperEngine/Render/Helpers/ShaderCompile.h"

#include <glm/glm.hpp>
#include <limits>

using namespace WallpaperEngine::Render;

namespace {
const char* kFragment = R"(#version 330
uniform sampler2DMS u_Depth;
uniform sampler2DMS u_Normals;
uniform bool u_HasNormals;
uniform int u_Sample;
layout (location = 0) out vec4 o_Normal;

void main () {
    ivec2 pixel = ivec2 (gl_FragCoord.xy);
    gl_FragDepth = texelFetch (u_Depth, pixel, u_Sample).r;
    o_Normal = u_HasNormals ? texelFetch (u_Normals, pixel, u_Sample) : vec4 (0.0);
}
)";

// D3D11_STANDARD_MULTISAMPLE_PATTERN, sample 0 in 1/16 pixel from the centre, y down
glm::vec2 standardFirstSample (const int samples) {
    switch (samples) {
	case 2:
	    return { 4.0f, 4.0f };
	case 4:
	    return { -2.0f, -6.0f };
	case 8:
	    return { 1.0f, -3.0f };
	case 16:
	    return { 1.0f, 1.0f };
	default:
	    return { 0.0f, 0.0f };
    }
}
}

int DepthResolve::firstSample (const int samples) {
    const glm::vec2 wanted = glm::vec2 (0.5f) + standardFirstSample (samples) / 16.0f;
    int best = 0;
    float bestDistance = std::numeric_limits<float>::max ();

    for (int sample = 0; sample < samples; sample++) {
	glm::vec2 position (0.5f);
	glGetMultisamplefv (GL_SAMPLE_POSITION, static_cast<GLuint> (sample), &position.x);

	if (const float distance = glm::distance (position, wanted); distance < bestDistance) {
	    bestDistance = distance;
	    best = sample;
	}
    }

    return best;
}

DepthResolve::~DepthResolve () {
    if (this->m_program != GL_NONE) {
	glDeleteProgram (this->m_program);
    }

    if (this->m_vao != GL_NONE) {
	glDeleteVertexArrays (1, &this->m_vao);
    }
}

void DepthResolve::resolve (const GLuint depth, const GLuint normals, const int sample) {
    if (this->m_program == GL_NONE) {
	this->m_program = Helpers::linkLogged (Helpers::kScreenVertex, kFragment, "depth resolve");
	glGenVertexArrays (1, &this->m_vao);
	DrawStats::useProgram (this->m_program);
	glUniform1i (glGetUniformLocation (this->m_program, "u_Depth"), 0);
	glUniform1i (glGetUniformLocation (this->m_program, "u_Normals"), 1);
	this->m_hasNormals = glGetUniformLocation (this->m_program, "u_HasNormals");
	this->m_sample = glGetUniformLocation (this->m_program, "u_Sample");
    }

    GLint previousVao = 0;
    glGetIntegerv (GL_VERTEX_ARRAY_BINDING, &previousVao);

    DrawStats::useProgram (this->m_program);
    glUniform1i (this->m_hasNormals, normals != GL_NONE ? 1 : 0);
    glUniform1i (this->m_sample, sample);
    glActiveTexture (GL_TEXTURE1);
    glBindTexture (GL_TEXTURE_2D_MULTISAMPLE, normals);
    glActiveTexture (GL_TEXTURE0);
    glBindTexture (GL_TEXTURE_2D_MULTISAMPLE, depth);

    glDisable (GL_BLEND);
    glEnable (GL_DEPTH_TEST);
    glDepthFunc (GL_ALWAYS);
    glDepthMask (GL_TRUE);
    glBindVertexArray (this->m_vao);
    DrawStats::arrays (GL_TRIANGLES, 0, 3);
    glBindVertexArray (static_cast<GLuint> (previousVao));
    glDepthFunc (GL_LESS);
    glDisable (GL_DEPTH_TEST);
    glBindTexture (GL_TEXTURE_2D_MULTISAMPLE, 0);
}
