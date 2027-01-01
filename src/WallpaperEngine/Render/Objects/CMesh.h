#pragma once

#include "ParticleMeshCollision.h"
#include "PuppetMeshFile.h"
#include "PuppetRig.h"
#include "SpriteLayer.h"
#include "WallpaperEngine/Render/ModelData.h"
#include "WallpaperEngine/Scripting/ScriptableObject.h"

#include <GL/glew.h>

#include <glm/mat3x3.hpp>
#include <glm/mat4x4.hpp>
#include <memory>
#include <optional>

namespace WallpaperEngine::Render::Objects {
using namespace WallpaperEngine::Data::Model;

struct ParsedModel;

class CMesh final : public Scripting::ScriptableObject, private PuppetRootMotionHost {
public:
    CMesh (Wallpapers::CScene& scene, const Mesh& mesh);
    ~CMesh () override;

    void setup () override;
    void render () override;
    void updateTextures () const override;
    void idleVideoTextures () const override;

    /** WE's draw phases of a transparentsorting scene: a model's solid parts go with the solid objects, its blended
     * ones with the sorted transparent objects; All is every other draw */
    enum class Phase { All, Solid, Blended };
    void setPhase (Phase phase) { this->m_phase = phase; }
    [[nodiscard]] bool hasParts (Phase phase) const;

    [[nodiscard]] const Mesh& getMesh () const;
    /** WE's sphere test against the six planes of a Direct3D style view projection */
    [[nodiscard]] static bool sphereOutsideFrustum (const glm::mat4& direct3D, const glm::vec3& center, float radius);
    [[nodiscard]] bool isSprite () const { return this->m_mesh.sprite.has_value (); }
    /** WE 2.9 sprite layer: g_AltModelMatrix (the facing quad) and g_Color4 (colour, alpha times the occlusion fade
     *  squared) */
    [[nodiscard]] const glm::mat4& getSpriteMatrix () const { return this->m_spriteMatrix; }
    [[nodiscard]] const glm::vec4& getSpriteColor4 () const { return this->m_spriteColor4; }
    [[nodiscard]] static uint32_t vertexStride (uint32_t format);
    [[nodiscard]] static std::optional<uint32_t> vertexComponentOffset (uint32_t format, uint32_t bit);
    /** The skeleton's pose for this frame, before cursor events and scripts like every object update */
    void updateAnimation ();
    /** a script's model data after applyData / replaceData: new vertices, or new parts when its shapes changed */
    void followModelData ();
    [[nodiscard]] PuppetRig& getRig () { return this->m_rig; }
    [[nodiscard]] const PuppetRig& getRig () const { return this->m_rig; }
    /** model +736: what g_MorphOffsets multiplies the target indices with */
    [[nodiscard]] uint32_t getMorphVertexCount () const { return this->m_morphVertexCount; }
    [[nodiscard]] int getBoneCount () const { return this->m_boneCount; }
    /** g_Bones: getBoneCount () float4x3 matrices, column major */
    [[nodiscard]] const std::vector<float>& getBones () const { return this->m_bones; }
    // posed bone in model space times the MDAT point's matrix, what attached children multiply with;
    // exact name match
    [[nodiscard]] std::optional<glm::mat4> getAttachmentMatrix (const std::string& name) const;
    [[nodiscard]] const glm::mat4& getModelMatrix () const;
    [[nodiscard]] const glm::mat3& getNormalMatrix () const;
    [[nodiscard]] const glm::mat4& getViewProjectionMatrix () const;
    [[nodiscard]] const glm::mat4& getModelViewProjectionMatrix () const;
    [[nodiscard]] const glm::mat4& getModelViewProjectionMatrixInverse () const;
    [[nodiscard]] const glm::vec3& getEyePosition () const;
    /** Union of the MDLV 17+ mesh boxes, +-131072 when it has no width */
    [[nodiscard]] const glm::vec3& getBoundsMin () const { return this->m_boundsMin; }
    [[nodiscard]] const glm::vec3& getBoundsMax () const { return this->m_boundsMax; }
    /** WE 2.9 collisionmodelstatic: the triangles of the meshes (not the flag 2 ones) in model space, built once */
    [[nodiscard]] const ParticleMeshCollision& staticCollision () const;
    /** Cursor hit test: the line through the cursor against the model's bounds in model space. ndc is in the scene
     *  buffer's clip space */
    [[nodiscard]] bool hitTest (const glm::vec2& ndc) const;
    [[nodiscard]] glm::vec3 cursorLocalPosition (const glm::vec2& ndc) const;
    /** hitBox: first bone box the cursor line enters, local becomes the entry point in its space */
    [[nodiscard]] std::optional<std::string> cursorHitBox (const glm::vec2& ndc, glm::vec3& local) const;
    // meshes blending "normal" or "alphatocoverage" into the bound shadow map;
    // cullViewProjection is the same viewport in WE's clip space for culling; scenePrepass is the SSAO depth prepass
    // (solid passes, back faces culled like the material) instead of a shadow map
    void updateMatrices ();
    /** with the matrices of the last updateMatrices */
    void renderShadowCaster (
	GLuint program, GLint modelViewProjection, GLint alphaTest, const glm::mat4& viewProjection,
	const glm::mat4& cullViewProjection, bool scenePrepass = false
    );

