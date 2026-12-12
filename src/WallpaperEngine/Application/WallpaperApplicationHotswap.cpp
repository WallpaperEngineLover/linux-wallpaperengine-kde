#include "WallpaperApplication.h"
#include "WallpaperEngine/Debugging/Profiling.h"

#include "ControlFileOwner.h"
#include "HotswapRequest.h"
#include "PlaylistSchedule.h"
#include "WallpaperEngine/Render/Transition.h"

#include <cstdio>
#include <cstdlib>

#include "WallpaperEngine/Application/ApplicationState.h"
#include "WallpaperEngine/Audio/Drivers/Detectors/PulseAudioPlayingDetector.h"
#include "WallpaperEngine/Data/Utils/FileIo.h"
#include "WallpaperEngine/Data/Utils/FiniteFloat.h"
#include "WallpaperEngine/Data/Utils/Trim.h"
#ifdef ENABLE_WAYLAND
#include "WallpaperEngine/Desktop/HostWayland.h"
#endif
#include "WallpaperEngine/FileSystem/Container.h"
#include "WallpaperEngine/Led/LedHub.h"
#include "WallpaperEngine/Logging/Log.h"
#include "WallpaperEngine/Logging/ThreadGuard.h"
#include "WallpaperEngine/Render/Drivers/VideoFactories.h"
#include "WallpaperEngine/Render/Fonts/SystemFonts.h"
#include "WallpaperEngine/Render/RenderContext.h"
#include "WallpaperEngine/Render/Shaders/ShaderCache.h"
#include "WallpaperEngine/Render/Wallpapers/CScene.h"
#include "WallpaperEngine/Render/Wallpapers/CSplat.h"
#include "WallpaperEngine/Render/Wallpapers/CVideo.h"
#include "WallpaperEngine/Render/Wallpapers/CWeb.h"
#include "WallpaperEngine/Scripting/LocalStorage.h"

#include "WallpaperEngine/Data/Dumpers/StringPrinter.h"
#include "WallpaperEngine/Data/Parsers/ProjectParser.h"
#include "WallpaperEngine/Data/Utils/AudioSensitivity.h"

#include "WallpaperEngine/Data/Model/Property.h"
#include "WallpaperEngine/Data/Model/Wallpaper.h"
#include "WallpaperEngine/Debugging/CallStack.h"
#include "WallpaperEngine/FileSystem/Adapters/MediaCover.h"
#include "WallpaperEngine/Media/DBusMediaSource.h"

#include "WallpaperEngine/WebBrowser/CEF/BrowserClient.h"
#include "WallpaperEngine/WebBrowser/CEF/PageBridge.h"
#include "WallpaperEngine/WebBrowser/CEF/SharedMemoryRenderHandler.h"
#include "WallpaperEngine/WebBrowser/IPC/WebHostSharedMemory.h"
#include "include/cef_browser.h"

#if DEMOMODE
#include "recording.h"
#endif

#include <algorithm>
#include <cctype>
#include <chrono>
#include <climits>
#include <csignal>
#include <ctime>
#include <fstream>
#include <numeric>
#include <ranges>
#include <sstream>
#include <thread>
#include <unistd.h>
#include <utility>

using WallpaperEngine::Data::Utils::parseFiniteFloat;

using namespace WallpaperEngine::Assets;
using namespace WallpaperEngine::Application;
using namespace WallpaperEngine::Data::Model;
using namespace WallpaperEngine::FileSystem;

namespace {
// a scene or a web page that was built as one takes property changes without a reload
bool takesPropertiesLive (const Project& project, const WallpaperEngine::Render::CWallpaper* wallpaper) {
    using namespace WallpaperEngine::Render::Wallpapers;

    if (wallpaper == nullptr) {
	return false;
    }

    return (project.wallpaper->is<Scene> () && wallpaper->is<CScene> ())
	|| (project.wallpaper->is<Web> () && (wallpaper->is<CWeb> () || wallpaper->is<CSplat> ()));
}

// new property values reach a scene's scripts and a page's host only when they are told
void announceProperties (
    WallpaperEngine::Render::CWallpaper& wallpaper, const std::vector<std::string>& names,
    const std::map<std::string, std::string>& values
) {
    using namespace WallpaperEngine::Render::Wallpapers;

    if (wallpaper.is<CScene> ()) {
	wallpaper.as<CScene> ()->getScriptEngine ().notifyUserPropertiesChanged (names);
    } else if (wallpaper.is<CWeb> ()) {
	wallpaper.as<CWeb> ()->setPropertyOverrides (values);
    }
}

// a layers=1 or effects=1 line with empty lists asks for what a clean build already has
bool matchesCleanList (
    const bool provided, const std::vector<std::string>& disabled, const std::vector<std::string>& enabled
) {
    return !provided || (disabled.empty () && enabled.empty ());
}

template <class Map, class Fallback> auto valueOr (const Map& map, const std::string& key, const Fallback& fallback) {
    const auto it = map.find (key);

    return it != map.end () ? it->second : fallback;
}
}

struct WallpaperApplication::OverrideSnapshot {
    std::vector<std::string> disabledObjects, enabledObjects, disabledEffects, enabledEffects;
    std::map<std::string, std::string> properties;
    std::map<std::string, float> audioSensitivity, soundVolume;
    Data::Model::ImageAdjustments windowImageAdjustments;
    VideoPlayback::VideoSegments videoSegments;
    std::map<std::string, Data::Model::ImageAdjustments> screenImageAdjustments;
    std::map<std::string, VideoPlayback::VideoSegments> screenVideoSegments;
    std::vector<Data::Model::ImageAdjustments> spanImageAdjustments;
};

std::optional<std::filesystem::path> WallpaperApplication::hotswapControlFile () const {
    const char* runtimeDir = getenv ("XDG_RUNTIME_DIR");
    const bool sharedTmp
	= !this->m_context.settings.general.controlFile.has_value () && (runtimeDir == nullptr || *runtimeDir == '\0');
    const auto controlFile = this->m_context.settings.general.controlFile.value_or (
	sharedTmp ? std::filesystem::path ("/tmp/lwe-control-" + std::to_string (geteuid ()))
		  : std::filesystem::path (runtimeDir) / "lwe-control"
    );

    // /tmp is shared, a file another user left there is not a request
    if (sharedTmp && belongsToAnotherUser (controlFile, geteuid ())) {
	sLog.error ("Hotswap requested but the control file belongs to another user: ", controlFile.string ());
	return std::nullopt;
    }

    return controlFile;
}

