#include "SpriteLayer.h"

#include <algorithm>
#include <cmath>

#include "WallpaperEngine/Render/DepthRange.h"
#include "WallpaperEngine/Render/DrawStats.h"
#include "WallpaperEngine/Render/Helpers/ShaderCompile.h"

using namespace WallpaperEngine::Render::Objects;

namespace {
// assets/shaders/occlusiontest.vert on WE's shared sprite quad (uv 0 0, 1 0, 1 1, 0 1; indices 0 1 2 0 2 3)
const char* kOcclusionVertex = R"(#version 330
uniform mat4 u_ViewProjection;
uniform vec3 u_Position;
uniform vec3 u_Right;
uniform vec3 u_Up;
uniform int u_FarPlane;

const vec2 kCorners[6] = vec2[] (vec2 (0.0, 0.0), vec2 (1.0, 0.0), vec2 (1.0, 1.0), vec2 (0.0, 0.0), vec2 (1.0, 1.0),
				 vec2 (0.0, 1.0));

void main () {
    vec2 uv = kCorners[gl_VertexID];
    vec3 position = u_Position + (u_Right * (uv.x - 0.5) + u_Up * (uv.y - 0.5)) * 0.5;
    gl_Position = u_ViewProjection * vec4 (position, 1.0);

    if (u_FarPlane == 1) {
	gl_Position.z = 0.0000001;
    } else if (u_FarPlane == 2) {
	gl_Position.z = 0.999 * gl_Position.w;
    }
}
)";

const char* kOcclusionFragment = R"(#version 330
out vec4 o_Color;

void main () { o_Color = vec4 (1.0); }
)";

glm::vec3 normalized (const glm::vec3& value) { return value * (1.0f / std::sqrt (glm::dot (value, value))); }
}

glm::mat4 WallpaperEngine::Render::Objects::spriteTransform (
    const SpriteTransformInput& input, const glm::mat4& world, const SpriteView& view, const bool occlusionTest
) {
    const glm::vec3 column0 (world[0]);
    const glm::vec3 column1 (world[1]);
    const glm::vec3 column2 (world[2]);
    const float sign = glm::dot (column2, glm::cross (column0, column1)) >= 0.0f ? 1.0f : -1.0f;
    float lengthX = glm::length (column0);
    float lengthY = glm::length (column1);
    glm::vec3 position (world[3]);

    if (input.cameraRelative) {
	position += view.eye;
    }

    glm::vec3 x;
    glm::vec3 y;
    glm::vec3 z;
    bool camera = true;

    if (!occlusionTest && input.orientation == 1) {
	glm::vec3 axis
	    = input.worldSpace ? input.axis : column0 * input.axis.x + column1 * input.axis.y + column2 * input.axis.z;

	if (glm::dot (axis, axis) < 1.0e-12f) {
	    axis = { 0.0f, 1.0f, 0.0f };
	}

	axis = normalized (axis);

	const glm::vec3 toSprite = view.orthographic ? view.forward : position - view.eye;
	glm::vec3 across = toSprite - axis * glm::dot (toSprite, axis);

	if (std::max (glm::dot (toSprite, toSprite) * 1.0e-12f, 1.0e-12f) > glm::dot (across, across)) {
	    const glm::vec3 base
		= std::fabs (axis.y) >= 0.999f ? glm::vec3 (0.0f, 0.0f, 1.0f) : glm::vec3 (0.0f, 1.0f, 0.0f);

	    across = base - axis * glm::dot (base, axis);
	}

	z = normalized (across);
	x = normalized (glm::cross (z, axis)) * sign;
	y = axis;
	camera = false;
    } else if (!occlusionTest && input.orientation == 2) {
	const glm::vec3 normal
	    = glm::dot (input.axis, input.axis) >= 1.0e-12f ? -normalized (input.axis) : glm::vec3 (0.0f, -1.0f, 0.0f);
	const glm::vec3 reference
	    = std::fabs (normal.y) >= 0.999f ? glm::vec3 (0.0f, 0.0f, -1.0f) : glm::vec3 (0.0f, 1.0f, 0.0f);
	const glm::vec3 planeX = normalized (glm::cross (normal, reference));
	const glm::vec3 planeY = glm::cross (planeX, normal);

	x = planeX * sign;
	y = planeY;
	z = normal;

	if (!input.worldSpace) {
	    const glm::mat3 basis (column0, column1, column2);
	    const glm::vec3 worldX = basis * planeX;
	    const glm::vec3 worldY = basis * planeY;

	    lengthX = glm::length (worldX);
	    lengthY = glm::length (worldY);

	    const glm::vec3 facing = lengthX <= 0.0f || lengthY <= 0.0f
		? glm::vec3 (0.0f)
		: glm::cross (worldX / lengthX, worldY / lengthY);

	    if (glm::dot (facing, facing) >= 1.0e-12f) {
		x = worldX / lengthX;
		z = -normalized (facing) * sign;
		y = glm::cross (x, z) * sign;
	    }
	}

	camera = false;
    }

    if (camera) {
	glm::vec3 right = view.right;
	glm::vec3 up = view.up;

	if (input.orientTowardsScreenCenter && input.orientation == 0) {
	    const glm::vec4 inView = view.view * glm::vec4 (position, 1.0f);
	    const float towardsX = -inView.x;
	    const float towardsY = -inView.y;
	    const float length = std::sqrt (towardsX * towardsX + towardsY * towardsY);

	    if (length > 0.000001f) {
		const float c = towardsY / length;
		const float s = towardsX / length;

		right = c * view.right - s * view.up;
		up = s * view.right + c * view.up;
	    }
	}

	x = normalized (right) * sign;
	y = normalized (up);
	z = normalized (view.forward);
    }

    if (!occlusionTest && input.orientation != 1 && input.rotation != 0.0f) {
	const float c = std::cos (glm::radians (input.rotation));
	const float s = std::sin (glm::radians (input.rotation));
	const glm::vec3 oldX = x;

	x = s * y + c * x;
	y = c * y - s * oldX;
    }

    glm::mat4 result (1.0f);

    result[0] = glm::vec4 (x * lengthX * input.size, 0.0f);
    result[1] = glm::vec4 (y * lengthY * input.size * input.aspect, 0.0f);
    result[2] = glm::vec4 (z, 0.0f);
    result[3] = glm::vec4 (position, 1.0f);

    return result;
}

