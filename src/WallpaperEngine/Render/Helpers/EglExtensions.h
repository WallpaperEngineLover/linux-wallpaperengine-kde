#pragma once

#include <GL/glew.h>
#include <string_view>

namespace WallpaperEngine::Render {
using ImageTargetTexture = void (*) (GLenum target, void* image);

inline bool hasExtension (const char* list, std::string_view name) {
    if (list == nullptr) {
	return false;
    }

    const std::string_view all (list);

    for (size_t at = all.find (name); at != std::string_view::npos; at = all.find (name, at + 1)) {
	const bool startsWord = at == 0 || all[at - 1] == ' ';
	const bool endsWord = at + name.size () == all.size () || all[at + name.size ()] == ' ';

	if (startsWord && endsWord) {
	    return true;
	}
    }

    return false;
}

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