    class Part;
    struct MdlMesh;

    [[nodiscard]] static std::shared_ptr<ParsedModel> parseModel (const std::vector<char>& data);

private:
    [[nodiscard]] bool rootMotionEnabled () const override;
    [[nodiscard]] glm::mat4 rootMotionWorld () const override;
    void rootMotionMove (const glm::vec3& offset) override;
    [[nodiscard]] glm::vec3 rootMotionAngles () const override;
    void rootMotionTurn (const glm::vec3& angles) override;

    void addPart (MdlMesh mesh, const ModelData::Mesh* source);
    void buildModelDataParts ();

    [[nodiscard]] std::optional<glm::vec3> boxEntry (const glm::vec2& ndc) const;
    [[nodiscard]] bool outsideFrustum (const glm::mat4& direct3D) const;
    void updateBones ();
    void showAppearance ();
    void setupSprite ();
    [[nodiscard]] SpriteView spriteView () const;
    [[nodiscard]] SpriteTransformInput spriteInput () const;
    void updateSprite ();
    void drawSpriteOcclusion ();

    const Mesh& m_mesh;
    std::vector<MaterialUniquePtr> m_materials;
    std::vector<std::unique_ptr<Part>> m_parts;
    int m_partSerial = 0;
    mutable std::unique_ptr<ParticleMeshCollision> m_staticCollision;
    mutable uint64_t m_collisionContents = 0;

    glm::mat4 m_modelMatrix = glm::mat4 (1.0f);
    glm::mat3 m_normalMatrix = glm::mat3 (1.0f);
    glm::mat4 m_viewProjection = glm::mat4 (1.0f);
    glm::mat4 m_modelViewProjection = glm::mat4 (1.0f);
    glm::mat4 m_modelViewProjectionInverse = glm::mat4 (1.0f);
    glm::vec3 m_eyePosition = glm::vec3 (0.0f);
    glm::vec3 m_boundsMin = glm::vec3 (0.0f);
    glm::vec3 m_boundsMax = glm::vec3 (0.0f);
    /** model +760/+772: visible animation layers' MDLA v5 boxes, else the.mdl bounds */
    glm::vec3 m_cullMin = glm::vec3 (0.0f);
    glm::vec3 m_cullMax = glm::vec3 (0.0f);
    std::shared_ptr<ModelData::Model> m_modelData = nullptr;
    PuppetRig m_rig;
    std::vector<MdlvMeshes::AppearanceGroup> m_appearanceGroups;
    std::vector<uint16_t> m_appearance;
    uint32_t m_meshCount = 0;
    /** with appearances, per mesh of the file: the bones whose boxes count while it is drawn */
    std::vector<std::vector<uint32_t>> m_meshBones;
    int m_boneCount = 0;
    uint32_t m_morphVertexCount = 0;
    std::vector<float> m_bones = {};
    uint64_t m_modelStructure = 0;
    Phase m_phase = Phase::All;
    glm::mat4 m_spriteMatrix = glm::mat4 (1.0f);
    glm::vec4 m_spriteColor4 = glm::vec4 (1.0f);
    /** the albedo's height / width */
    float m_spriteAspect = 1.0f;
    /** sprite +820: what the last occlusion test's samples are measured against */
    float m_spriteDistanceScale = 0.0f;
    uint32_t m_spriteTestFrame = 0;
    std::unique_ptr<SpriteOcclusion> m_spriteOcclusion;
};
}