// overrides belong to the wallpaper they were set for (ids and generic property names collide), a new one only gets
// what its request carries
WallpaperApplication::OverrideSnapshot WallpaperApplication::takeOverrides (const HotswapTarget& target) {
    auto& general = this->m_context.settings.general;

    OverrideSnapshot previous {
	.disabledObjects = general.disabledObjects,
	.enabledObjects = general.enabledObjects,
	.disabledEffects = general.disabledEffects,
	.enabledEffects = general.enabledEffects,
	.properties = general.properties,
	.audioSensitivity = general.audioSensitivity,
	.soundVolume = general.soundVolume,
	.windowImageAdjustments = this->m_context.settings.render.window.imageAdjustments,
	.videoSegments = this->m_context.settings.render.videoSegments,
	.screenImageAdjustments = general.screenImageAdjustments,
	.screenVideoSegments = general.screenVideoSegments,
    };

    for (const auto& spanGroup : general.spanGroups) {
	previous.spanImageAdjustments.push_back (spanGroup.imageAdjustments);
    }

    general.disabledObjects.clear ();
    general.enabledObjects.clear ();
    general.disabledEffects.clear ();
    general.enabledEffects.clear ();
    general.properties.clear ();
    general.audioSensitivity.clear ();
    general.soundVolume.clear ();

    // per wallpaper like WE; an empty entry keeps the global parts off the new one
    if (target.has_value ()) {
	if (auto* spanGroup = this->findSpanGroup (*target); spanGroup != nullptr) {
	    spanGroup->imageAdjustments = {};
	} else {
	    general.screenImageAdjustments.erase (*target);
	}

	general.screenVideoSegments[*target] = {};
    } else {
	this->m_context.settings.render.window.imageAdjustments = {};
	this->m_context.settings.render.videoSegments.clear ();
	general.screenImageAdjustments.clear ();
	general.screenVideoSegments.clear ();

	for (auto& spanGroup : general.spanGroups) {
	    spanGroup.imageAdjustments = {};
	}
    }

    return previous;
}

void WallpaperApplication::restoreOverrides (const OverrideSnapshot& previous) {
    auto& general = this->m_context.settings.general;

    general.disabledObjects = previous.disabledObjects;
    general.enabledObjects = previous.enabledObjects;
    general.disabledEffects = previous.disabledEffects;
    general.enabledEffects = previous.enabledEffects;
    general.properties = previous.properties;
    general.audioSensitivity = previous.audioSensitivity;
    general.soundVolume = previous.soundVolume;
    this->m_context.settings.render.window.imageAdjustments = previous.windowImageAdjustments;
    this->m_context.settings.render.videoSegments = previous.videoSegments;
    general.screenImageAdjustments = previous.screenImageAdjustments;
    general.screenVideoSegments = previous.screenVideoSegments;

    for (size_t index = 0; index < general.spanGroups.size () && index < previous.spanImageAdjustments.size ();
	 index++) {
	general.spanGroups[index].imageAdjustments = previous.spanImageAdjustments[index];
    }
}

// before the path is loaded: a switch uses the transition that came with it
void WallpaperApplication::applyTransitionHotswap (const HotswapRequest& request) {
    if (request.transition.has_value ()) {
	if (WallpaperEngine::Render::parseTransition (*request.transition).has_value ()) {
	    this->m_context.settings.render.transition = *request.transition;
	    this->m_context.settings.render.transitionChosen = true;
	} else {
	    sLog.error ("Hotswap: ignoring invalid transition value: ", *request.transition);
	}
    }

    if (request.transitionDuration.has_value ()) {
	try {
	    this->m_context.settings.render.transitionMs = std::clamp (
		std::stoi (*request.transitionDuration), WallpaperEngine::Render::TRANSITION_MIN_MS,
		WallpaperEngine::Render::TRANSITION_MAX_MS
	    );
	    this->m_context.settings.render.transitionMsChosen = true;
	} catch (const std::exception&) {
	    sLog.error ("Hotswap: ignoring invalid transition-duration value: ", *request.transitionDuration);
	}
    }
}

void WallpaperApplication::applyPlaybackHotswap (const HotswapRequest& request) {
    if (request.volume.has_value ()) {
	if (this->m_mutedVolume.has_value ()) {
	    this->m_mutedVolume = std::clamp (*request.volume, 0, 128);
	} else {
	    this->applyVolumeHotswap (*request.volume);
	}
    }

    if (request.mute.has_value ()) {
	const bool muted = this->m_mutedVolume.has_value ();
	const bool wanted = resolveSwitch (*request.mute, muted);

	if (wanted && !muted) {
	    this->m_mutedVolume = this->m_context.settings.audio.volume;
	    this->applyVolumeHotswap (0);
	} else if (!wanted && muted) {
	    const int restore = *this->m_mutedVolume;

	    this->m_mutedVolume.reset ();
	    this->applyVolumeHotswap (restore);
	}
    }

    if (request.pause.has_value ()) {
	this->setUserPause (resolveSwitch (*request.pause, this->m_context.settings.render.userPause), true);
    }

    if (request.next) {
	const auto now = std::chrono::steady_clock::now ();

	for (auto& [screen, playlist] : this->m_activePlaylists) {
	    if (playlist.definition.items.size () > 1) {
		this->advancePlaylist (screen, playlist, now);
	    }
	}
    }
}

void WallpaperApplication::applyLiveHotswapSettings (const HotswapRequest& request, const HotswapTarget& target) {
    if (request.windowSize.has_value ()) {
	this->applyWindowSizeHotswap (*request.windowSize);
    }

    if (request.fps.has_value ()) {
	this->applyFpsHotswap (*request.fps);
    }

    if (request.batteryFps.has_value ()) {
	this->applyBatteryFpsHotswap (*request.batteryFps);
    }

    if (request.idlePause.has_value ()) {
	this->applyIdlePauseHotswap (*request.idlePause);
    }

    if (request.lockPause.has_value ()) {
	this->applyLockPauseHotswap (*request.lockPause);
    }

    if (request.xray.has_value ()) {
	this->applyXrayHotswap (*request.xray);
    }

    if (request.scaling.has_value ()) {
	this->applyScalingHotswap (target, *request.scaling);
    }

    if (request.zoom.has_value ()) {
	this->applyZoomHotswap (target, *request.zoom);
    }

    if (request.offset.has_value ()) {
	this->applyOffsetHotswap (target, *request.offset);
    }

    if (request.alignment.has_value ()) {
	this->applyAlignmentHotswap (target, *request.alignment);
    }

    if (request.disableParallax.has_value ()) {
	this->applyParallaxHotswap (
	    resolveSwitch (*request.disableParallax, this->m_context.settings.mouse.disableparallax)
	);
    }

    if (request.cornerColor.has_value ()) {
	this->applyCornerColorHotswap (target, *request.cornerColor);
    }

    if (request.imageAdjustmentsProvided) {
	this->applyImageAdjustmentsHotswap (target, request.imageAdjustments);
    }

    if (request.speed.has_value ()) {
	this->applySpeedHotswap (*request.speed);
    }

    if (request.videoStart.has_value () || request.videoEnd.has_value () || request.videoSegments.has_value ()) {
	this->applyVideoSegmentsHotswap (target, request.videoStart, request.videoEnd, request.videoSegments);
    }

    if (request.videoSeek.has_value ()) {
	this->applyVideoSeekHotswap (target, *request.videoSeek);
    }

    if (request.hwdec.has_value ()) {
	this->applyHwdecHotswap (*request.hwdec);
    }

    if (request.hrtf.has_value ()) {
	if (const auto mode = ApplicationContext::parseHrtfMode (*request.hrtf); mode.has_value ()) {
	    this->m_context.settings.audio.hrtf = *mode;
	} else {
	    sLog.error ("Hotswap: ignoring invalid hrtf value: ", *request.hrtf);
	}
    }

    if (request.audioInput.has_value () || request.audioInputVolume.has_value ()
	|| request.audioInputThreshold.has_value ()) {
	this->applyAudioInputHotswap (request.audioInput, request.audioInputVolume, request.audioInputThreshold);
    }

    if (request.audioScreen.has_value ()) {
	this->applyAudioScreenHotswap (*request.audioScreen);
    }

    if (request.ambientVolume.has_value ()) {
	this->applyAmbientVolumeHotswap (*request.ambientVolume);
    }

    if (request.soundVolumeProvided) {
	this->applySoundVolumeHotswap (request.soundVolume);
    }
}

