#pragma once

#include <GL/glew.h>
#include <glm/glm.hpp>
#include <memory>
#include <vector>

namespace WallpaperEngine::Render::Wallpapers {
class CScene;
}
namespace WallpaperEngine::Render::Objects {
class CImage;
class CMesh;
}

#include "WallpaperEngine/Render/Objects/PuppetCasterLocations.h"

namespace WallpaperEngine::Render {
class CFBO;

// LightingV1 shadow maps (2.8.42 atlas and matrices and casters): square tiles of one D32F
// atlas in WE's reversed depth, exactly what its lit materials compare
class ShadowMapping {
public:
    struct Entry {
	/** Direct3D clip space of WE (depth 0..1, reversed), one per viewport */
	glm::mat4 viewProjection[6] = {};
	bool point = false;
	int size = 0;
	glm::vec4* transform = nullptr;
	int x = 0;
	int y = 0;
    };

    explicit ShadowMapping (Wallpapers::CScene& scene, std::shared_ptr<const CFBO> atlas);
    ~ShadowMapping ();

    void render (std::vector<Entry>& entries);
    /** WE 2.9's SSAO prepass: the depth of the visible opaque models through the caster program into the bound
     *  framebuffer, with the scene's own (GL) view projection and its culling one; with normals (ultra) the models
     *  whose pass has a v_WorldNormal also write it to the colour attachment */
    void renderSceneDepth (const glm::mat4& viewProjection, const glm::mat4& cullViewProjection, bool normals);

    /** Size of one shadow tile for WE's shadow quality 1..4 */
    [[nodiscard]] static int tileSize (int quality);
    /** Right handed PerspectiveFov with Direct3D's reversed depth, like WE's device */
    [[nodiscard]] static glm::mat4 perspective (float fovRadians, float aspect, float near, float far);

private:
    void setup ();
    /** The row packing, returns the space the tiles take */
    static glm::ivec2 pack (std::vector<Entry>& entries);
    /** what casts shadows this frame: models first, then puppet image layers */
    struct Casters {
	std::vector<Objects::CMesh*> meshes;
	std::vector<Objects::CImage*> puppets;
    };

    [[nodiscard]] Casters collectCasters () const;
    void drawCasters (const Casters& casters, const glm::mat4& viewProjection, const glm::mat4& direct3D) const;

    Wallpapers::CScene& m_scene;
    std::shared_ptr<const CFBO> m_atlas;
    GLuint m_program = GL_NONE;
    GLint m_modelViewProjection = -1;
    GLint m_alphaTest = -1;
    GLint m_normals = -1;
    Objects::PuppetCasterLocations m_puppetLocations;
};
}
