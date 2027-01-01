#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "ImageAdjustments.h"
#include "WallpaperEngine/VideoPlayback/VideoSegment.h"

namespace WallpaperEngine::Data::Model {
/** What the user changed on one wallpaper. Object ids and property names mean something else in the next one, so every
 * screen has its own and a new wallpaper starts without the last one's */
struct WallpaperOverrides {
    std::vector<std::string> disabledObjects;
    std::vector<std::string> enabledObjects;
    std::vector<std::string> disabledEffects;
    std::vector<std::string> enabledEffects;
    std::map<std::string, std::string> properties;
    std::map<std::string, float> audioSensitivity;
    std::map<std::string, float> soundVolume;
    ImageAdjustments imageAdjustments;
    VideoPlayback::VideoSegments videoSegments;

    /** nothing when neither list names the object, by its id or its name */
    [[nodiscard]] std::optional<bool> objectVisibility (int id, const std::string& name) const;
    [[nodiscard]] std::optional<bool> effectVisibility (int id, const std::string& name) const;
    /** the value under the object's id or name, else the one for "*" */
    [[nodiscard]] std::optional<float> objectAudioSensitivity (int id, const std::string& name) const;
    [[nodiscard]] std::optional<float> objectSoundVolume (int id, const std::string& name) const;
};
}