bool WallpaperApplication::applySceneHotswapSettings (
    const HotswapRequest& request, std::vector<std::string>& changedProperties
) {
    bool sceneSettingsChanged = false;

    if (request.expandCanvas.has_value ()) {
	sceneSettingsChanged = this->m_context.settings.general.expandCanvas != *request.expandCanvas;
	this->m_context.settings.general.expandCanvas = *request.expandCanvas;
    }

    if (request.repairAssets.has_value ()) {
	sceneSettingsChanged |= this->m_context.settings.general.repairAssets != *request.repairAssets;
	this->m_context.settings.general.repairAssets = *request.repairAssets;
    }

    if (request.layersProvided) {
	this->m_context.settings.general.disabledObjects = request.disabledObjects;
	this->m_context.settings.general.enabledObjects = request.enabledObjects;
    }

    if (request.effectsProvided) {
	this->m_context.settings.general.disabledEffects = request.disabledEffects;
	this->m_context.settings.general.enabledEffects = request.enabledEffects;
    }

    if (request.disableAnimations.has_value ()) {
	this->m_context.settings.render.freezeAnimations = *request.disableAnimations;
    }

    if (request.propertiesProvided) {
	auto& properties = this->m_context.settings.general.properties;

	for (const auto& [name, value] : request.properties) {
	    if (const auto previous = properties.find (name);
		previous == properties.end () || previous->second != value) {
		changedProperties.push_back (name);
	    }

	    properties[name] = value;
	}
    }

    if (request.audioSensitivityProvided) {
	for (const auto& [object, text] : request.audioSensitivity) {
	    try {
		this->m_context.settings.general.audioSensitivity[object] = parseFiniteFloat (text);
	    } catch (const std::exception&) {
		sLog.error ("Hotswap: ignoring invalid audio-sensitivity value: ", text);
	    }
	}
    }

    return sceneSettingsChanged;
}

// the outgoing project must outlive setWallpaper(), the old wallpaper keeps a reference into it
bool WallpaperApplication::swapBackgrounds (const HotswapRequest& request, const HotswapTarget& target) {
    bool swapped = false;

    for (auto& [screen, background] : this->m_backgrounds) {
	if (!this->hotswapReaches (target, screen)) {
	    continue;
	}

	const std::string currentPath = this->resolveScreenBackgroundPath (screen);
	const std::string targetPath = request.path.value_or (currentPath);
	const bool animate = request.path.has_value () && targetPath != currentPath;
	auto staged
	    = request.path.has_value () ? this->m_staged.extract (screen) : decltype (this->m_staged)::node_type {};
	const bool useStaged = !staged.empty () && staged.mapped ().path == targetPath && targetPath != currentPath
	    && this->canShowStaged (screen, staged.mapped (), request);

	try {
	    ProjectUniquePtr project;
	    std::shared_ptr<WallpaperEngine::Render::CWallpaper> prebuilt;

	    if (useStaged) {
		sLog.out ("Showing the prepared wallpaper on ", screen);
		project = std::move (staged.mapped ().project);
		prebuilt = std::move (staged.mapped ().wallpaper);
		this->armScreenshot ();
	    } else {
		project = this->loadBackground (
		    targetPath, targetPath == currentPath ? this->playlistItemPreset (screen, targetPath) : nullptr
		);
	    }

	    this->applyProjectSettings (*project);

	    auto outgoing = std::move (background);
	    background = std::move (project);

	    try {
		if (this->m_renderContext) {
		    this->installWallpaper (screen, *background, targetPath, true, animate, std::move (prebuilt));

		    // built without the request's properties, canShowStaged let only live ones through: they arrive as
		    // a live change does
		    const auto& installed = this->m_renderContext->getWallpapers ();

		    if (const auto shown = installed.find (screen);
			useStaged && !request.properties.empty () && shown != installed.end ()) {
			const auto keys = request.properties | std::views::keys;

			announceProperties (
			    *shown->second, { keys.begin (), keys.end () }, this->m_context.settings.general.properties
			);
		    }
		}
	    } catch (...) {
		project = std::move (background);
		background = std::move (outgoing);

		if (this->m_renderContext) {
		    this->m_renderContext->pruneTextures ();
		}

		throw;
	    }

	    swapped = true;

	    if (request.path.has_value ()) {
		if (screen.starts_with ("span:")) {
		    for (auto& spanGroup : this->m_context.settings.general.spanGroups) {
			if (!spanGroup.screens.empty () && "span:" + spanGroup.screens.front () == screen) {
			    spanGroup.background = *request.path;
			}
		    }
		} else {
		    this->m_context.settings.general.screenBackgrounds[screen] = *request.path;
		}
	    }
	} catch (const std::exception& e) {
	    sLog.error ("Hotswap failed for screen ", screen, ": ", e.what ());
	} catch (...) {
	    sLog.error ("Hotswap failed for screen ", screen, ": unknown error");
	}
    }

    return swapped;
}

// the build blocks the render loop, a transition or a frame still held for a switch would freeze half done
void WallpaperApplication::runPendingPrepare () {
    if (this->m_pendingPrepares.empty () || (this->m_renderContext && !this->m_renderContext->settled ())) {
	return;
    }

    const auto [target, path] = std::move (this->m_pendingPrepares.front ());
    this->m_pendingPrepares.erase (this->m_pendingPrepares.begin ());
    this->prepareBackgrounds (target, path);
}

