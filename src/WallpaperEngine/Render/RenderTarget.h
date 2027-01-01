#pragma once

#include <GL/glew.h>
#include <glm/glm.hpp>
#include <glm/gtc/type_ptr.hpp>

#include "DrawStats.h"

namespace WallpaperEngine::Render {
struct RenderTarget {
    GLuint texture = GL_NONE;
    GLuint framebuffer = GL_NONE;
};

inline void createTexture (
    GLuint& texture, const glm::ivec2 size, const GLenum format, const GLenum type, const GLenum layout,
    const GLint filter = GL_NEAREST
) {
    glGenTextures (1, &texture);
    glBindTexture (GL_TEXTURE_2D, texture);
    glTexImage2D (GL_TEXTURE_2D, 0, static_cast<GLint> (format), size.x, size.y, 0, layout, type, nullptr);
    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

/** a texture and a framebuffer around it, which stays bound */
inline void createTarget (
    RenderTarget& target, const glm::ivec2 size, const GLenum format, const GLenum type, const GLenum layout,
    const GLint filter = GL_NEAREST
) {
    createTexture (target.texture, size, format, type, layout, filter);
    glGenFramebuffers (1, &target.framebuffer);
    DrawStats::bindFramebuffer (GL_FRAMEBUFFER, target.framebuffer);
    glFramebufferTexture2D (
	GL_FRAMEBUFFER, layout == GL_DEPTH_COMPONENT ? GL_DEPTH_ATTACHMENT : GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
	target.texture, 0
    );
}

inline void destroyTarget (RenderTarget& target) {
    glDeleteFramebuffers (1, &target.framebuffer);
    glDeleteTextures (1, &target.texture);
    target = {};
}

/** clears of the bound framebuffer that leave glClearColor and glClearDepth alone; the write masks count */
inline void clearColor (const glm::vec4& color = glm::vec4 (0.0f)) {
    glClearBufferfv (GL_COLOR, 0, glm::value_ptr (color));
}

inline void clearDepth (const GLfloat depth) { glClearBufferfv (GL_DEPTH, 0, &depth); }
}
