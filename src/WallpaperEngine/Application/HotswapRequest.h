#pragma once

#include <istream>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "WallpaperEngine/Data/Model/ImageAdjustments.h"

namespace WallpaperEngine::Application {
using Data::Model::ImageAdjustments;

enum class Switch { Off, On, Toggle };

[[nodiscard]] std::optional<Switch> parseSwitch (std::string_view value, bool allowToggle = false);
[[nodiscard]] bool resolveSwitch (Switch wanted, bool current);

struct HotswapRequest {
    std::optional<std::string> path;
    std::optional<std::string> prepare;
    std::optional<std::string> screen;
    // a layers=1 line makes disabledObjects/enabledObjects a full replacement
    bool layersProvided = false;
    std::vector<std::string> disabledObjects;
    std::vector<std::string> enabledObjects;
    bool effectsProvided = false;
    std::vector<std::string> disabledEffects;
    std::vector<std::string> enabledEffects;
    std::optional<bool> disableAnimations;
    bool propertiesProvided = false;
    std::map<std::string, std::string> properties;
    std::optional<int> volume;
    std::optional<int> fps;
    std::optional<std::string> batteryFps;
    std::optional<std::string> idlePause;
    std::optional<bool> lockPause;
    std::optional<std::string> xray;
    std::optional<std::string> scaling;
    std::optional<std::string> zoom;
    std::optional<std::string> offset;
    std::optional<std::string> alignment;
    std::optional<Switch> disableParallax;
    std::optional<bool> expandCanvas;
    std::optional<bool> repairAssets;
    std::optional<std::string> cornerColor;
    ImageAdjustments imageAdjustments;
    bool imageAdjustmentsProvided = false;
    std::optional<std::string> speed;
    std::optional<std::string> videoStart;
    std::optional<std::string> videoEnd;
    std::optional<std::string> videoSegments;
    std::optional<std::string> hwdec;
    std::optional<std::string> hrtf;
    std::optional<std::string> audioInput;
    std::optional<std::string> audioInputVolume;
    std::optional<std::string> audioInputThreshold;
    std::optional<std::string> transition;
    std::optional<std::string> windowSize;
    std::optional<std::string> timeline;
    std::optional<std::string> transitionDuration;
    std::optional<Switch> pause;
    std::optional<Switch> mute;
    bool next = false;
    std::optional<std::string> videoSeek;
    std::optional<std::string> audioScreen;
    std::optional<std::string> ambientVolume;
    bool audioSensitivityProvided = false;
    std::map<std::string, std::string> audioSensitivity;
    bool soundVolumeProvided = false;
    std::map<std::string, std::string> soundVolume;

    [[nodiscard]] bool empty () const;
};

[[nodiscard]] HotswapRequest parseHotswapRequest (std::istream& file);

/** the editor's playhead over all timelines, in seconds: "1.5" holds them there, "play:1.5" goes on from there, "off"
 */
bool applyTimelinePreview (const std::string& value);
}
