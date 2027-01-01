#pragma once

#include <array>
#include <memory>
#include <optional>
#include <vector>

#include <GL/glew.h>

#include "EditorDrawing.h"

namespace WallpaperEngine::Render::Wallpapers {
class CScene;
}

namespace WallpaperEngine::Render {
/** Draws what the scripts' editorDraw left over the scene, into the bound framebuffer with the scene's depth */
class EditorDrawPass {
public:
    explicit EditorDrawPass (Wallpapers::CScene& scene);
    ~EditorDrawPass ();
    EditorDrawPass (const EditorDrawPass&) = delete;
    EditorDrawPass& operator= (const EditorDrawPass&) = delete;

    void render (glm::vec2 size);
    /** the floor and the axes of a 3D scene, before its layers: they cover it */
    void renderFloor (glm::vec2 size);

private:
    class Lit;

    [[nodiscard]] EditorDrawing::View view (glm::vec2 size) const;
    bool prepare ();
    [[nodiscard]] Lit* lit (bool depthTest);
    void upload (const std::vector<EditorDrawing::Vertex>& vertices) const;
    void
    draw (const std::vector<EditorDrawing::Vertex>& vertices, GLenum mode, bool depthTest, bool depthWrite, bool blend);

    Wallpapers::CScene& m_scene;
    EditorDrawing m_drawing {};
    GLuint m_program = GL_NONE;
    GLuint m_vao = GL_NONE;
    GLuint m_buffer = GL_NONE;
    bool m_failed = false;
    /** over everything, depth tested; none when the assets have no material for them */
    std::array<std::optional<std::unique_ptr<Lit>>, 2> m_lit;
};
}
