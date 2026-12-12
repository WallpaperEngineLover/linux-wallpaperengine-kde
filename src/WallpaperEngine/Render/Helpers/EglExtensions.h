#pragma once

#include <GL/glew.h>
#include <string_view>

#include "EglDevice.h"

namespace WallpaperEngine::Render {
using ImageTargetTexture = void (*) (GLenum target, void* image);

// the extension of the current GL context (the list is walked name by name, there is no single string in core)
inline bool hasGlExtension (std::string_view name) {
    GLint count = 0;

    glGetIntegerv (GL_NUM_EXTENSIONS, &count);

    for (GLint i = 0; i < count; i++) {
	const auto* extension = reinterpret_cast<const char*> (glGetStringi (GL_EXTENSIONS, static_cast<GLuint> (i)));

	if (extension != nullptr && std::string_view (extension) == name) {
	    return true;
	}
    }

    return false;
}
}