float WallpaperEngine::Render::Objects::spriteOcclusionFade (
    const GLuint samples, const int msaaSamples, const float viewportHeight, const float aspect,
    const float distanceScale
) {
    // WE divides the sample count as integers
    const int perPixel = static_cast<int> (samples) / 2 / std::max (msaaSamples, 1);

    return std::fmin (
	static_cast<float> (perPixel) / (viewportHeight * viewportHeight * aspect) * 512.0f * distanceScale, 1.0f
    );
}

float WallpaperEngine::Render::Objects::spriteOcclusionDistanceScale (
    const float occlusionTestScale, const float size, const glm::vec3& position, const SpriteView& view
) {
    const float extent = std::max (occlusionTestScale * size, 0.0f);
    const float area = extent * extent * occlusionTestScale;
    float scale = area > 0.0f ? 1.0f / area : 0.0f;

    if (!view.orthographic) {
	const glm::vec3 viewZ (view.view[0][2], view.view[1][2], view.view[2][2]);
	const float depth = std::max (glm::dot (position - view.eye, -viewZ), 0.0f);

	scale *= depth * depth;
    }

    return scale;
}

SpriteOcclusion::~SpriteOcclusion () {
    if (this->m_query != GL_NONE) {
	glDeleteQueries (1, &this->m_query);
    }

    if (this->m_program != GL_NONE) {
	glDeleteProgram (this->m_program);
    }

    if (this->m_vao != GL_NONE) {
	glDeleteVertexArrays (1, &this->m_vao);
    }
}

GLuint SpriteOcclusion::samples () {
    if (this->m_pending) {
	glGetQueryObjectuiv (this->m_query, GL_QUERY_RESULT, &this->m_samples);
	this->m_pending = false;
    }

    return this->m_samples;
}

void SpriteOcclusion::draw (
    const glm::mat4& viewProjection, const glm::vec3& position, const glm::vec3& right, const glm::vec3& up,
    const bool farPlane
) {
    if (this->m_program == GL_NONE) {
	this->m_program = Helpers::linkLogged (kOcclusionVertex, kOcclusionFragment, "Sprite occlusion test shader");
	glGenQueries (1, &this->m_query);
	glGenVertexArrays (1, &this->m_vao);
    }

    if (this->m_pending) {
	(void)this->samples (); //-V530
    }

    GLint previousVao = 0;
    GLboolean previousDepthMask = GL_TRUE;
    GLboolean previousColorMask[4] = {};
    glGetIntegerv (GL_VERTEX_ARRAY_BINDING, &previousVao);
    glGetBooleanv (GL_DEPTH_WRITEMASK, &previousDepthMask);
    glGetBooleanv (GL_COLOR_WRITEMASK, previousColorMask);

    DrawStats::useProgram (this->m_program);
    glUniformMatrix4fv (glGetUniformLocation (this->m_program, "u_ViewProjection"), 1, GL_FALSE, &viewProjection[0][0]);
    glUniform3fv (glGetUniformLocation (this->m_program, "u_Position"), 1, &position[0]);
    glUniform3fv (glGetUniformLocation (this->m_program, "u_Right"), 1, &right[0]);
    glUniform3fv (glGetUniformLocation (this->m_program, "u_Up"), 1, &up[0]);
    glUniform1i (
	glGetUniformLocation (this->m_program, "u_FarPlane"), farPlane ? (DepthRange::supported () ? 1 : 2) : 0
    );

    glColorMask (GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
    glDepthMask (GL_FALSE);
    glEnable (GL_DEPTH_TEST);
    glDepthFunc (DepthRange::depthFunc (GL_LEQUAL));
    glDisable (GL_CULL_FACE);
    glDisable (GL_BLEND);
    glBindVertexArray (this->m_vao);

    glBeginQuery (GL_SAMPLES_PASSED, this->m_query);
    DrawStats::arrays (GL_TRIANGLES, 0, 6);
    glEndQuery (GL_SAMPLES_PASSED);
    this->m_pending = true;

    glBindVertexArray (static_cast<GLuint> (previousVao));
    glColorMask (previousColorMask[0], previousColorMask[1], previousColorMask[2], previousColorMask[3]);
    glDepthMask (previousDepthMask);
}
