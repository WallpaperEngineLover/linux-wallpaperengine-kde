#pragma once

#include <GL/glew.h>

namespace WallpaperEngine::Render {
/**
 * WE's materials/util/depthresolve.json: a multisampled depth (and the SSAO normals drawn with it) read at sample 0 of
 * each pixel (texSample2DBackBuffer) into a single sampled target, which then holds exactly those values
 */
class DepthResolve {
public:
    DepthResolve () = default;
    ~DepthResolve ();
    DepthResolve (const DepthResolve&) = delete;
    DepthResolve& operator= (const DepthResolve&) = delete;

    /** into the bound framebuffer at its viewport; normals is GL_NONE when only depth is resolved, sample is
     *  firstSample () of their framebuffer */
    void resolve (GLuint depth, GLuint normals, int sample);
    /** with a multisampled framebuffer bound: the sample at Direct3D's standard position of sample 0 (the buffers hold
     *  rows top first like WE's, so a GL position within the pixel is the same Direct3D one) */
    [[nodiscard]] static int firstSample (int samples);

private:
    GLuint m_program = GL_NONE;
    GLint m_sample = -1;
    GLuint m_vao = GL_NONE;
    GLint m_hasNormals = -1;
};
}