void WallpaperApplication::prepareBackgrounds (const HotswapTarget& target, const std::string& path) {
    bool built = false;

    if (this->makeAnyViewportCurrent () && this->preflightWallpaper (path)) {
	// built with what a later path= line starts from: none of the running wallpaper's overrides
	const auto running = this->takeOverrides (target);
	// loading arms --screenshot, which belongs to the wallpaper on screen until this one is shown
	const auto nextScreenshot = this->m_nextFrameScreenshot;
	const bool screenshotTaken = this->m_screenShotTaken;

	for (const auto& [screen, background] : this->m_backgrounds) {
	    if (!this->hotswapReaches (target, screen) || screen.starts_with ("span:")) {
		continue;
	    }

	    // the old wallpaper's textures are freed before the new build
	    if (const auto old = this->m_staged.find (screen); old != this->m_staged.end ()) {
		this->m_staged.erase (old);
		this->m_renderContext->pruneTextures ();
	    }

	    try {
		const auto started = std::chrono::steady_clock::now ();
		auto project = this->loadBackground (path);

		// audio capture starts when the wallpaper is shown, not for one that may never be
		this->setupPropertiesForProject (*project);
		this->setupAudioSensitivityForProject (*project);
		this->setupSoundVolumeForProject (*project);
		auto wallpaper = this->buildScreenWallpaper (screen, *project, path, true);

		wallpaper->setAudioPolicy (true, std::nullopt);

		wallpaper->setStorageScreen (this->storageScreen (screen));
		warmWallpaper (*wallpaper, this->resolveScreenRenderSize (screen));
		// a hidden video or page would otherwise play on and be shown mid way
		wallpaper->setPause (true);
		const auto took = std::chrono::duration_cast<std::chrono::milliseconds> (
		    std::chrono::steady_clock::now () - started
		);
		sLog.out ("Prepared ", path, " for ", screen, " in ", took.count (), " ms");
		this->m_staged.emplace (
		    screen,
		    StagedBackground { path, std::move (project), std::move (wallpaper), this->buildInputs (screen) }
		);
		built = true;
	    } catch (const std::exception& e) {
		sLog.error ("Prepare failed for screen ", screen, ": ", e.what ());
	    }
	}

	this->restoreOverrides (running);
	this->m_nextFrameScreenshot = nextScreenshot;
	this->m_screenShotTaken = screenshotTaken;
    }

    this->reportPrepare (built, path);
}

// a prepared wallpaper was built with no overrides: a request that sets what only a build reads loads fresh
bool WallpaperApplication::canShowStaged (
    const std::string& screen, const StagedBackground& staged, const HotswapRequest& request
) const {
    if (request.audioSensitivityProvided
	|| !matchesCleanList (request.layersProvided, request.disabledObjects, request.enabledObjects)
	|| !matchesCleanList (request.effectsProvided, request.disabledEffects, request.enabledEffects)
	|| staged.inputs != this->buildInputs (screen)) {
	return false;
    }

    if (request.properties.empty ()) {
	return true;
    }

    if (!takesPropertiesLive (*staged.project, staged.wallpaper.get ())) {
	return false;
    }

    return std::ranges::all_of (request.properties | std::views::keys, [&staged] (const std::string& name) {
	const auto property = staged.project->properties.find (name);

	return property == staged.project->properties.end () || property->second->appliesLive ();
    });
}

// a pause asked for now holds at once; the play-in is for a wallpaper shown while the pause was already on
void WallpaperApplication::setUserPause (const bool paused, const bool cutPlayIn) {
    auto& userPause = this->m_context.settings.render.userPause;

    if (paused && !userPause && cutPlayIn && this->m_renderContext) {
	this->m_renderContext->endPlayIn ();
    }

    userPause = paused;
}

void WallpaperApplication::checkPauseFile () {
    const auto& file = this->m_context.settings.general.pauseFile;

    if (!this->m_pauseFileChanged.exchange (false) || !file.has_value ()) {
	return;
    }

    const auto text = WallpaperEngine::Data::Utils::tryReadText (*file);

    if (!text.has_value ()) {
	return;
    }

    const std::string value = WallpaperEngine::Data::Utils::trim (*text);

    if (const auto wanted = parseSwitch (value)) {
	// the read at startup leaves the first wallpaper its play-in
	this->setUserPause (*wanted == Switch::On, this->m_pauseFileRead);
	this->m_pauseFileRead = true;
    } else {
	sLog.error ("Pause file holds neither on nor off: ", value);
    }
}

void WallpaperApplication::checkHotswapRequest () {
    if (!this->m_hotswapRequested.exchange (false)) {
	return;
    }

    const auto controlFile = this->hotswapControlFile ();

    if (!controlFile.has_value ()) {
	return;
    }

    std::ifstream file (*controlFile);

    if (!file.is_open ()) {
	sLog.error ("Hotswap requested but control file could not be read: ", controlFile->string ());
	return;
    }

    const auto request = parseHotswapRequest (file);
    HotswapTarget target;

    if (request.screen.has_value ()) {
	target = this->resolveHotswapScreen (*request.screen);

	if (!target.has_value ()) {
	    sLog.error ("Hotswap: no screen or slot called ", *request.screen);

	    if (request.prepare.has_value ()) {
		this->reportPrepare (false, *request.prepare);
	    }

	    return;
	}
    }

    if (request.empty ()) {
	sLog.error ("Hotswap requested but control file was empty");
	return;
    }

    if (request.prepare.has_value ()) {
	HotswapRequest rest = request;
	rest.prepare.reset ();

	if (!rest.empty ()) {
	    sLog.error ("Hotswap: prepare= is handled alone, the other lines of this request are ignored");
	}

	if (const auto readyFile = this->prepareReadyFile ()) {
	    std::error_code ignored;
	    std::filesystem::remove (*readyFile, ignored);
	}

	std::erase_if (this->m_pendingPrepares, [&target] (const auto& pending) {
	    return !target.has_value () || pending.first == target;
	});
	this->m_pendingPrepares.emplace_back (target, *request.prepare);
	return;
    }

    if (request.path.has_value ()) {
	const auto overtaken = [&] (const HotswapTarget& prepared) {
	    return std::ranges::any_of (this->m_backgrounds | std::views::keys, [&] (const std::string& screen) {
		return this->hotswapReaches (prepared, screen) && this->hotswapReaches (target, screen);
	    });
	};

	std::erase_if (this->m_pendingPrepares, [&] (const auto& pending) {
	    if (!overtaken (pending.first)) {
		return false;
	    }

	    this->reportPrepare (false, pending.second);
	    return true;
	});
    }

    // before anything changes: a wallpaper that can't load leaves the running one with everything it had
    if (request.path.has_value () && !this->preflightWallpaper (*request.path)) {
	sLog.error ("Hotswap failed, invalid wallpaper at ", *request.path);
	return;
    }

    this->applyTransitionHotswap (request);

    std::optional<OverrideSnapshot> previousOverrides;

    if (request.path.has_value ()) {
	previousOverrides = this->takeOverrides (target);
    }

    this->applyPlaybackHotswap (request);
    this->applyLiveHotswapSettings (request, target);

    std::vector<std::string> changedProperties;
    const bool sceneSettingsChanged = this->applySceneHotswapSettings (request, changedProperties);

    if (request.propertiesProvided && !request.path.has_value () && !request.layersProvided && !request.effectsProvided
	&& !request.audioSensitivityProvided && !sceneSettingsChanged
	&& this->applyPropertiesLive (changedProperties)) {
	return;
    }

    if (!request.path.has_value () && !request.layersProvided && !request.effectsProvided && !request.propertiesProvided
	&& !request.audioSensitivityProvided && !sceneSettingsChanged) {
	return;
    }

    // the request's own settings are applied by now, a failure from here on puts the old ones back
    const auto restoreOverrides = [&] {
	if (previousOverrides.has_value ()) {
	    this->restoreOverrides (*previousOverrides);
	}
    };

    if (!this->makeAnyViewportCurrent ()) {
	sLog.error ("Hotswap failed, no active viewport");
	restoreOverrides ();
	return;
    }

    if (request.path.has_value ()) {
	sLog.out ("Hotswapping wallpaper to ", *request.path);
    } else {
	sLog.out ("Hotswapping wallpaper layers");
    }

    const bool swapped = this->swapBackgrounds (request, target);

    if (!swapped) {
	restoreOverrides ();
    }

    this->applyAudioPolicy ();

    if (swapped && request.path.has_value () && !request.screen.has_value ()) {
	this->m_context.settings.general.defaultBackground = *request.path;
    }
}

