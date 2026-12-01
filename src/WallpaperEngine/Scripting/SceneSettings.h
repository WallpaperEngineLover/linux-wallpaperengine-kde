#pragma once

#include "WallpaperEngine/Data/Model/UserSetting.h"
#include "WallpaperEngine/Data/Model/Wallpaper.h"

#include <array>
#include <string_view>

namespace WallpaperEngine::Scripting {
enum class SceneSettingKind { Bool, Float, Int, Vec3 };

struct SceneSettingEntry {
    std::string_view name;
    SceneSettingKind kind = SceneSettingKind::Bool;
    Data::Model::UserSetting* (*get) (const Data::Model::Scene& scene) = nullptr;
    // clearenabled shows bloom's flag and takes no writes
    bool readOnly = false;
};

inline constexpr std::array<SceneSettingEntry, 47> SCENE_SETTINGS { {
    { "bloom", SceneSettingKind::Bool, [] (const auto& scene) { return scene.camera.bloom.enabled.get (); } },
    { "bloomstrength", SceneSettingKind::Float, [] (const auto& scene) { return scene.camera.bloom.strength.get (); } },
    { "bloomthreshold", SceneSettingKind::Float,
      [] (const auto& scene) { return scene.camera.bloom.threshold.get (); } },
    { "clearenabled", SceneSettingKind::Bool, [] (const auto& scene) { return scene.camera.bloom.enabled.get (); },
      true },
    { "clearcolor", SceneSettingKind::Vec3, [] (const auto& scene) { return scene.colors.clear.get (); } },
    { "ambientcolor", SceneSettingKind::Vec3, [] (const auto& scene) { return scene.colors.ambient.get (); } },
    { "skylightcolor", SceneSettingKind::Vec3, [] (const auto& scene) { return scene.colors.skylight.get (); } },
    { "fov", SceneSettingKind::Float, [] (const auto& scene) { return scene.camera.projection.fov.get (); } },
    { "nearz", SceneSettingKind::Float, [] (const auto& scene) { return scene.camera.projection.nearz.get (); } },
    { "farz", SceneSettingKind::Float, [] (const auto& scene) { return scene.camera.projection.farz.get (); } },
    { "camerafade", SceneSettingKind::Bool, [] (const auto& scene) { return scene.camera.fade.get (); } },
    { "camerashake", SceneSettingKind::Bool, [] (const auto& scene) { return scene.camera.shake.enabled.get (); } },
    { "camerashakespeed", SceneSettingKind::Float, [] (const auto& scene) { return scene.camera.shake.speed.get (); } },
    { "camerashakeamplitude", SceneSettingKind::Float,
      [] (const auto& scene) { return scene.camera.shake.amplitude.get (); } },
    { "camerashakeroughness", SceneSettingKind::Float,
      [] (const auto& scene) { return scene.camera.shake.roughness.get (); } },
    { "cameraparallax", SceneSettingKind::Bool,
      [] (const auto& scene) { return scene.camera.parallax.enabled.get (); } },
    { "cameraparallaxamount", SceneSettingKind::Float,
      [] (const auto& scene) { return scene.camera.parallax.amount.get (); } },
    { "cameraparallaxdelay", SceneSettingKind::Float,
      [] (const auto& scene) { return scene.camera.parallax.delay.get (); } },
    { "cameraparallaxmouseinfluence", SceneSettingKind::Float,
      [] (const auto& scene) { return scene.camera.parallax.mouseInfluence.get (); } },
    { "hdr", SceneSettingKind::Bool, [] (const auto& scene) { return scene.camera.bloom.hdr.get (); } },
    { "bloomhdrstrength", SceneSettingKind::Float,
      [] (const auto& scene) { return scene.camera.bloom.hdrStrength.get (); } },
    { "bloomhdrthreshold", SceneSettingKind::Float,
      [] (const auto& scene) { return scene.camera.bloom.hdrThreshold.get (); } },
    { "bloomhdrfeather", SceneSettingKind::Float,
      [] (const auto& scene) { return scene.camera.bloom.hdrFeather.get (); } },
    { "bloomhdrscatter", SceneSettingKind::Float,
      [] (const auto& scene) { return scene.camera.bloom.hdrScatter.get (); } },
    { "bloomhdriterations", SceneSettingKind::Int,
      [] (const auto& scene) { return scene.camera.bloom.hdrIterations.get (); } },
    { "bloomtint", SceneSettingKind::Vec3, [] (const auto& scene) { return scene.camera.bloom.tint.get (); } },
    { "fogdistance", SceneSettingKind::Bool, [] (const auto& scene) { return scene.fog.distanceEnabled.get (); } },
    { "fogdistancecolor", SceneSettingKind::Vec3, [] (const auto& scene) { return scene.fog.distanceColor.get (); } },
    { "fogdistancestart", SceneSettingKind::Float, [] (const auto& scene) { return scene.fog.distanceStart.get (); } },
    { "fogdistanceend", SceneSettingKind::Float, [] (const auto& scene) { return scene.fog.distanceEnd.get (); } },
    { "fogdistancestartdensity", SceneSettingKind::Float,
      [] (const auto& scene) { return scene.fog.distanceStartDensity.get (); } },
    { "fogdistanceenddensity", SceneSettingKind::Float,
      [] (const auto& scene) { return scene.fog.distanceEndDensity.get (); } },
    { "fogheight", SceneSettingKind::Bool, [] (const auto& scene) { return scene.fog.heightEnabled.get (); } },
    { "fogheightcolor", SceneSettingKind::Vec3, [] (const auto& scene) { return scene.fog.heightColor.get (); } },
    { "fogheightstart", SceneSettingKind::Float, [] (const auto& scene) { return scene.fog.heightStart.get (); } },
    { "fogheightend", SceneSettingKind::Float, [] (const auto& scene) { return scene.fog.heightEnd.get (); } },
    { "fogheightstartdensity", SceneSettingKind::Float,
      [] (const auto& scene) { return scene.fog.heightStartDensity.get (); } },
    { "fogheightenddensity", SceneSettingKind::Float,
      [] (const auto& scene) { return scene.fog.heightEndDensity.get (); } },
    { "perspectiveoverridefov", SceneSettingKind::Float,
      [] (const auto& scene) { return scene.camera.projection.perspectiveOverrideFov.get (); } },
    { "zoom", SceneSettingKind::Float, [] (const auto& scene) { return scene.camera.projection.zoom.get (); } },
    { "transparentsorting", SceneSettingKind::Bool,
      [] (const auto& scene) { return scene.transparentSorting.get (); } },
    { "gravitydirection", SceneSettingKind::Vec3,
      [] (const auto& scene) { return scene.physics.gravityDirection.get (); } },
    { "gravitystrength", SceneSettingKind::Float,
      [] (const auto& scene) { return scene.physics.gravityStrength.get (); } },
    { "windenabled", SceneSettingKind::Bool, [] (const auto& scene) { return scene.physics.windEnabled.get (); } },
    { "winddirection", SceneSettingKind::Vec3, [] (const auto& scene) { return scene.physics.windDirection.get (); } },
    { "windstrength", SceneSettingKind::Float, [] (const auto& scene) { return scene.physics.windStrength.get (); } },
    { "customsortorder", SceneSettingKind::Bool, [] (const auto& scene) { return scene.customSortOrder.get (); } },
} };

inline const SceneSettingEntry* findSceneSetting (std::string_view name) {
    for (const auto& entry : SCENE_SETTINGS) {
	if (entry.name == name) {
	    return &entry;
	}
    }

    return nullptr;
}
}
