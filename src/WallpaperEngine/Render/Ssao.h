#pragma once

#include <GL/glew.h>
#include <glm/glm.hpp>

#include "RenderTarget.h"

namespace WallpaperEngine::Render::Wallpapers {
class CScene;
}

namespace WallpaperEngine::Render {
/**
 * WE 2.9's ambient occlusion: every frame of a 3D scene the opaque models' depth is drawn first,
 * assets/shaders/ssao.frag turns it into visibility (r) and sqrt (eye depth) (g) at half the output size (at most
 * 1280x720) and blurs it once; lit materials with SCENESSAO take ambient light away by it (common_scene_ssao.h)
 */
class Ssao {
public:
    explicit Ssao (Wallpapers::CScene& scene);
    ~Ssao ();
    Ssao (const Ssao&) = delete;
    Ssao& operator= (const Ssao&) = delete;

    /** the ssao setting at medium or more, a perspective scene and WE 2.9's ssao.frag in the assets */
    [[nodiscard]] bool active () const { return this->m_active; }
    void render ();
    [[nodiscard]] GLuint texture () const { return this->m_ao.texture; }
    /** g_TextureSSAOTexel: AO size and its stride in output pixels, x stays 0 until the first frame */
    [[nodiscard]] const glm::vec4* texel () const { return &this->m_texel; }

private:
    [[nodiscard]] bool setup ();
    void allocate (glm::ivec2 size);
    void release ();
    [[nodiscard]] GLuint compile (bool blur) const;

    Wallpapers::CScene& m_scene;
    int m_quality;
    bool m_active = false;
    glm::ivec2 m_size {};
    glm::ivec2 m_aoSize {};
    glm::vec4 m_texel {};
    RenderTarget m_depth;
    RenderTarget m_raw;
    RenderTarget m_ao;
    GLuint m_normals = GL_NONE;
    /** a multisampled scene draws the prepass like its own targets, depthresolve then reads sample 0 */
    int m_samples = 1;
    GLuint m_msFramebuffer = GL_NONE;
    GLuint m_msDepth = GL_NONE;
    GLuint m_msNormals = GL_NONE;
    int m_msSample = 0;
    GLuint m_aoProgram = GL_NONE;
    GLuint m_blurProgram = GL_NONE;
    GLuint m_vao = GL_NONE;
    struct {
	GLint resolution = -1;
	GLint projectionScale = -1;
	GLint params = -1;
	GLint linearize = -1;
	GLint right = -1;
	GLint up = -1;
	GLint forward = -1;
    } m_aoUniforms;
    GLint m_blurResolution = -1;
};
}