std::optional<std::string> WallpaperApplication::resolveHotswapScreen (const std::string& name) const {
    if (this->m_backgrounds.contains (name)) {
	return name;
    }

    for (const auto& spanGroup : this->m_context.settings.general.spanGroups) {
	if (std::ranges::find (spanGroup.screens, name) != spanGroup.screens.end ()) {
	    return "span:" + spanGroup.screens.front ();
	}
    }

    return std::nullopt;
}

bool WallpaperApplication::hotswapReaches (const HotswapTarget& target, const std::string& screen) const {
    if (!target.has_value () || *target == screen) {
	return true;
    }

    const auto* spanGroup = this->findSpanGroup (*target);

    return spanGroup != nullptr && std::ranges::find (spanGroup->screens, screen) != spanGroup->screens.end ();
}

template <typename T, typename Update>
void WallpaperApplication::updateScreenSetting (
    const HotswapTarget& target, std::map<std::string, T>& screens, T& window,
    T ApplicationContext::SpanGroup::* spanField, Update update
) {
    if (target.has_value ()) {
	if (auto* spanGroup = this->findSpanGroup (*target); spanGroup != nullptr) {
	    spanGroup->*spanField = update (spanGroup->*spanField);
	} else {
	    auto& value = screens[*target];
	    value = update (value);
	}

	return;
    }

    window = update (window);

    for (auto& value : screens | std::views::values) {
	value = update (value);
    }

    for (auto& spanGroup : this->m_context.settings.general.spanGroups) {
	spanGroup.*spanField = update (spanGroup.*spanField);
    }
}

template <typename Apply>
void WallpaperApplication::forEachTargetWallpaper (const HotswapTarget& target, Apply apply) const {
    if (!this->m_renderContext) {
	return;
    }

    std::set<WallpaperEngine::Render::CWallpaper*> done;

    for (const auto& [screen, wallpaper] : this->m_renderContext->getWallpapers ()) {
	if (this->hotswapReaches (target, screen) && done.insert (wallpaper.get ()).second) {
	    apply (screen, *wallpaper);
	}
    }
}

std::string WallpaperApplication::storageScreen (const std::string& screen) const {
    // WE: nothing in a window, "Monitor<index>" on the desktop; output names survive reordering
    const auto mode = this->m_context.settings.render.mode;
    return mode == ApplicationContext::NORMAL_WINDOW || mode == ApplicationContext::EXPLICIT_WINDOW ? "" : screen;
}

std::string WallpaperApplication::resolveScreenBackgroundPath (const std::string& screen) const {
    if (screen.starts_with ("span:")) {
	const auto* spanGroup = this->findSpanGroup (screen);

	if (spanGroup != nullptr && !spanGroup->background.empty ()) {
	    return spanGroup->background.string ();
	}

	return this->m_context.settings.general.defaultBackground.string ();
    }

    const auto it = this->m_context.settings.general.screenBackgrounds.find (screen);

    if (it != this->m_context.settings.general.screenBackgrounds.end () && !it->second.empty ()) {
	return it->second.string ();
    }

    return this->m_context.settings.general.defaultBackground.string ();
}

float WallpaperApplication::resolveScreenZoom (const std::string& screen) const {
    return valueOr (this->m_context.settings.general.screenZooms, screen, this->m_context.settings.render.window.zoom);
}

glm::vec2 WallpaperApplication::resolveScreenOffset (const std::string& screen) const {
    return valueOr (
	this->m_context.settings.general.screenOffsets, screen, this->m_context.settings.render.window.offset
    );
}

WallpaperEngine::Render::WallpaperState::Alignment
WallpaperApplication::resolveScreenAlignment (const std::string& screen) const {
    return valueOr (
	this->m_context.settings.general.screenAlignments, screen, this->m_context.settings.render.window.alignment
    );
}

std::optional<glm::vec4> WallpaperApplication::resolveScreenCornerColor (const std::string& screen) const {
    return valueOr (
	this->m_context.settings.general.screenCornerColors, screen, this->m_context.settings.render.window.cornerColor
    );
}

WallpaperEngine::Render::WallpaperState::TextureUVsScaling
WallpaperApplication::resolveScreenScaling (const std::string& screen) const {
    return valueOr (
	this->m_context.settings.general.screenScalings, screen, this->m_context.settings.render.window.scalingMode
    );
}

ImageAdjustments
WallpaperApplication::resolveScreenImageAdjustments (const std::string& screen, const Project& project) const {
    const auto fallback = this->m_context.settings.render.window.imageAdjustments.over (project.imageAdjustments);

    for (const auto& spanGroup : this->m_context.settings.general.spanGroups) {
	if (spanGroup.screens.empty ()) {
	    continue;
	}

	if ("span:" + spanGroup.screens.front () == screen
	    || std::find (spanGroup.screens.begin (), spanGroup.screens.end (), screen) != spanGroup.screens.end ()) {
	    return spanGroup.imageAdjustments.over (fallback);
	}
    }

    const auto it = this->m_context.settings.general.screenImageAdjustments.find (screen);

    return it != this->m_context.settings.general.screenImageAdjustments.end () ? it->second.over (fallback) : fallback;
}

glm::ivec2 WallpaperApplication::resolveScreenRenderSize (const std::string& screen) const {
    const auto& viewports = this->m_renderContext->getOutput ().getViewports ();
    const auto* split = this->m_context.findSplitScreen (screen);
    const auto it = viewports.find (split != nullptr ? split->screen : screen);

    if (it != viewports.end ()) {
	return { it->second->viewport.z, it->second->viewport.w };
    }

    return { this->m_renderContext->getOutput ().getFullWidth (),
	     this->m_renderContext->getOutput ().getFullHeight () };
}

