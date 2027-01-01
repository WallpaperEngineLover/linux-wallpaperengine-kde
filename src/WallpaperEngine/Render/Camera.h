#pragma once

#include <optional>

#include "WallpaperEngine/Render/Wallpapers/CScene.h"
#include <glm/mat4x4.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include "WallpaperEngine/Data/Model/Wallpaper.h"

namespace WallpaperEngine::Render::Wallpapers {
class CScene;
}

namespace WallpaperEngine::Render {
using namespace WallpaperEngine::Data::Model;

class Camera {
public:
    Camera (Wallpapers::CScene& scene, const SceneData::Camera& camera);
    ~Camera () = default;

    // width/height is the layout objects are positioned in, canvas the rendered size centered on it (0 = layout size)
    void setOrthogonalProjection (float width, float height, float canvasWidth = 0.0f, float canvasHeight = 0.0f);
    // 3D scenes: the scene camera becomes perspective, getProjection/getLookAt stay screen space for 2D layers
    void setPerspectiveProjection (float width, float height);

    [[nodiscard]] const glm::vec3& getCenter () const;
    [[nodiscard]] const glm::vec3& getEye () const;
    [[nodiscard]] const glm::vec3& getConfiguredEye () const;
    [[nodiscard]] const glm::vec3& getUp () const;
    [[nodiscard]] const glm::mat4& getProjection () const;
    [[nodiscard]] const glm::mat4& getLookAt () const;
    [[nodiscard]] const glm::mat4& getFullscreenProjection () const;
    [[nodiscard]] Wallpapers::CScene& getScene () const;
    [[nodiscard]] bool isOrthogonal () const;
    /** where it looks, straight into the scene for an orthographic one */
    [[nodiscard]] glm::vec3 getForward () const;
    [[nodiscard]] bool isPerspective () const;
    [[nodiscard]] const glm::mat4& getPerspective () const;
    [[nodiscard]] const glm::mat4& getView () const;
    [[nodiscard]] float getWidth () const;
    [[nodiscard]] float getHeight () const;
    [[nodiscard]] float getCanvasWidth () const;
    [[nodiscard]] float getCanvasHeight () const;
    [[nodiscard]] float getFov () const;
    [[nodiscard]] float getNearZ () const;
    [[nodiscard]] float getFarZ () const;

    void setWorldView (const glm::mat4& view);
    /** 2D scenes: general zoom times the camera object's zoom, scales around the scene center */
    void setZoom (float zoom);
    void setPerspectiveView (const glm::mat4& view, float fov);
    [[nodiscard]] const glm::mat4& getWorldView () const;
    [[nodiscard]] float getViewFov () const;
    // the canvas part the output shows as margins (left, right, bottom, top, y up, negative for letterboxing) and its
    // aspect; 2D scenes project it onto the scene buffer, 3D ones use the aspect; also rebuilds
    // "perspective" layers
    void setVisibleRegion (const glm::vec4& margins, float outputAspect);
    void updatePerspectiveLayers ();
    struct LayerCamera {
	glm::mat4 view;
	glm::mat4 projection;
	float distance;
    };
    [[nodiscard]] LayerCamera layerCamera () const;
    /** View projection of "perspective" layers, same space as getProjection () * getLookAt () in 2D scenes, WE's world
     *  in 3D ones */
    [[nodiscard]] const glm::mat4& getPerspectiveLayerViewProjection () const;

    struct PerspectiveCanvas {
	glm::vec3 eye;
	glm::vec3 bottomLeft;
	glm::vec3 bottomRight;
	glm::vec3 topLeft;
	float distance;
    };
    /** WE 2.9 thisScene.getPerspectiveCanvas (): 2D scenes only, the corners of the scene's own size
     * (engine.canvasSize) also when --expand-canvas shows more */
    [[nodiscard]] std::optional<PerspectiveCanvas> perspectiveCanvas () const;

private:
    float m_width;
    float m_height;
    glm::vec3 m_eye;
    float m_canvasWidth = 0.0f;
    float m_canvasHeight = 0.0f;
    bool m_isOrthogonal = false;
    bool m_isPerspective = false;
    glm::mat4 m_perspective = {};
    glm::mat4 m_view = {};
    glm::mat4 m_projection = {};
    glm::mat4 m_lookat = {};
    glm::mat4 m_worldView = glm::mat4 (1.0f);
    glm::mat4 m_orthogonal = {};
    glm::mat4 m_fullscreen = {};
    glm::vec4 m_margins = {};
    float m_outputAspect = 0.0f;
    float m_zoom = 1.0f;
    float m_viewFov = 0.0f;
    glm::mat4 m_perspectiveLayer = {};
    const SceneData::Camera& m_camera;
    Wallpapers::CScene& m_scene;
};
}
