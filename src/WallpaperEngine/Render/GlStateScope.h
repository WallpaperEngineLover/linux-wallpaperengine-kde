#pragma once

#include <GL/glew.h>

#include "DrawStats.h"

namespace WallpaperEngine::Render {
/** The framebuffer, vertex array and viewport a pass that draws into targets of its own puts back; blend, depth and
 * cull stay as the pass left them */
class GlTargetScope {
public:
    GlTargetScope () {
	glGetIntegerv (GL_FRAMEBUFFER_BINDING, &this->m_framebuffer);
	glGetIntegerv (GL_VERTEX_ARRAY_BINDING, &this->m_vertexArray);
	glGetIntegerv (GL_VIEWPORT, this->m_viewport);
    }

    GlTargetScope (const GlTargetScope&) = delete;
    GlTargetScope& operator= (const GlTargetScope&) = delete;

    ~GlTargetScope () {
	this->restoreTarget ();
	glBindVertexArray (static_cast<GLuint> (this->m_vertexArray));
    }

    [[nodiscard]] GLint framebuffer () const { return this->m_framebuffer; }

    /** back to the framebuffer and viewport before the end, for a last draw into them */
    void restoreTarget () const {
	DrawStats::bindFramebuffer (GL_FRAMEBUFFER, static_cast<GLuint> (this->m_framebuffer));
	glViewport (this->m_viewport[0], this->m_viewport[1], this->m_viewport[2], this->m_viewport[3]);
    }

private:
    GLint m_framebuffer = 0;
    GLint m_vertexArray = 0;
    GLint m_viewport[4] = {};
};

class GlStateScope {
public:
    GlStateScope () {
	glGetIntegerv (GL_VIEWPORT, this->m_viewport);
	glGetIntegerv (GL_SCISSOR_BOX, this->m_scissorBox);
	glGetIntegerv (GL_CURRENT_PROGRAM, &this->m_program);
	glGetIntegerv (GL_ACTIVE_TEXTURE, &this->m_activeTexture);
	glGetIntegerv (GL_BLEND_SRC_RGB, &this->m_blendSrcRGB);
	glGetIntegerv (GL_BLEND_SRC_ALPHA, &this->m_blendSrcAlpha);
	glGetIntegerv (GL_BLEND_DST_RGB, &this->m_blendDstRGB);
	glGetIntegerv (GL_BLEND_DST_ALPHA, &this->m_blendDstAlpha);
	glGetBooleanv (GL_COLOR_WRITEMASK, this->m_colorMask);
	glGetIntegerv (GL_DEPTH_FUNC, &this->m_depthFunc);
	glGetBooleanv (GL_DEPTH_WRITEMASK, &this->m_depthMask);
	glGetFloatv (GL_COLOR_CLEAR_VALUE, this->m_clearColor);
	glGetDoublev (GL_DEPTH_CLEAR_VALUE, &this->m_clearDepth);
	glActiveTexture (GL_TEXTURE0);
	glGetIntegerv (GL_TEXTURE_BINDING_2D, &this->m_texture);
	this->m_blend = glIsEnabled (GL_BLEND);
	this->m_scissor = glIsEnabled (GL_SCISSOR_TEST);
	this->m_depth = glIsEnabled (GL_DEPTH_TEST);
	this->m_cull = glIsEnabled (GL_CULL_FACE);
    }

    GlStateScope (const GlStateScope&) = delete;
    GlStateScope& operator= (const GlStateScope&) = delete;