void WallpaperApplication::applyVolumeHotswap (int volume) {
    volume = std::clamp (volume, 0, 128);

    this->m_context.settings.audio.volume = volume;
    this->m_context.state.audio.volume = volume;

    if (!this->m_renderContext) {
	return;
    }

    const double scaledVolume = this->m_context.settings.audio.enabled ? volume * 100.0 / 128.0 : 0.0;

    for (const auto& [screen, wallpaper] : this->m_renderContext->getWallpapers ()) {
	if (wallpaper->is<WallpaperEngine::Render::Wallpapers::CVideo> ()) {
	    wallpaper->as<WallpaperEngine::Render::Wallpapers::CVideo> ()->setVolume (scaledVolume);
	}
    }

    this->applyAudioPolicy ();

    sLog.out ("Hotswap: applied volume ", volume, " live");
}

void WallpaperApplication::applyWindowSizeHotswap (const std::string& value) {
    const auto& settings = this->m_context.settings;

    if (settings.render.mode != ApplicationContext::EXPLICIT_WINDOW || this->m_videoDriver == nullptr) {
	sLog.error ("Hotswap: window-size only applies to --window mode");
	return;
    }

    const auto separator = value.find ('x');
    int width = 0;
    int height = 0;

    try {
	if (separator == std::string::npos) {
	    throw std::invalid_argument (value);
	}

	std::size_t used = 0;

	width = std::stoi (value.substr (0, separator), &used);
	const std::string rest = value.substr (separator + 1);
	std::size_t usedHeight = 0;

	height = std::stoi (rest, &usedHeight);

	if (used != separator || usedHeight != rest.size ()) {
	    throw std::invalid_argument (value);
	}
    } catch (const std::exception&) {
	sLog.error ("Hotswap: ignoring invalid window-size value: ", value);
	return;
    }

    if (width < 16 || height < 16 || width > 16384 || height > 16384) {
	sLog.error ("Hotswap: ignoring window-size outside 16..16384: ", value);
	return;
    }

    // the output reads the driver's size again every frame, the scene's buffers follow the output
    auto& geometry = this->m_context.settings.render.window.geometry;

    geometry.z = width;
    geometry.w = height;

    if (!this->makeAnyViewportCurrent ()) {
	sLog.error ("Hotswap: no active viewport to resize");
	return;
    }

    this->m_videoDriver->resizeWindow (geometry);
    sLog.out ("Hotswap: window resized to ", width, "x", height, " live");
}

void WallpaperApplication::applyFpsHotswap (int fps) {
    fps = std::max (1, fps);

    this->m_context.settings.render.maximumFPS = fps;

    sLog.out ("Hotswap: applied fps limit ", fps, " live");
}

void WallpaperApplication::applyBatteryFpsHotswap (const std::string& value) {
    auto& batteryFPS = this->m_context.settings.render.batteryFPS;

    if (value == "off" || value == "none" || value.empty ()) {
	batteryFPS = std::nullopt;
    } else if (value == "pause") {
	batteryFPS = 0;
    } else {
	try {
	    batteryFPS = std::max (0, std::stoi (value));
	} catch (const std::exception&) {
	    sLog.error ("Hotswap: ignoring invalid fps-battery value: ", value);
	    return;
	}
    }

    this->updatePowerMonitor ();

    sLog.out ("Hotswap: applied fps-battery ", batteryFPS.has_value () ? std::to_string (*batteryFPS) : "off", " live");
}

void WallpaperApplication::applyIdlePauseHotswap (const std::string& value) {
    int minutes = 0;

    if (value != "off" && value != "none" && !value.empty ()) {
	try {
	    minutes = std::max (0, std::stoi (value));
	} catch (const std::exception&) {
	    sLog.error ("Hotswap: ignoring invalid idle-pause value: ", value);
	    return;
	}
    }

    this->m_context.settings.render.idlePauseMinutes = minutes;
    this->updatePowerMonitor ();

    sLog.out ("Hotswap: applied idle-pause ", minutes, " live");
}

void WallpaperApplication::applyLockPauseHotswap (bool enable) {
    this->m_context.settings.render.pauseOnLock = enable;
    this->updateSessionMonitor ();

    sLog.out ("Hotswap: applied lock-pause ", enable ? "on" : "off", " live");
}

void WallpaperApplication::applyXrayHotswap (const std::string& value) {
    auto& mode = this->m_context.state.xray.mode;

    // on/off/toggle predate "disabled" and only switch between full and normal
    const auto legacy = parseSwitch (value, true);

    if (legacy == Switch::Toggle) {
	mode = mode == XrayMode::Full ? XrayMode::Normal : XrayMode::Full;
    } else if (legacy == Switch::On || value == "full") {
	mode = XrayMode::Full;
    } else if (legacy == Switch::Off || value == "normal") {
	mode = XrayMode::Normal;
    } else if (value == "disabled") {
	mode = XrayMode::Disabled;
    } else {
	sLog.error ("Hotswap: ignoring invalid xray value: ", value);
	return;
    }

    const char* name = mode == XrayMode::Full ? "full" : mode == XrayMode::Disabled ? "disabled" : "normal";
    sLog.out ("Hotswap: xray ", name, " live");
}

void WallpaperApplication::applyScalingHotswap (const HotswapTarget& target, const std::string& value) {
    const auto mode = WallpaperEngine::Render::WallpaperState::parseScalingMode (value);

    if (!mode.has_value ()) {
	sLog.error ("Hotswap: ignoring invalid scaling value: ", value);
	return;
    }

    this->updateScreenSetting (
	target, this->m_context.settings.general.screenScalings, this->m_context.settings.render.window.scalingMode,
	&ApplicationContext::SpanGroup::scaling, [&] (const auto&) { return *mode; }
    );
    this->forEachTargetWallpaper (target, [&] (const std::string&, WallpaperEngine::Render::CWallpaper& wallpaper) {
	wallpaper.setScalingMode (*mode);
    });

    sLog.out ("Hotswap: applied scaling mode ", value, " live");
}

void WallpaperApplication::applyZoomHotswap (const HotswapTarget& target, const std::string& value) {
    float zoom;

    try {
	zoom = parseFiniteFloat (value);
    } catch (const std::exception&) {
	sLog.error ("Hotswap: ignoring invalid zoom value: ", value);
	return;
    }

    this->updateScreenSetting (
	target, this->m_context.settings.general.screenZooms, this->m_context.settings.render.window.zoom,
	&ApplicationContext::SpanGroup::zoom, [&] (const auto&) { return zoom; }
    );
    this->forEachTargetWallpaper (target, [&] (const std::string&, WallpaperEngine::Render::CWallpaper& wallpaper) {
	wallpaper.setZoom (zoom);
    });

    sLog.out ("Hotswap: applied zoom ", zoom, " live");
}

