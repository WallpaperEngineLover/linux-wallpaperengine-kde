#pragma once

#include <GL/glew.h>
#include <string_view>

#include "WallpaperEngine/Logging/Log.h"

namespace WallpaperEngine::Render::Helpers {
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