    ~GlStateScope () {
	glActiveTexture (GL_TEXTURE0);
	glBindTexture (GL_TEXTURE_2D, static_cast<GLuint> (this->m_texture));
	glActiveTexture (static_cast<GLenum> (this->m_activeTexture));
	glUseProgram (static_cast<GLuint> (this->m_program));
	glColorMask (this->m_colorMask[0], this->m_colorMask[1], this->m_colorMask[2], this->m_colorMask[3]);
	glDepthFunc (static_cast<GLenum> (this->m_depthFunc));
	glDepthMask (this->m_depthMask);
	glClearColor (this->m_clearColor[0], this->m_clearColor[1], this->m_clearColor[2], this->m_clearColor[3]);
	glClearDepth (this->m_clearDepth);
	glBlendFuncSeparate (this->m_blendSrcRGB, this->m_blendDstRGB, this->m_blendSrcAlpha, this->m_blendDstAlpha);
	restore (GL_BLEND, this->m_blend);
	restore (GL_SCISSOR_TEST, this->m_scissor);
	restore (GL_DEPTH_TEST, this->m_depth);
	restore (GL_CULL_FACE, this->m_cull);
	glScissor (this->m_scissorBox[0], this->m_scissorBox[1], this->m_scissorBox[2], this->m_scissorBox[3]);
	glViewport (this->m_viewport[0], this->m_viewport[1], this->m_viewport[2], this->m_viewport[3]);
    }

private:
    static void restore (const GLenum capability, const GLboolean enabled) {
	enabled ? glEnable (capability) : glDisable (capability);
    }

    GLint m_viewport[4] = {};
    GLint m_scissorBox[4] = {};
    GLint m_program = 0;
    GLint m_activeTexture = 0;
    GLint m_texture = 0;
    GLint m_blendSrcRGB = 0;
    GLint m_blendSrcAlpha = 0;
    GLint m_blendDstRGB = 0;
    GLint m_blendDstAlpha = 0;
    GLboolean m_colorMask[4] = {};
    GLint m_depthFunc = GL_LESS;
    GLboolean m_depthMask = GL_TRUE;
    GLfloat m_clearColor[4] = {};
    GLdouble m_clearDepth = 1.0;
    GLboolean m_blend = GL_FALSE;
    GLboolean m_scissor = GL_FALSE;
    GLboolean m_depth = GL_FALSE;
    GLboolean m_cull = GL_FALSE;
};

/** The framebuffer, array buffer, vertex array and texture units 1 and 2 a draw that binds its own resources leaves
 * behind; made right after a GlStateScope, it ends before it */
class GlBindingsScope {
public:
    GlBindingsScope () {
	glGetIntegerv (GL_DRAW_FRAMEBUFFER_BINDING, &this->m_framebuffer);
	glGetIntegerv (GL_READ_FRAMEBUFFER_BINDING, &this->m_readFramebuffer);
	glGetIntegerv (GL_ARRAY_BUFFER_BINDING, &this->m_arrayBuffer);
	glGetIntegerv (GL_VERTEX_ARRAY_BINDING, &this->m_vertexArray);
	glActiveTexture (GL_TEXTURE1);
	glGetIntegerv (GL_TEXTURE_BINDING_2D, &this->m_texture1);
	glActiveTexture (GL_TEXTURE2);
	glGetIntegerv (GL_TEXTURE_BINDING_2D, &this->m_texture2);
    }

    GlBindingsScope (const GlBindingsScope&) = delete;
    GlBindingsScope& operator= (const GlBindingsScope&) = delete;

    ~GlBindingsScope () {
	glBindVertexArray (static_cast<GLuint> (this->m_vertexArray));
	glBindBuffer (GL_ARRAY_BUFFER, static_cast<GLuint> (this->m_arrayBuffer));
	glActiveTexture (GL_TEXTURE2);
	glBindTexture (GL_TEXTURE_2D, static_cast<GLuint> (this->m_texture2));
	glActiveTexture (GL_TEXTURE1);
	glBindTexture (GL_TEXTURE_2D, static_cast<GLuint> (this->m_texture1));
	glBindFramebuffer (GL_DRAW_FRAMEBUFFER, static_cast<GLuint> (this->m_framebuffer));
	glBindFramebuffer (GL_READ_FRAMEBUFFER, static_cast<GLuint> (this->m_readFramebuffer));
    }

private:
    GLint m_framebuffer = 0;
    GLint m_readFramebuffer = 0;
    GLint m_arrayBuffer = 0;
    GLint m_vertexArray = 0;
    GLint m_texture1 = 0;
    GLint m_texture2 = 0;
};
}