void WallpaperApplication::applyOffsetHotswap (const HotswapTarget& target, const std::string& value) {
    const auto comma = value.find (',');

    if (comma == std::string::npos) {
	sLog.error ("Hotswap: ignoring malformed offset value (expected X,Y): ", value);
	return;
    }

    glm::vec2 offset;

    try {
	offset.x = parseFiniteFloat (value.substr (0, comma));
	offset.y = parseFiniteFloat (value.substr (comma + 1));
    } catch (const std::exception&) {
	sLog.error ("Hotswap: ignoring invalid offset value: ", value);
	return;
    }

    this->updateScreenSetting (
	target, this->m_context.settings.general.screenOffsets, this->m_context.settings.render.window.offset,
	&ApplicationContext::SpanGroup::offset, [&] (const auto&) { return offset; }
    );
    this->forEachTargetWallpaper (target, [&] (const std::string&, WallpaperEngine::Render::CWallpaper& wallpaper) {
	wallpaper.setOffset (offset.x, offset.y);
    });

    sLog.out ("Hotswap: applied offset ", offset.x, ",", offset.y, " live");
}

void WallpaperApplication::applyAlignmentHotswap (const HotswapTarget& target, const std::string& value) {
    std::array<float, 4> values {};
    std::stringstream stream (value);
    std::string part;
    size_t count = 0;

    try {
	while (count < values.size () && std::getline (stream, part, ',')) {
	    values[count++] = parseFiniteFloat (part);
	}
    } catch (const std::exception&) {
	count = 0;
    }

    if (count != values.size ()) {
	sLog.error ("Hotswap: ignoring malformed alignment value (expected position,x,y,zoom): ", value);
	return;
    }

    using WallpaperEngine::Render::WallpaperState;
    const auto fraction
	= [] (float value, float max) { return WallpaperState::alignmentFraction (std::clamp (value, 0.0f, max)); };
    const WallpaperState::Alignment alignment {
	.position = fraction (values[0], 100.0f),
	.x = fraction (values[1], 100.0f),
	.y = fraction (values[2], 100.0f),
	.zoom = fraction (values[3], 200.0f),
    };

    this->updateScreenSetting (
	target, this->m_context.settings.general.screenAlignments, this->m_context.settings.render.window.alignment,
	&ApplicationContext::SpanGroup::alignment, [&] (const auto&) { return alignment; }
    );
    this->forEachTargetWallpaper (target, [&] (const std::string&, WallpaperEngine::Render::CWallpaper& wallpaper) {
	wallpaper.setAlignment (alignment);
    });

    sLog.out ("Hotswap: applied alignment ", value, " live");
}

void WallpaperApplication::applyParallaxHotswap (bool newState) {
    this->m_context.settings.mouse.disableparallax = newState;

    sLog.out ("Hotswap: parallax ", newState ? "force-disabled" : "enabled", " live");
}

void WallpaperApplication::applyCornerColorHotswap (const HotswapTarget& target, const std::string& value) {
    const auto color = WallpaperEngine::Render::CFBO::parseColor (value);

    if (!color.has_value ()) {
	sLog.error ("Hotswap: ignoring invalid corner color: ", value);
	return;
    }

    this->updateScreenSetting (
	target, this->m_context.settings.general.screenCornerColors, this->m_context.settings.render.window.cornerColor,
	&ApplicationContext::SpanGroup::cornerColor, [&] (const auto&) { return *color; }
    );
    this->forEachTargetWallpaper (target, [&] (const std::string&, WallpaperEngine::Render::CWallpaper& wallpaper) {
	wallpaper.setCornerColor (*color);
    });

    sLog.out ("Hotswap: applied corner color ", value, " live");
}

void WallpaperApplication::applyImageAdjustmentsHotswap (const HotswapTarget& target, const ImageAdjustments& request) {
    this->updateScreenSetting (
	target, this->m_context.settings.general.screenImageAdjustments,
	this->m_context.settings.render.window.imageAdjustments, &ApplicationContext::SpanGroup::imageAdjustments,
	[&] (const ImageAdjustments& adjustments) { return request.over (adjustments); }
    );
    this->forEachTargetWallpaper (
	target, [&] (const std::string& screen, WallpaperEngine::Render::CWallpaper& wallpaper) {
	    wallpaper.setImageAdjustments (
		this->resolveScreenImageAdjustments (screen, wallpaper.getWallpaperData ().project)
	    );
	}
    );

    sLog.out ("Hotswap: applied image filter and color options live");
}

void WallpaperApplication::applySpeedHotswap (const std::string& value) {
    float speed;

    try {
	speed = parseFiniteFloat (value);
    } catch (const std::exception&) {
	sLog.error ("Hotswap: ignoring invalid speed value: ", value);
	return;
    }

    if (speed <= 0.0f) {
	sLog.error ("Hotswap: ignoring non-positive speed value: ", value);
	return;
    }

    if (speed < MIN_PLAYBACK_SPEED) {
	sLog.out ("Hotswap: speed ", value, " is below the minimum, using ", MIN_PLAYBACK_SPEED);
	speed = MIN_PLAYBACK_SPEED;
    }

    this->m_context.settings.render.playbackSpeed = speed;

    // video wallpapers run on mpv's clock and need the speed pushed, everything else reads it every frame
    if (this->m_renderContext) {
	for (const auto& [screen, wallpaper] : this->m_renderContext->getWallpapers ()) {
	    if (wallpaper->is<WallpaperEngine::Render::Wallpapers::CVideo> ()) {
		wallpaper->as<WallpaperEngine::Render::Wallpapers::CVideo> ()->setSpeed (speed);
	    }
	}
    }

    sLog.out ("Hotswap: applied speed ", speed, " live");
}

void WallpaperApplication::applyVideoSegmentsHotswap (
    const HotswapTarget& target, const std::optional<std::string>& start, const std::optional<std::string>& end,
    const std::optional<std::string>& segments
) {
    using WallpaperEngine::Render::Wallpapers::CVideo;
    auto& general = this->m_context.settings.general;
    WallpaperEngine::VideoPlayback::VideoSegments current = target.has_value ()
	? this->resolveScreenVideoSegments (*target)
	: this->m_context.settings.render.videoSegments;
    const auto clears = [] (const std::string& value) { return value.empty () || value == "none"; };

    if (segments.has_value ()) {
	if (clears (*segments)) {
	    current.clear ();
	} else if (const auto parsed = CVideo::parseSegments (*segments)) {
	    current = *parsed;
	} else {
	    sLog.error ("Hotswap: ignoring invalid video-segments value: ", *segments);
	}
    }

    if (start.has_value () || end.has_value ()) {
	WallpaperEngine::VideoPlayback::VideoSegment segment;

	if (!current.empty ()) {
	    segment = { current.front ().start, current.back ().end };
	}

	if (start.has_value ()) {
	    if (clears (*start)) {
		segment.start = 0.0;
	    } else if (const auto seconds = CVideo::parseTime (*start)) {
		segment.start = *seconds;
	    } else {
		sLog.error ("Hotswap: ignoring invalid video-start value: ", *start);
	    }
	}

	if (end.has_value ()) {
	    if (clears (*end)) {
		segment.end.reset ();
	    } else if (const auto seconds = CVideo::parseTime (*end)) {
		segment.end = seconds;
	    } else {
		sLog.error ("Hotswap: ignoring invalid video-end value: ", *end);
	    }
	}

	current = { segment };
    }

    current = CVideo::normalizeSegments (current);

    if (target.has_value ()) {
	general.screenVideoSegments[*target] = current;
    } else {
	this->m_context.settings.render.videoSegments = current;
	general.screenVideoSegments.clear ();
    }

    this->forEachTargetWallpaper (target, [&] (const std::string&, WallpaperEngine::Render::CWallpaper& wallpaper) {
	if (wallpaper.is<CVideo> ()) {
	    wallpaper.as<CVideo> ()->setSegments (current);
	}
    });

    std::string description = current.empty () ? "whole video" : "";

    for (const auto& segment : current) {
	description += (description.empty () ? "" : ", ") + std::to_string (segment.start) + " - "
	    + (segment.end.has_value () ? std::to_string (*segment.end) : "end");
    }

    sLog.out ("Hotswap: applied video parts ", description, " live");
}

