#pragma once

#include <GL/glew.h>
#include <glm/glm.hpp>
#include <map>
#include <utility>
#include <vector>

namespace WallpaperEngine::Render::Wallpapers {
class CScene;
}

namespace WallpaperEngine::Data::Model {
class Light;
}

namespace WallpaperEngine::Render {
/**
 * Volumetric light of LightingV1 point and spot lights, wallpaper64.exe 2.8.42 sub_140196CE0 (one light into the light
 * buffer) and sub_140198D00 (blur, then added onto the scene before the next object that isn't a light)
 */
class Volumetrics {
public:
    /** What a light with castshadow hands its volume when shadows are on (sub_140196CE0 with the light's +824 matrix,
     *  +784 atlas transform and +800 point projection, all three written by sub_140190C80) */
    struct Shadow {
	glm::mat4 matrix {};
	const glm::vec4* atlasTransform = nullptr;
	glm::vec4 pointProjection {};
    };

    explicit Volumetrics (Wallpapers::CScene& scene);
    ~Volumetrics ();

    void renderLight (
	const Data::Model::Light& light, const glm::mat4& world, const glm::mat4& viewProjection, const Shadow* shadow
    );
    void composite ();
    /** A spot light's view projection (sub_14025D420), Direct3D depth 0..1, what its volume and cookie use */
    [[nodiscard]] static glm::mat4
    spotViewProjection (const Data::Model::Light& light, const glm::mat4& world, bool orthographic);
    /** WE's normalize for light bases (sub_14025D420, sub_1400DC250): the 0x5F375A86 inverse square root with one
     *  Newton step, up to 0.17% short of unit length */
    [[nodiscard]] static glm::vec3 approximateNormalize (const glm::vec3& vector);

private:
    struct Target {
	GLuint texture = GL_NONE;
	GLuint framebuffer = GL_NONE;
    };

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
    void release ();
    void copySceneDepth (GLint framebuffer);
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
    void drawFrontSide (const LightDraw& draw, bool nearIsFront);

    Wallpapers::CScene& m_scene;
    int m_quality;
    bool m_pending = false;
    glm::ivec2 m_size {};
    Target m_light;
    Target m_lightB;
    Target m_back;
    GLuint m_backDepth = GL_NONE;
    Target m_sceneDepth;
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
    GLuint m_frontPrograms[3][2][2] = {};
    GLuint m_blurProgram = GL_NONE;
    GLuint m_compositeProgram = GL_NONE;
};
}
