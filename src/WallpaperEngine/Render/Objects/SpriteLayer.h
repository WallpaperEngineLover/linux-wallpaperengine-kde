#pragma once

#include <GL/glew.h>
#include <glm/glm.hpp>

namespace WallpaperEngine::Render::Objects {
/** what WE's sprite transform reads of the renderer: eye (+136), view vectors (+400 forward, +412 right, +424 up) */
struct SpriteView {
    glm::vec3 eye {};
    glm::vec3 right { 1.0f, 0.0f, 0.0f };
    glm::vec3 up { 0.0f, 1.0f, 0.0f };
    glm::vec3 forward { 0.0f, 0.0f, -1.0f };
    /** world to view, its rows are right, up and -forward */
    glm::mat4 view { 1.0f };
    bool orthographic = false;
};

struct SpriteTransformInput {
    int orientation = 0;
    glm::vec3 axis { 0.0f, 1.0f, 0.0f };
    /** degrees */
    float rotation = 0.0f;
    bool worldSpace = true;
    bool cameraRelative = false;
    bool orientTowardsScreenCenter = false;
    float size = 1.0f;
    /** the albedo's height / width, scales the second axis */
    float aspect = 1.0f;
};

/**
 * WE 2.9's sprite transform: columns are the quad's x and y axes (object scale, size, aspect), the facing direction and
 * the position. The occlusion test variant always faces the camera and skips the roll
 */
[[nodiscard]] glm::mat4
spriteTransform (const SpriteTransformInput& input, const glm::mat4& world, const SpriteView& view, bool occlusionTest);

/**
 * The fade a sprite's occlusion query gives: covered samples per pixel against the test quad's expected screen area,
 * 1 when fully visible. `distanceScale` is what was computed when the query was drawn
 */
[[nodiscard]] float
spriteOcclusionFade (GLuint samples, int msaaSamples, float viewportHeight, float aspect, float distanceScale);

/** 1 / (scale * size)^2 / scale, times the squared view depth of the test position in perspective scenes */
[[nodiscard]] float
spriteOcclusionDistanceScale (float occlusionTestScale, float size, const glm::vec3& position, const SpriteView& view);

/** the occlusion query of one sprite: WE's occlusiontest quad, counted against the scene depth, no colour written */
class SpriteOcclusion {
public:
    SpriteOcclusion () = default;
    ~SpriteOcclusion ();
    SpriteOcclusion (const SpriteOcclusion&) = delete;
    SpriteOcclusion& operator= (const SpriteOcclusion&) = delete;

    [[nodiscard]] GLuint samples ();
    /** right / up are the quad's half axes times 2 (occlusiontest.vert halves them again) */
    void draw (
	const glm::mat4& viewProjection, const glm::vec3& position, const glm::vec3& right, const glm::vec3& up,
	bool farPlane
    );

private:
    GLuint m_query = GL_NONE;
    GLuint m_program = GL_NONE;
    GLuint m_vao = GL_NONE;
    bool m_pending = false;
    GLuint m_samples = 0;
};
}
