#pragma once

#include <set>
#include <string>
#include <unordered_set>

namespace WallpaperEngine::Assets {
class AssetLocator;
}

namespace WallpaperEngine::Data::Model {
class Object;

/**
 * WE 2.9's id registry of a scene: the scene, every object and every material file it loads the first time take an
 * id from one counter, which skips the ids objects (and their effects) brought in their json. Scripts only see these
 * numbers through getLayerByID (live probe tools/wecompare/probes/layer_ids.py).
 */
class ObjectIds {
public:
    int allocate ();
    void take (int id);
    /** a layer's own id: the json one when it is a non-zero number, else the next free one */
    int place (const Object& object, bool hasJsonId);
    /** what a layer loads right after taking its id: material files not seen before (a 3D model's from its .mdl, read
     *  through `assets`), one more for a particle system */
    void loadsOf (const Object& object, const WallpaperEngine::Assets::AssetLocator* assets = nullptr);
    /** what the scene loads after its objects: the font material of the first text, the four post materials */
    void finishLoad (bool hasText);

private:
    void material (const std::string& file);

    int m_counter = 0;
    std::set<int> m_taken;
    std::unordered_set<std::string> m_materials;
    std::unordered_set<std::string> m_models;
};
}
