#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <utility>

#include "ImageAdjustments.h"
#include "Types.h"
#include "WallpaperEngine/Assets/AssetLocator.h"

namespace WallpaperEngine::Data::Model {
using namespace WallpaperEngine::Assets;
struct Project {
    enum Type { Type_Scene = 0, Type_Web = 1, Type_Video = 2, Type_Unknown = 3, Type_StillImage = 4 };

    std::string title;
    Type type = Type_Unknown;
    /** Negative if not present */
    std::string workshopId;
    bool supportsAudioProcessing = false;
    Properties properties;
    WallpaperUniquePtr wallpaper;
    AssetLocatorUniquePtr assetLocator;
    ImageAdjustments imageAdjustments;
    /** Scene file WE opens (the base wallpaper's for a preset), keys script localStorage */
    std::filesystem::path sceneFile;
    /** scene.json "version", 0 when missing */
    int sceneVersion = 0;
    /** never given to another project, unlike its address: what caches key a project by */
    uint64_t id = nextId ();
    /** minvalue/maxvalue of each audio reactive script as loaded: audio sensitivity always scales from these */
    mutable std::map<const DynamicValue*, std::pair<float, float>> unscaledAudioRanges;

    static uint64_t nextId () {
	static std::atomic<uint64_t> last = 0;
	return ++last;
    }
};
};
