#pragma once

#include <vector>

#include "WallpaperEngine/Data/JSON.h"
#include "WallpaperEngine/Data/Model/Object.h"

namespace WallpaperEngine::Data::Model {
struct ObjectData;
}

namespace WallpaperEngine::Data::Parsers {
using JSON = WallpaperEngine::Data::JSON::JSON;
using namespace WallpaperEngine::Data::Model;

class ObjectParser {
public:
    static uint32_t parseAlignment (const std::string& alignment);
    static ObjectUniquePtr parse (const JSON& it, const Project& project);
    static ImageAnimationLayerUniquePtr parseAnimationLayer (const JSON& it, const Project& project);
    /** the ids of the paths and sources again, after they changed in the json of a finished object */
    static void readLayerReferences (const JSON& it, Object& object);

private:
    static ObjectUniquePtr parseObject (const JSON& it, const Project& project);
    static std::vector<int> parseDependencies (const JSON& it);
    static Model::ObjectData makeBaseData (const JSON& it, const Model::Project& project, int id, std::string name);
    static Model::ObjectData readBaseData (const JSON& it, const Model::Project& project);
    static std::vector<ObjectComponentDependency> parseComponentDependencies (const JSON& it);
    static RenderableSettings parseRenderable (const JSON& it, const Project& project);
    static SoundUniquePtr parseSound (const JSON& it, const Project& project, ObjectData base);
    static SoundPlaybackMode parsePlaybackMode (const std::string& mode);
    static ImageUniquePtr
    parseImage (const JSON& it, const Project& project, ObjectData base, const std::string& image);
    static ImageUniquePtr parseShape (const JSON& it, const Project& project, ObjectData base);
    static ParticleUniquePtr parseParticle (const JSON& it, const Project& project, ObjectData base, int depth = 0);
    static TextUniquePtr parseText (const JSON& it, const Project& project, ObjectData base);
    static LightUniquePtr parseLight (const JSON& it, const Project& project, ObjectData base);
    static MeshUniquePtr parseMesh (const JSON& it, const Project& project, ObjectData base);
    static MeshUniquePtr parseSprite (const JSON& it, const Project& project, ObjectData base);
    static SceneCameraUniquePtr parseCamera (const JSON& it, const Project& project, ObjectData base);
    static std::vector<ImageEffectUniquePtr> parseEffects (const JSON& it, const Project& project);
    static ImageEffectUniquePtr parseEffect (const JSON& it, const Project& project);
    static std::vector<ImageEffectPassOverrideUniquePtr>
    parseEffectPassOverrides (const JSON& it, const Project& project);
    static ImageEffectPassOverrideUniquePtr parseEffectPass (const JSON& it, const Project& project);
    static ComboMap parseComboMap (const JSON& it);
    static std::vector<ImageAnimationLayerUniquePtr> parseAnimationLayers (const JSON& it, const Project& project);

    static ParticleEmitter parseParticleEmitter (const JSON& it);
    static ParticleInitializerUniquePtr parseParticleInitializer (const JSON& it, const Properties& properties);
    static ParticleOperatorUniquePtr parseParticleOperator (const JSON& it, const Properties& properties);
    static ParticleRenderer parseParticleRenderer (const JSON& it);
    static ParticleControlPoint parseParticleControlPoint (const JSON& it);
    static ParticleEventInput parseParticleEventInput (const JSON& it, ParticleEventInput fallback);
    static ParticleChild parseParticleChild (
	const JSON& it, const JSON& owner, const Project& project, const ObjectData& ownerBase, size_t index, int depth
    );
    static ParticleInstanceOverride parseParticleInstanceOverride (const JSON& it, const Properties& properties);
};
}
