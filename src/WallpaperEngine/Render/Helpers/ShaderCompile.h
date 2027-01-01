#pragma once

#include <GL/glew.h>
#include <string_view>

#include "WallpaperEngine/Logging/Log.h"

namespace WallpaperEngine::Render::Helpers {
// one triangle over the whole target, drawn without buffers
inline constexpr const char* kScreenVertex = R"(#version 330
out vec2 v_TexCoord;

void main () {
    vec2 corner = vec2 ((gl_VertexID << 1) & 2, gl_VertexID & 2);
    v_TexCoord = corner;
    gl_Position = vec4 (corner * 2.0 - 1.0, 0.0, 1.0);
}
)";

inline GLuint compileLogged (const GLenum type, const char* source, const std::string_view name) {
    const GLuint shader = glCreateShader (type);
    glShaderSource (shader, 1, &source, nullptr);
    glCompileShader (shader);

    GLint compiled = GL_FALSE;
    glGetShaderiv (shader, GL_COMPILE_STATUS, &compiled);

    if (compiled == GL_FALSE) {
	char log[2048] = {};
	glGetShaderInfoLog (shader, sizeof (log) - 1, nullptr, log);
	sLog.error (name, " failed to compile: ", log);
    }

    return shader;
}

inline GLuint linkLogged (const char* vertexSource, const char* fragmentSource, const std::string_view name) {
    const GLuint vertex = compileLogged (GL_VERTEX_SHADER, vertexSource, name);
    const GLuint fragment = compileLogged (GL_FRAGMENT_SHADER, fragmentSource, name);

    GLint vertexCompiled = GL_FALSE;
    GLint fragmentCompiled = GL_FALSE;
    glGetShaderiv (vertex, GL_COMPILE_STATUS, &vertexCompiled);
    glGetShaderiv (fragment, GL_COMPILE_STATUS, &fragmentCompiled);

    if (vertexCompiled == GL_FALSE || fragmentCompiled == GL_FALSE) {
	glDeleteShader (vertex);
	glDeleteShader (fragment);
	return GL_NONE;
    }

    const GLuint program = glCreateProgram ();
    glAttachShader (program, vertex);
    glAttachShader (program, fragment);
    glLinkProgram (program);
    glDeleteShader (vertex);
    glDeleteShader (fragment);

    GLint linked = GL_FALSE;
    glGetProgramiv (program, GL_LINK_STATUS, &linked);

    if (linked != GL_TRUE) {
	char log[2048] = {};
	glGetProgramInfoLog (program, sizeof (log) - 1, nullptr, log);
	sLog.error (name, " failed to link: ", log);
	glDeleteProgram (program);
	return GL_NONE;
    }

    return program;
}
}
