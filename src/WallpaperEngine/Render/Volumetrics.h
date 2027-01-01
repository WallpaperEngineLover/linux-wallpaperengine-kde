#pragma once

#include <GL/glew.h>
#include <array>
#include <glm/glm.hpp>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "RenderTarget.h"

namespace WallpaperEngine::Render::Wallpapers {
class CScene;
}

namespace WallpaperEngine::Data::Model {
class Light;
}

namespace WallpaperEngine::Render {
/** Volumetric light of LightingV1 point and spot lights: each one goes into the shared light buffer, which is blurred
 *  and added onto the scene before the next object that isn't a light */
class Volumetrics {
public:
    /** What a light with castshadow hands its volume when shadows are on (the light's +824 matrix, +784 atlas
     *  transform and +800 point projection, all three written) */
    struct Shadow {
	glm::mat4 matrix {};
	const glm::vec4* atlasTransform = nullptr;
	glm::vec4 pointProjection {};
	glm::vec2 pointScale {};
	const glm::mat4* cascades = nullptr;
	const glm::vec4* cascadeTransforms = nullptr;
    };

    explicit Volumetrics (Wallpapers::CScene& scene);
    ~Volumetrics ();

    void renderLight (
	const Data::Model::Light& light, const glm::mat4& world, const glm::mat4& viewProjection, const Shadow* shadow
    );
    void composite ();
    /** something was drawn since the last light, the next one copies the scene's depth again */
    void forgetDepth () { this->m_depthFrom = -1; }
    /** A spot light's view projection, Direct3D depth 0..1, what its volume and cookie use */
    [[nodiscard]] static glm::mat4
    spotViewProjection (const Data::Model::Light& light, const glm::mat4& world, bool orthographic);
    /** its projection alone (twice the outer cone, near 0.05 or 1 in orthographic scenes, far the radius) */
    [[nodiscard]] static glm::mat4 spotProjection (const Data::Model::Light& light, bool orthographic);
    /** WE's normalize for light bases: the 0x5F375A86 inverse square root with one
     *  Newton step, up to 0.17% short of unit length */
    [[nodiscard]] static glm::vec3 approximateNormalize (const glm::vec3& vector);

private:
    struct Mesh {
	GLuint vao = GL_NONE;
	GLuint vertices = GL_NONE;
	GLuint indices = GL_NONE;
	GLsizei indexCount = 0;
	/** +1 counterclockwise seen from outside, -1 clockwise */
	float winding = 1.0f;
    };

    void setup ();
    static void upload (Mesh& mesh, const std::vector<glm::vec3>& vertices, const std::vector<GLushort>& indices);
    void allocate (glm::ivec2 size);
    glm::ivec2 fitBuffers ();
    void setView (const glm::mat4& viewProjection);
    void release ();
    void copySceneDepth (GLint framebuffer);
    /** kind 0 a point light, 1 a spot, 2 a spot with a cookie; inside: the eye is in the volume */
    GLuint frontProgram (int kind, bool shadowed, bool inside);
    GLuint directionalProgram (bool shadowed);
    /** WE 2.9: a directional light's volume, the whole screen up to the light's distance */
    void renderDirectional (const Data::Model::Light& light, const Shadow* shadow);
    struct LightVolume {
	glm::mat4 volume;
	glm::mat4 lightViewProjection;
	bool inside;
    };
    struct LightDraw {
	const Data::Model::Light& light;
	const glm::mat4& world;
	const glm::mat4& viewProjection;
	const Shadow* shadow;
	const Mesh& mesh;
	LightVolume geometry;
	glm::ivec2 size;
	glm::vec3 origin;
	float radius;
	bool spot;
	bool cookie;
	bool shadowed;
    };
    static LightVolume measureLightVolume (
	const Data::Model::Light& light, const glm::mat4& world, bool spot, bool cookie, float radius,
	const glm::vec3& probe, const glm::vec3& eye, const glm::vec3& forward, bool orthographic
    );
    void drawBackSide (const LightDraw& draw, bool nearIsFront);
    /** the first light since the last composite finds the light buffer empty */
    void startLightBuffer ();
    void drawFrontSide (const LightDraw& draw, bool nearIsFront);

    Wallpapers::CScene& m_scene;
    int m_quality;
    bool m_pending = false;
    glm::ivec2 m_size {};
    RenderTarget m_light;
    RenderTarget m_lightB;
    RenderTarget m_back;
    GLuint m_backDepth = GL_NONE;
    RenderTarget m_sceneDepth;
    glm::ivec2 m_sceneDepthSize {};
    Mesh m_sphere;
    Mesh m_cone;
    Mesh m_box;
    Mesh m_fullscreen;
    // the uniform locations of the programs below by program and name (the names are string literals: the pointer
    // is the key), asked of the driver once
    std::map<std::pair<GLuint, uintptr_t>, GLint> m_locations;
    GLint locate (GLuint program, const char* name);

    GLuint m_backProgram = GL_NONE;
    std::optional<std::array<GLuint, 2>> m_frontPrograms[3][2];
    GLuint m_blurProgram = GL_NONE;
    GLuint m_compositeProgram = GL_NONE;
    bool m_composes = false;
    GLuint m_combineProgram = GL_NONE;
    GLuint m_depthAwareBlurProgram = GL_NONE;
    GLuint m_directionalPrograms[2] = {};
    std::string m_fogDefines;
    GLint m_depthFrom = -1;
    glm::mat4 m_inverseViewProjection {};
    glm::vec3 m_eye {};
    glm::vec3 m_forward {};
    void useSceneDepth (GLuint program);
};
}