WallpaperEngine::VideoPlayback::VideoSegments
WallpaperApplication::resolveScreenVideoSegments (const std::string& screen) const {
    return valueOr (
	this->m_context.settings.general.screenVideoSegments, screen, this->m_context.settings.render.videoSegments
    );
}

void WallpaperApplication::applyVideoSeekHotswap (const HotswapTarget& target, const std::string& value) {
    const auto seconds = WallpaperEngine::Render::Wallpapers::CVideo::parseTime (value);

    if (!seconds.has_value ()) {
	sLog.error ("Hotswap: ignoring invalid video-seek value: ", value);
	return;
    }

    this->forEachTargetWallpaper (target, [&] (const std::string&, WallpaperEngine::Render::CWallpaper& wallpaper) {
	if (wallpaper.is<WallpaperEngine::Render::Wallpapers::CVideo> ()) {
	    wallpaper.as<WallpaperEngine::Render::Wallpapers::CVideo> ()->seek (*seconds);
	}
    });
}

void WallpaperApplication::applyHwdecHotswap (const std::string& value) {
    if (!WallpaperEngine::VideoPlayback::MPV::GLPlayer::isValidHwdec (value)) {
	sLog.error ("Hotswap: ignoring invalid hwdec value: ", value);
	return;
    }

    if (this->m_context.settings.render.hwdec == value) {
	return;
    }

    this->m_context.settings.render.hwdec = value;
    WallpaperEngine::VideoPlayback::MPV::GLPlayer::setHwdecForAll (value);

    sLog.out ("Hotswap: applied hwdec ", value, " live");
}

void WallpaperApplication::applyAudioScreenHotswap (const std::string& value) {
    this->m_context.settings.audio.audioScreen = value.empty () ? std::nullopt : std::optional<std::string> (value);

    this->applyAudioPolicy ();

    sLog.out ("Hotswap: applied audio screen '", value, "' live");
}

WallpaperEngine::Audio::AudioInput WallpaperApplication::audioInput () const {
    return this->m_context.settings.audio.input;
}

void WallpaperApplication::applyAudioInputHotswap (
    const std::optional<std::string>& device, const std::optional<std::string>& volume,
    const std::optional<std::string>& threshold
) {
    auto& audio = this->m_context.settings.audio;
    bool changed = false;

    if (device.has_value ()) {
	const std::string next = device->empty () ? "default" : *device;

	changed = changed || next != audio.input.device;
	audio.input.device = next;
    }

    if (volume.has_value ()) {
	if (const auto parsed = ApplicationContext::parseAudioInputVolume (*volume); parsed.has_value ()) {
	    audio.input.volume = *parsed;
	    changed = true;
	} else {
	    sLog.error ("Hotswap: ignoring invalid audio input volume value: ", *volume);
	}
    }

    if (threshold.has_value ()) {
	if (const auto parsed = ApplicationContext::parseAudioInputThreshold (*threshold); parsed.has_value ()) {
	    audio.input.threshold = *parsed;
	    changed = true;
	} else {
	    sLog.error ("Hotswap: ignoring invalid audio input threshold value: ", *threshold);
	}
    }

    if (!changed) {
	return;
    }

    // without a running capture the recorder keeps these settings for ensureAudioCapture
    this->m_audioRecorder->setInput (this->audioInput ());

    sLog.out ("Hotswap: applied audio input live");
}

void WallpaperApplication::applyAmbientVolumeHotswap (const std::string& value) {
    int volume;

    try {
	volume = std::stoi (value);
    } catch (const std::exception&) {
	sLog.error ("Hotswap: ignoring invalid ambient volume value: ", value);
	return;
    }

    this->m_context.settings.audio.ambientVolume = std::max (0, std::min (volume, 128));

    this->applyAudioPolicy ();

    sLog.out ("Hotswap: applied ambient volume ", volume, " live");
}

void WallpaperApplication::applySoundVolumeHotswap (const std::map<std::string, std::string>& targets) {
    for (const auto& [target, value] : targets) {
	try {
	    this->m_context.settings.general.soundVolume[target] = parseFiniteFloat (value);
	} catch (const std::exception&) {
	    sLog.error ("Hotswap: ignoring invalid sound-volume value: ", value);
	}
    }

    for (const auto& [background, info] : this->m_backgrounds) {
	this->setupSoundVolumeForProject (*info);
    }

    sLog.out ("Hotswap: applied sound volume live");
}

bool WallpaperApplication::applyPropertiesLive (const std::vector<std::string>& names) {
    const auto wallpaperOf = [this] (const std::string& screen) -> WallpaperEngine::Render::CWallpaper* {
	if (!this->m_renderContext) {
	    return nullptr;
	}

	const auto& wallpapers = this->m_renderContext->getWallpapers ();
	const auto it = wallpapers.find (screen);
	return it != wallpapers.end () ? it->second.get () : nullptr;
    };

    for (const auto& name : names) {
	for (const auto& [screen, info] : this->m_backgrounds) {
	    const auto property = info->properties.find (name);

	    if (property == info->properties.end ()) {
		continue;
	    }

	    static const bool force = std::getenv ("LWE_FORCE_LIVE_PROPERTIES") != nullptr;

	    if (!takesPropertiesLive (*info, wallpaperOf (screen)) || (!force && !property->second->appliesLive ())) {
		return false;
	    }
	}
    }

    for (const auto& name : names) {
	const auto& value = this->m_context.settings.general.properties.at (name);

	for (const auto& [background, info] : this->m_backgrounds) {
	    if (const auto property = info->properties.find (name); property != info->properties.end ()) {
		try {
		    property->second->update (value, DynamicValue::UpdateSource::User);
		} catch (const std::exception& e) {
		    sLog.error ("Hotswap: ignoring invalid value for property ", name, ": ", e.what ());
		}
	    }
	}

	sLog.out ("Hotswap: applied property ", name, " live");
    }

    if (this->m_renderContext && !names.empty ()) {
	for (const auto& wallpaper : this->m_renderContext->getWallpapers () | std::views::values) {
	    announceProperties (*wallpaper, names, this->m_context.settings.general.properties);
	}
    }

    return true;
}
