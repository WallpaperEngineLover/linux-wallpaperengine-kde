#pragma once

#include <string>

#include "WallpaperEngine/Render/Helpers/ContextAware.h"

#include "WallpaperEngine/Render/Wallpapers/CScene.h"

namespace WallpaperEngine::Render::Wallpapers {
class CScene;
}

namespace WallpaperEngine::Render {
class CObject : public Helpers::ContextAware, public TypeCaster {
public:
    CObject (Wallpapers::CScene& scene, const Object& object);
    ~CObject () override = default;

    virtual void setup ();
    virtual void render ();
    /** steps the videos and GIFs its passes sample, before anything of the frame is drawn */
    virtual void updateTextures () const;
    /** nothing draws it for now, its videos stand still until a pass binds them again */
    virtual void idleVideoTextures () const;

    [[nodiscard]] Wallpapers::CScene& getScene () const;
    [[nodiscard]] const AssetLocator& getAssetLocator () const;
    [[nodiscard]] int getId () const;
    /** the id scripts find it by: what one asked for in createLayer, also when another layer still had it */
    [[nodiscard]] int getScriptId () const;
    void setScriptId (int id);
    [[nodiscard]] const Object& getObject () const;
    [[nodiscard]] const std::string& getName () const;
    void setName (std::string name);

private:
    Wallpapers::CScene& m_scene;
    const Object& m_object;
    std::string m_name;
    int m_scriptId;
};
}