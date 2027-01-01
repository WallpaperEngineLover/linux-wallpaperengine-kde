#pragma once

#include <functional>
#include <optional>

#include <GL/glew.h>
#include <glm/glm.hpp>

#include "WallpaperEngine/Render/PathRibbon.h"

namespace WallpaperEngine::Render::Objects::Effects {
class CPass;
}
namespace WallpaperEngine::Render {
class Camera;
}
namespace WallpaperEngine::Data::Model {
struct PathDeformData;
}

namespace WallpaperEngine::Render::Objects {
/** `world` is only asked for by a ribbon that faces the camera */
[[nodiscard]] PathRibbonSettings pathRibbonSettings (
    const Data::Model::PathDeformData& deform, const Camera& camera, const std::function<glm::mat4 ()>& world
);

/** The GL side of WE 2.9's path deformation: the ribbon's buffers, rebuilt when the path or the settings change, and
 * the geometry a PATHDEFORMATION pass draws instead of its quad */
class PathRibbonMesh {
public:
    PathRibbonMesh () = default;
    ~PathRibbonMesh ();
    PathRibbonMesh (const PathRibbonMesh&) = delete;
    PathRibbonMesh& operator= (const PathRibbonMesh&) = delete;

    /** without a curve nothing is drawn (WE builds no ribbon then and skips the draw) */
    void update (const PathCurve* curve, const PathRibbonSettings& settings, const glm::vec2& size);
    /** the pass draws the ribbon with the matrices below and g_PathDeformationUVScale / g_PathDeformationReveal; one
     *  that lays the layer's buffer on it takes the whole buffer */
    void attach (Effects::CPass& pass, bool overBuffer = false);
    /** the prelighting of an image with more passes: lit where the ribbon lies, drawn flat into the layer's buffer */
    void attachPrelight (Effects::CPass& pass);
    [[nodiscard]] std::optional<glm::vec2> pick (const glm::vec2& ndc) const;

    glm::vec2 uvScale { 1.0f };
    glm::vec2 reveal { -1.0f, 0.0f };
    glm::mat4 model { 1.0f };
    glm::mat4 mvp { 1.0f };

private:
    void setGeometry (Effects::CPass& pass);

    GLuint m_vertices = GL_NONE;
    GLuint m_indices = GL_NONE;
    GLsizei m_count = 0;
    PathRibbon m_ribbon;
    /** the curve's serial, 0 for none */
    uint64_t m_builtFor = 0;
    std::optional<PathRibbonSettings> m_builtWith;
    glm::vec2 m_builtSize { 0.0f };
    glm::vec2 m_bufferScale { 1.0f };
    glm::mat4 m_flatProjection { 1.0f };
};
}
