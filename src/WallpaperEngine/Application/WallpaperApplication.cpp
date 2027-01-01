#include "WallpaperApplication.h"
#include "WallpaperEngine/Audio/Drivers/Recorders/PulseAudioPlaybackRecorder.h"
#include "WallpaperEngine/Debugging/Profiling.h"

#include "ControlFileOwner.h"
#include "DayFraction.h"
#include "HotswapRequest.h"
#include "PlaylistSchedule.h"
#include "WallpaperEngine/Render/ImageDecoder.h"
#include "WallpaperEngine/Render/Transition.h"

#include <cstdio>
#include <cstdlib>
#include <sstream>

#include "WallpaperEngine/Application/ApplicationState.h"
#include "WallpaperEngine/Audio/Drivers/Detectors/PulseAudioPlayingDetector.h"
#include "WallpaperEngine/Data/Utils/AtomicFile.h"
#include "WallpaperEngine/Data/Utils/FileIo.h"
#include "WallpaperEngine/Data/Utils/FiniteFloat.h"
#ifdef ENABLE_WAYLAND
#include "WallpaperEngine/Desktop/HostWayland.h"
#endif
#include "WallpaperEngine/FileSystem/Container.h"
#include "WallpaperEngine/Led/LedHub.h"
#include "WallpaperEngine/Logging/Log.h"
#include "WallpaperEngine/Logging/ThreadGuard.h"
#include "WallpaperEngine/Render/DrawStats.h"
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
#include "WallpaperEngine/Data/Utils/LeavesFolder.h"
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
#include <filesystem>
#include <fstream>
#include <numeric>
#include <optional>
#include <ranges>
#include <thread>
#include <unistd.h>
#include <utility>

using WallpaperEngine::Data::Utils::parseFiniteFloat;

#define FULLSCREEN_CHECK_WAIT_TIME 250000
#define INPUT_SUSPEND_AFTER std::chrono::seconds (3)
#define SCHEDULE_RETRY_AFTER std::chrono::seconds (60)
#define MAX_FRAME_STEP 0.25f

double g_Time;
double g_TimeLast;
double g_RealTime;
float g_Daytime;

using namespace WallpaperEngine::Assets;
using namespace WallpaperEngine::Application;
using namespace WallpaperEngine::Data::Model;
using namespace WallpaperEngine::FileSystem;

static void CustomGLDebugCallback (
    GLenum source, GLenum type, GLuint id, GLenum severity, GLsizei length, const GLchar* message, const void* userParam
) {
    if (severity == GL_DEBUG_SEVERITY_NOTIFICATION) {
	return;
    }

    // libmpv rebuffers a GL_STATIC_DRAW buffer every video frame, that hint would drown out everything else
    if (type == GL_DEBUG_TYPE_PERFORMANCE) {
	return;
    }

    sLog.error ("OpenGL error: ", message, ", type: ", type, ", id: ", id, ", severity: ", severity);

    std::vector<WallpaperEngine::Debugging::CallStack::CallInfo> callInfo;

    WallpaperEngine::Debugging::CallStack::GetCalls (callInfo);

    for (std::vector<WallpaperEngine::Debugging::CallStack::CallInfo>::size_type i = 0; i < callInfo.size (); ++i) {
	fprintf (
	    stderr, "[%3lu] %15lu: %s in %s\n", callInfo.size () - i, callInfo[i].offset, callInfo[i].function.c_str (),
	    callInfo[i].module.c_str ()
	);
    }
}

WallpaperApplication::WallpaperApplication (ApplicationContext& context) : m_context (context) {
    Render::Shaders::ShaderCache::get ().setEnabled (!this->m_context.settings.general.noShaderCache);
    Render::setJpegDecoder (
	this->m_context.settings.render.jpegDecoder == "fast" ? Render::JpegDecoder::Fast
							      : Render::JpegDecoder::Original
    );
    this->initializeSubsystems ();

    this->loadBackgrounds ();

    for (const auto& [background, project] : this->m_backgrounds) {
	this->applyOverrides (background, *project);
    }

    this->listObjects ();
    this->listEffects ();
    this->listFonts ();
    this->listAudioObjects ();
    this->setupBrowser ();
    this->initializePlaylists ();
}

void WallpaperApplication::initializeSubsystems () {
    m_mediaSource = std::make_unique<WallpaperEngine::Media::DBusMediaSource> (std::chrono::milliseconds (2000));
}

AssetLocatorUniquePtr
WallpaperApplication::setupAssetLocator (const std::string& bg, const std::filesystem::path& overlay) const {
    auto container = std::make_unique<Container> ();

    const std::filesystem::path path = bg;

    container->registerAdapterFactory (std::make_unique<MediaCoverFactory> (*this->m_mediaSource));
    container->mount ("$mediaThumbnail", "$mediaThumbnail");
    container->mount (path, "/");

    try {
	container->mount (path / "scene.pkg", "/");
    } catch (std::runtime_error&) { }

    try {
	container->mount (path / "gifscene.pkg", "/");
    } catch (std::runtime_error&) { }

    // WE opens "<name of the project file>.pkg": audiophile.json is packed as audiophile.pkg (2928372747)
    try {
	const auto parsed = WallpaperEngine::Data::JSON::JSON::parseAsset (
	    WallpaperEngine::Data::Utils::readText (path / "project.json")
	);

	if (parsed.contains ("file") && parsed.at ("file").is_string ()) {
	    auto named = path / std::filesystem::path (parsed.at ("file").get<std::string> ()).stem ();
	    named += ".pkg";

	    if (named.filename () != "scene.pkg" && named.filename () != "gifscene.pkg"
		&& std::filesystem::exists (named)) {
		container->mount (named, "/");
	    }
	}

    } catch (const std::exception& error) {
	sLog.debug ("No package named after the project file mounted: ", error.what ());
    }

    if (!overlay.empty ()) {
	container->mount (overlay, "/");
    }

    try {
	container->mount (this->m_context.settings.general.assets, "/");
    } catch (std::runtime_error&) {
	sLog.exception ("Cannot find a valid assets folder, resolved to ", this->m_context.settings.general.assets);
    }

    try {
	container->mount (std::filesystem::current_path (), "/");
    } catch (std::runtime_error&) { }

    auto& vfs = container->getVFS ();

    vfs.add (
	"shaders/commands/copy.frag",
	"uniform sampler2D g_Texture0;\n"
	"in vec2 v_TexCoord;\n"
	"void main () {\n"
	"out_FragColor = texture (g_Texture0, v_TexCoord);\n"
	"}"
    );
    vfs.add (
	"shaders/commands/copy.vert",
	"in vec3 a_Position;\n"
	"in vec2 a_TexCoord;\n"
	"out vec2 v_TexCoord;\n"
	"void main () {\n"
	"gl_Position = vec4 (a_Position, 1.0);\n"
	"v_TexCoord = a_TexCoord;\n"
	"}"
    );

    return std::make_unique<AssetLocator> (std::move (container));
}

void WallpaperApplication::loadBackgrounds () {
    if (this->m_context.settings.render.mode == ApplicationContext::NORMAL_WINDOW
	|| this->m_context.settings.render.mode == ApplicationContext::EXPLICIT_WINDOW) {
	auto path = this->m_context.settings.general.defaultBackground;

	if (this->m_context.settings.general.defaultPlaylist.has_value ()
	    && !this->m_context.settings.general.defaultPlaylist->items.empty ()) {
	    const auto& playlist = this->m_context.settings.general.defaultPlaylist.value ();

	    path = playlist.items[playlist.startItem ()];
	}

	auto handed = WallpaperEngine::Data::JSON::JSON::object ();

	for (const auto& [name, value] : this->m_context.settings.general.webHostPreset) {
	    handed[name] = value;
	}

	this->m_backgrounds["default"]
	    = this->loadBackground (path, handed.empty () ? this->playlistItemPreset ("default", path) : &handed);
	return;
    }

    for (const auto& [screen, path] : this->m_context.settings.general.screenBackgrounds) {
	if (screen.starts_with ("span:")) {
	    continue;
	}
	if (path.empty ()) {
	    this->m_backgrounds[screen] = this->loadBackground (this->m_context.settings.general.defaultBackground);
	} else {
	    this->m_backgrounds[screen] = this->loadBackground (path, this->playlistItemPreset (screen, path));
	}
    }

    for (const auto& spanGroup : this->m_context.settings.general.spanGroups) {
	if (spanGroup.screens.empty ()) {
	    continue;
	}

	std::filesystem::path bgPath = spanGroup.background;
	if (bgPath.empty ()) {
	    bgPath = this->m_context.settings.general.defaultBackground;
	}

	const std::string groupKey = "span:" + spanGroup.screens.front ();
	this->m_backgrounds[groupKey] = this->loadBackground (bgPath, this->playlistItemPreset (groupKey, bgPath));
    }
}

WallpaperApplication::ProjectSource WallpaperApplication::openProjectSource (const std::string& path) const {
    auto container = this->setupAssetLocator (path);
    auto json = WallpaperEngine::Data::JSON::JSON::parseAsset (container->readString ("project.json"));

    // some presets carry an empty "file", WE takes anything but a name as none
    const auto file = json.find ("file");
    const bool namesFile = file != json.end () && file->is_string () && !file->get_ref<const std::string&> ().empty ();

    if (namesFile || !json.contains ("dependency")) {
	return { std::move (container), std::move (json), std::nullopt, path };
    }

    const auto dependency = json.at ("dependency");
    const auto dependencyId = dependency.is_string () ? dependency.get<std::string> () : dependency.dump ();

    if (dependencyId.empty () || dependencyId == "." || dependencyId == ".."
	|| dependencyId.find ('/') != std::string::npos) {
	sLog.exception ("Preset ", path, " has an invalid dependency '", dependencyId, "'");
    }

    std::filesystem::path presetDir = path;

    if (!presetDir.has_filename ()) {
	presetDir = presetDir.parent_path ();
    }

    const auto baseDir = presetDir.parent_path () / dependencyId;

    if (!std::filesystem::exists (baseDir / "project.json")) {
	sLog.exception ("Preset ", path, " requires wallpaper ", dependencyId, " which is not installed");
    }

    auto baseContainer = this->setupAssetLocator (baseDir.string (), presetDir);
    auto baseJson = WallpaperEngine::Data::JSON::JSON::parseAsset (baseContainer->readString ("project.json"));

    return { std::move (baseContainer), std::move (baseJson), json.optional ("preset"), baseDir };
}

namespace {
std::optional<float> presetNumber (const WallpaperEngine::Data::JSON::JSON& preset, const char* key) {
    const auto it = preset.find (key);

    if (it == preset.end ()) {
	return std::nullopt;
    }

    if (it->is_number ()) {
	return it->get<float> ();
    }

    if (it->is_string ()) {
	try {
	    return parseFiniteFloat (it->get<std::string> ());
	} catch (const std::exception&) { }
    }

    return std::nullopt;
}

std::optional<bool> presetBool (const WallpaperEngine::Data::JSON::JSON& preset, const char* key) {
    const auto it = preset.find (key);

    if (it == preset.end ()) {
	return std::nullopt;
    }

    if (it->is_boolean ()) {
	return it->get<bool> ();
    }

    if (it->is_number ()) {
	return it->get<float> () != 0.0f;
    }

    if (it->is_string ()) {
	return it->get<std::string> () == "true" || it->get<std::string> () == "1";
    }

    return std::nullopt;
}

/** Wallpaper Engine's own settings a preset can carry */
ImageAdjustments parseImageAdjustments (const WallpaperEngine::Data::JSON::JSON& preset) {
    ImageAdjustments result {
	.colorEnabled = presetBool (preset, "wec_e"),
	.brightness = presetNumber (preset, "wec_brs"),
	.contrast = presetNumber (preset, "wec_con"),
	.saturation = presetNumber (preset, "wec_sa"),
	.hue = presetNumber (preset, "wec_hue"),
	.filter = std::nullopt,
	.filterStrength = presetNumber (preset, "wcc_amt"),
	.flipHorizontal = presetBool (preset, "alignmentfliph"),
    };

    if (const auto it = preset.find ("wcc_v"); it != preset.end () && it->is_string ()) {
	result.filter = it->get<std::string> ();
    }

    return result;
}
}

void WallpaperApplication::applyPreset (
    Project& project, const WallpaperEngine::Data::JSON::JSON& preset, const std::filesystem::path& presetDir,
    const bool confineFiles
) {
    project.imageAdjustments = parseImageAdjustments (preset).over (project.imageAdjustments);

    for (const auto& entry : preset.items ()) {
	const auto property = project.properties.find (entry.key ());

	// wec_* and friends are Wallpaper Engine's own settings (read above), not wallpaper properties
	if (property == project.properties.end () || entry.value ().is_null ()) {
	    continue;
	}

	const auto& value = entry.value ();
	std::string text;

	if (value.is_string ()) {
	    text = value.get<std::string> ();
	} else if (value.is_boolean ()) {
	    text = value.get<bool> () ? "true" : "false";
	} else {
	    text = value.dump ();
	}

	// file and directory properties hold paths relative to the preset folder, pages expect an absolute one
	if (const auto* file = dynamic_cast<const PropertyFile*> (property->second.get ());
	    file != nullptr && !text.empty ()) {
	    std::error_code pathError;
	    const auto folder = std::filesystem::weakly_canonical (presetDir, pathError);
	    const auto candidate = std::filesystem::weakly_canonical (folder / text, pathError);
	    const auto inside = candidate.lexically_relative (folder);

	    // a preset is someone else's content, its files are in its own folder: "/" or "../.." must not open the
	    // user's disk to a web page. WE 2.9 leaves the property empty then, and for a file that is not there
	    if (confineFiles
		&& (pathError || inside.empty () || *inside.begin () == ".."
		    || !std::filesystem::exists (candidate, pathError))) {
		sLog.error ("Preset value for ", entry.key (), " names no file of the preset, left empty: ", text);
		text.clear ();
	    } else if (
		file->isDirectory () ? std::filesystem::is_directory (candidate, pathError)
				     : std::filesystem::is_regular_file (candidate, pathError)
	    ) {
		text = candidate.string ();
	    }
	}

	if (confineFiles && property->second->is<PropertySceneTexture> ()
	    && WallpaperEngine::Data::Utils::leavesFolder (text)) {
	    sLog.error ("Preset value for ", entry.key (), " leaves the preset, left empty: ", text);
	    text.clear ();
	}

	// a preset is someone else's content, only the user assigns what a shortcut opens
	if (property->second->is<PropertyUserShortcut> ()) {
	    continue;
	}

	if (auto* combo = dynamic_cast<PropertyCombo*> (property->second.get ()); combo != nullptr) {
	    combo->allowValue (text);
	}

	try {
	    property->second->update (text, DynamicValue::UpdateSource::User);

	    if (!confineFiles) {
		project.savedPreset[entry.key ()] = text;
	    }
	} catch (const std::exception& e) {
	    sLog.error ("Cannot apply preset value for ", entry.key (), ": ", e.what ());
	}
    }
}

const WallpaperEngine::Data::JSON::JSON*
WallpaperApplication::playlistItemPreset (const std::string& screen, const std::filesystem::path& path) const {
    const ApplicationContext::PlaylistDefinition* playlist = nullptr;
    const auto active = this->m_activePlaylists.find (screen);

    // a day / night playlist may show its other list by now
    if (active != this->m_activePlaylists.end ()) {
	playlist = &active->second.definition;
    } else if (screen == "default") {
	if (this->m_context.settings.general.defaultPlaylist.has_value ()) {
	    playlist = &*this->m_context.settings.general.defaultPlaylist;
	}
    } else if (
	const auto found = this->m_context.settings.general.screenPlaylists.find (screen);
	found != this->m_context.settings.general.screenPlaylists.end ()
    ) {
	playlist = &found->second;
    }

    if (playlist == nullptr) {
	return nullptr;
    }

    std::optional<std::size_t> shown = playlist->startIndex;

    if (active != this->m_activePlaylists.end ()) {
	if (active->second.scheduledItem.has_value ()) {
	    shown = active->second.scheduledItem;
	} else if (active->second.orderIndex < active->second.order.size ()) {
	    shown = active->second.order[active->second.orderIndex];
	}
    }

    // a wallpaper can be listed twice with different presets, so the item on screen wins over the first match
    if (shown.has_value () && *shown < playlist->items.size () && playlist->items[*shown] == path) {
	return playlist->presetValues (*shown);
    }

    const auto item = std::find (playlist->items.begin (), playlist->items.end (), path);

    if (item == playlist->items.end ()) {
	return nullptr;
    }

    return playlist->presetValues (static_cast<std::size_t> (item - playlist->items.begin ()));
}

ProjectUniquePtr
WallpaperApplication::loadBackground (const std::string& bg, const WallpaperEngine::Data::JSON::JSON* userPreset) try {
    LWE_ZONE_TEXT ("load background", bg);
    auto [container, json, preset, directory] = this->openProjectSource (bg);

    this->armScreenshot ();

    const std::string sceneFileName = json.contains ("file") && json.at ("file").is_string ()
	? json.at ("file").get<std::string> ()
	: std::string ();
    auto project = WallpaperEngine::Data::Parsers::ProjectParser::parse (json, std::move (container));
    std::error_code error;
    auto folder = std::filesystem::weakly_canonical (std::filesystem::absolute (directory), error);

    if (error || folder.empty ()) {
	folder = std::filesystem::absolute (directory).lexically_normal ();
    }

    if (!folder.has_filename ()) {
	folder = folder.parent_path ();
    }

    // WE opens scene.pkg when there is one
    project->sceneFile = std::filesystem::exists (folder / "scene.pkg") ? folder / "scene.pkg" : folder / sceneFileName;

    std::filesystem::path presetDir = bg;

    if (!presetDir.has_filename ()) {
	presetDir = presetDir.parent_path ();
    }

    if (preset.has_value ()) {
	applyPreset (*project, *preset, presetDir);
    }

    if (userPreset != nullptr) {
	applyPreset (*project, *userPreset, presetDir, false);
    }

    return project;
} catch (const std::exception& e) {
    throw std::runtime_error ("Cannot load wallpaper '" + bg + "': " + e.what ());
}

// --screenshot is taken that many frames after a wallpaper comes in
void WallpaperApplication::armScreenshot () {
    if (!this->m_context.settings.screenshot.take) {
	return;
    }

    this->m_nextFrameScreenshot = this->m_context.settings.screenshot.delay;

    if (this->m_videoDriver != nullptr) {
	this->m_nextFrameScreenshot += this->m_videoDriver->getFrameCounter ();
    }

    this->m_screenShotTaken = false;
}

std::vector<std::size_t>
WallpaperApplication::buildPlaylistOrder (const ApplicationContext::PlaylistDefinition& definition) {
    std::vector<std::size_t> order (definition.items.size ());
    std::iota (order.begin (), order.end (), 0);

    if (definition.settings.order == "random") {
	std::shuffle (
	    order.begin () + (definition.settings.hasIntro () && order.size () > 1 ? 1 : 0), order.end (),
	    this->m_playlistRng
	);
    }

    return order;
}

void WallpaperApplication::initializePlaylists () {
    const bool hasDefaultPlaylist = this->m_context.settings.general.defaultPlaylist.has_value ();
    const bool hasScreenPlaylists = !this->m_context.settings.general.screenPlaylists.empty ();

    if (!hasDefaultPlaylist && !hasScreenPlaylists) {
	return;
    }

    const auto now = std::chrono::steady_clock::now ();

    auto registerPlaylist = [this, now] (
				const std::string& key, const ApplicationContext::PlaylistDefinition& playlist,
				std::optional<std::filesystem::path> currentPath
			    ) {
	if (playlist.items.empty ()) {
	    return;
	}

	ActivePlaylist state;

	// the item started with, not the first one with the same path: a wallpaper can be listed twice
	std::optional<std::size_t> shownStart;

	if (currentPath.has_value () && playlist.startIndex.has_value ()
	    && *playlist.startIndex < playlist.items.size ()
	    && playlist.items[*playlist.startIndex] == currentPath.value ()) {
	    shownStart = playlist.startIndex;
	}

	playlist.commitStart ();
	state.definition = playlist;
	state.order = this->buildPlaylistOrder (playlist);
	state.introPlaying = playlist.settings.hasIntro () && playlist.items.size () > 1;

	if (playlist.settings.isScheduled () && playlist.items.size () > 1) {
	    state.scheduleEnds = playlist.scheduleEnds ();
	    // the item that is on screen, not the clock now: loading can take long enough to cross a boundary
	    const auto shown = currentPath.has_value ()
		? std::find (playlist.items.begin (), playlist.items.end (), currentPath.value ())
		: playlist.items.end ();

	    state.scheduledItem = shownStart.has_value () ? shownStart
		: shown != playlist.items.end ()
		? std::optional<std::size_t> { static_cast<std::size_t> (shown - playlist.items.begin ()) }
		: std::optional<std::size_t> { playlist.startItem () };
	    sLog.out (
		"Playlist ", playlist.name, ": ", playlist.settings.mode, " starts with item ", *state.scheduledItem
	    );
	}

	if (state.order.empty ()) {
	    return;
	}

	if (currentPath.has_value ()) {
	    state.orderIndex = 0;

	    for (std::size_t i = 0; i < state.order.size (); i++) {
		if (shownStart.has_value () ? state.order[i] == *shownStart
					    : playlist.items[state.order[i]] == currentPath.value ()) {
		    state.orderIndex = i;
		    break;
		}
	    }
	}

	const uint32_t delayMinutes = std::max<uint32_t> (1, state.definition.settings.delayMinutes);
	state.nextSwitch = now + std::chrono::minutes (delayMinutes);
	state.lastUpdate = now;

	this->m_activePlaylists.insert_or_assign (key, std::move (state));
    };

    if (hasDefaultPlaylist
	&& (this->m_context.settings.render.mode == ApplicationContext::NORMAL_WINDOW
	    || this->m_context.settings.render.mode == ApplicationContext::EXPLICIT_WINDOW)) {
	const auto& playlist = this->m_context.settings.general.defaultPlaylist.value ();
	const auto currentPath = playlist.items.empty ()
	    ? std::optional<std::filesystem::path> { this->m_context.settings.general.defaultBackground }
	    : std::optional<std::filesystem::path> { playlist.items[playlist.startItem ()] };
	registerPlaylist ("default", playlist, currentPath);
    }

    for (const auto& [screen, playlist] : this->m_context.settings.general.screenPlaylists) {
	const auto current = this->m_context.settings.general.screenBackgrounds.find (screen);
	const auto currentPath = current != this->m_context.settings.general.screenBackgrounds.end ()
	    ? std::optional<std::filesystem::path> { current->second }
	    : std::nullopt;
	registerPlaylist (screen, playlist, currentPath);
    }
}

bool WallpaperApplication::hasViewport () const {
    return this->m_renderContext && !this->m_renderContext->getOutput ().getViewports ().empty ();
}

bool WallpaperApplication::hasViewport (const std::string& screen) const {
    if (!this->m_renderContext) {
	return false;
    }

    const auto& viewports = this->m_renderContext->getOutput ().getViewports ();

    if (const auto* spanGroup = this->findSpanGroup (screen)) {
	return std::ranges::any_of (spanGroup->screens, [&viewports] (const std::string& name) {
	    return viewports.contains (name);
	});
    }

    const auto* split = this->m_context.findSplitScreen (screen);

    return viewports.contains (split != nullptr ? split->screen : screen);
}

bool WallpaperApplication::makeAnyViewportCurrent () const {
    if (!this->hasViewport ()) {
	return false;
    }

    this->m_renderContext->getOutput ().getViewports ().begin ()->second->makeCurrent ();
    return true;
}

// a span group's wallpaper is kept under each of its outputs, not under the group's own key
WallpaperEngine::Render::CWallpaper* WallpaperApplication::shownWallpaper (const std::string& screen) const {
    if (!this->m_renderContext) {
	return nullptr;
    }

    const auto& wallpapers = this->m_renderContext->getWallpapers ();
    const auto* spanGroup = this->findSpanGroup (screen);

    for (const auto& name : spanGroup != nullptr ? spanGroup->screens : std::vector<std::string> { screen }) {
	if (const auto it = wallpapers.find (name); it != wallpapers.end ()) {
	    return it->second.get ();
	}
    }

    return nullptr;
}

bool WallpaperApplication::preflightWallpaper (const std::string& path) {
    try {
	const auto source = this->openProjectSource (path);
	const auto& json = source.json;
	const auto file = json.find ("file");

	// WE's own techno and audiophile name no type, the file tells it
	if (file == json.end () || !file->is_string ()
	    || (!json.contains ("type")
		&& !WallpaperEngine::Data::Parsers::ProjectParser::typeOfFile (file->get<std::string> ())
			.has_value ())) {
	    sLog.error ("Preflight failed for ", path, ": missing required fields");
	    return false;
	}
	return true;
    } catch (const std::exception& e) {
	sLog.error ("Preflight failed for ", path, ": ", e.what ());
	return false;
    }
}

bool WallpaperApplication::selectNextCandidate (ActivePlaylist& playlist, std::size_t& outOrderIndex) {
    if (playlist.order.empty ()) {
	return false;
    }

    std::size_t attempts = 0;
    std::size_t candidateOrderIndex = outOrderIndex;

    while (attempts < playlist.order.size ()) {
	const auto candidateIndex = playlist.order[candidateOrderIndex];

	const bool skippedIntro = candidateIndex == 0 && playlist.definition.settings.hasIntro ()
	    && playlist.order.size () > 1 && !playlist.introPlaying;

	if (!skippedIntro && !playlist.failedIndices.contains (candidateIndex)) {
	    outOrderIndex = candidateOrderIndex;
	    return true;
	}

	attempts++;
	candidateOrderIndex = (candidateOrderIndex + 1) % playlist.order.size ();
    }

    return false;
}

bool WallpaperApplication::advancePlaylist (
    const std::string& screen, ActivePlaylist& playlist, const std::chrono::steady_clock::time_point& now
) {
    if (playlist.order.empty ()) {
	return false;
    }

    playlist.orderIndex = (playlist.orderIndex + 1) % playlist.order.size ();
    playlist.introPlaying = false;

    const bool intro = playlist.definition.settings.hasIntro () && playlist.order.size () > 1;

    if (playlist.orderIndex == 0) {
	playlist.failedIndices.clear ();

	if (playlist.definition.settings.order == "random") {
	    std::shuffle (playlist.order.begin () + (intro ? 1 : 0), playlist.order.end (), this->m_playlistRng);
	}

	if (intro) {
	    playlist.orderIndex = 1;
	}
    }

    std::size_t candidateOrderIndex = playlist.orderIndex;

    if (!WallpaperEngine::Application::WallpaperApplication::selectNextCandidate (playlist, candidateOrderIndex)) {
	sLog.error ("All playlist items failed for ", screen, ", keeping current wallpaper");
	const uint32_t delayMinutes = std::max<uint32_t> (1, playlist.definition.settings.delayMinutes);
	playlist.nextSwitch = now + std::chrono::minutes (delayMinutes);
	playlist.failedIndices.clear ();
	return false;
    }

    const auto candidateIndex = playlist.order[candidateOrderIndex];
    const auto& candidatePath = playlist.definition.items[candidateIndex];

    if (!this->preflightWallpaper (candidatePath.string ())) {
	playlist.failedIndices.insert (candidateIndex);

	if (!WallpaperEngine::Application::WallpaperApplication::selectNextCandidate (playlist, candidateOrderIndex)) {
	    sLog.error ("All playlist items failed for ", screen, ", keeping current wallpaper");
	    const uint32_t delayMinutes = std::max<uint32_t> (1, playlist.definition.settings.delayMinutes);
	    playlist.nextSwitch = now + std::chrono::minutes (delayMinutes);
	    playlist.failedIndices.clear ();
	    return false;
	}
    }

    playlist.orderIndex = candidateOrderIndex;
    const bool loaded = this->loadPlaylistItem (screen, playlist, playlist.order[playlist.orderIndex]);

    const uint32_t delayMinutes = std::max<uint32_t> (1, playlist.definition.settings.delayMinutes);
    playlist.nextSwitch = now + std::chrono::minutes (delayMinutes);

    return loaded;
}

bool WallpaperApplication::loadPlaylistItem (
    const std::string& screen, ActivePlaylist& playlist, const std::size_t itemIndex
) {
    const auto& nextPath = playlist.definition.items[itemIndex];
    const Overrides running = this->m_overrides;

    bool loaded = false;

    try {
	if (!this->makeAnyViewportCurrent ()) {
	    sLog.error ("Cannot switch playlist on ", screen, ": no active viewport");
	    throw std::runtime_error ("No viewport available");
	}

	// a prepared wallpaper waits for a path= line, a playlist moving on means it will not come; one still waiting
	// to be built for this screen alone would only be held hidden
	this->m_staged.erase (screen);
	std::erase_if (this->m_pendingPrepares, [this, &screen] (const auto& pending) {
	    if (pending.first != screen) {
		return false;
	    }

	    this->reportPrepare (false, pending.second);
	    return true;
	});

	const auto* userPreset = playlist.definition.presetValues (itemIndex);
	auto project = this->loadBackground (nextPath.string (), userPreset);

	// what the control file changed was meant for the item that goes
	this->m_overrides[screen] = this->m_context.launchOverrides (screen);
	this->applyOverrides (screen, *project);
	this->ensureAudioCapture (*project);

	// the outgoing project must outlive setWallpaper(), the old wallpaper keeps a reference into it
	auto outgoing = std::move (this->m_backgrounds[screen]);
	this->m_backgrounds[screen] = std::move (project);

	try {
	    if (this->m_renderContext) {
		this->installWallpaper (screen, *this->m_backgrounds[screen], nextPath, true, true);

		const auto& render = this->m_context.settings.render;

		if (const auto& choice = playlist.definition.settings.transition;
		    choice.has_value () && !render.transitionChosen) {
		    const int effect
			= Render::WeTransition::pick (*choice, static_cast<int> (this->m_playlistRng () % 32768u));
		    const std::string transition = effect >= 0 ? Render::WeTransition::label (effect) : "none";
		    const int milliseconds
			= render.transitionMsChosen ? render.transitionMs : playlist.definition.settings.transitionMs;

		    sLog.out ("Playlist transition for ", screen, ": ", transition, " (", milliseconds, " ms)");

		    // a span group holds its frames under each member output, not under its own key
		    if (const auto* spanGroup = this->findSpanGroup (screen)) {
			for (const auto& member : spanGroup->screens) {
			    this->m_renderContext->overrideTransition (member, transition, milliseconds);
			}
		    } else {
			this->m_renderContext->overrideTransition (screen, transition, milliseconds);
		    }
		}

		this->applyAudioPolicy ();
	    }
	} catch (...) {
	    project = std::move (this->m_backgrounds[screen]);
	    this->m_backgrounds[screen] = std::move (outgoing);

	    if (this->m_renderContext) {
		this->m_renderContext->pruneTextures ();
	    }

	    throw;
	}

	this->m_context.settings.general.screenBackgrounds[screen] = nextPath;

	if (auto* spanGroup = this->findSpanGroup (screen)) {
	    spanGroup->background = nextPath;
	}

	loaded = true;
    } catch (const std::exception& e) {
	sLog.error ("Failed to advance playlist on ", screen, ": ", e.what ());
    } catch (...) {
	sLog.error ("Failed to advance playlist on ", screen, ": unknown error");
    }

    if (!loaded) {
	this->restoreOverrides (screen, running);
	playlist.failedIndices.insert (itemIndex);

	sLog.error ("Failed to load wallpaper for ", screen, ", skipping it until the playlist comes round again");
    }

    return loaded;
}

void WallpaperApplication::updateScheduledPlaylist (
    const std::string& screen, ActivePlaylist& playlist, const std::chrono::steady_clock::time_point& now
) {
    if (now < playlist.nextScheduleCheck) {
	return;
    }

    playlist.nextScheduleCheck = now + std::chrono::seconds (5);

    const auto target = std::min (
	scheduledIndexNow (playlist.scheduleEnds, playlist.definition.settings.isDayOfWeek ()),
	playlist.definition.items.size () - 1
    );

    if (playlist.scheduleFailed.has_value () && playlist.scheduleFailed != target) {
	playlist.scheduleFailed.reset ();
    }

    if (playlist.scheduledItem == target) {
	return;
    }

    if (playlist.scheduleFailed == target) {
	if (now < playlist.scheduleRetry) {
	    return;
	}

	playlist.scheduleFailed.reset ();
    }

    sLog.out (
	"Playlist ", playlist.definition.name, ": ", playlist.definition.settings.mode, " switches to item ", target
    );

    if (this->loadPlaylistItem (screen, playlist, target)) {
	playlist.scheduledItem = target;
	playlist.scheduleFailed.reset ();
	playlist.failedIndices.clear ();
    } else {
	playlist.scheduleFailed = target;
	playlist.scheduleRetry = now + SCHEDULE_RETRY_AFTER;
    }
}

// WE 2.9 looks again whenever the local minute changes and starts the other list at its first item
void WallpaperApplication::updateDayNightPlaylist (
    const std::string& screen, ActivePlaylist& playlist, const std::chrono::steady_clock::time_point& now
) {
    const auto& settings = playlist.definition.settings;
    const long minute = localMinuteStamp ();
    bool dark = false;

    if (minute == playlist.dayNightMinute && !playlist.darkTheme.valid ()) {
	return;
    }

    // the bus and the portal can take seconds to answer, that is waited for off the render thread
    if (settings.dayNight->source == DayNightSettings::Source::Theme) {
	if (!playlist.darkTheme.valid ()) {
	    playlist.dayNightMinute = minute;
	    playlist.darkTheme = askPrefersDark ();
	    return;
	}

	if (playlist.darkTheme.wait_for (std::chrono::seconds (0)) != std::future_status::ready) {
	    return;
	}

	const auto answer = std::exchange (playlist.darkTheme, {}).get ();

	if (!answer.has_value ()) {
	    return;
	}

	dark = *answer;
    }

    playlist.dayNightMinute = minute;

    const bool night = isNightNow (*settings.dayNight, settings.place, dark);

    if (playlist.definition.showingNight == night) {
	return;
    }

    auto definition = playlist.definition;

    if (!definition.selectDayNight (night)) {
	return;
    }

    sLog.out ("Playlist ", definition.name, ": switches to its ", night ? "night" : "day", " list");

    playlist.definition = std::move (definition);
    playlist.order = this->buildPlaylistOrder (playlist.definition);
    playlist.orderIndex = 0;
    playlist.failedIndices.clear ();
    playlist.introPlaying = false;
    playlist.nextSwitch
	= now + std::chrono::minutes (std::max<uint32_t> (1, playlist.definition.settings.delayMinutes));

    while (playlist.orderIndex < playlist.order.size ()
	   && !this->loadPlaylistItem (screen, playlist, playlist.order[playlist.orderIndex])) {
	playlist.orderIndex++;
    }

    if (playlist.orderIndex >= playlist.order.size ()) {
	sLog.error ("All playlist items failed for ", screen, ", keeping current wallpaper");
	playlist.orderIndex = 0;
	playlist.failedIndices.clear ();
    }
}

void WallpaperApplication::updatePlaylists () {
    // without a monitor every item would fail, the switches that are due come once there is one again
    if (this->m_activePlaylists.empty () || !this->hasViewport ()) {
	return;
    }

    const auto now = std::chrono::steady_clock::now ();

    for (auto& [screen, playlist] : this->m_activePlaylists) {
	playlist.lastUpdate = now;

	// the same for one whose own monitor is gone: nobody would see what it loads, only the others would stall
	if (!this->hasViewport (screen)) {
	    continue;
	}

	if (playlist.definition.settings.dayNight.has_value ()) {
	    this->updateDayNightPlaylist (screen, playlist, now);
	}

	if (playlist.definition.settings.isScheduled ()) {
	    if (!playlist.scheduleEnds.empty ()) {
		this->updateScheduledPlaylist (screen, playlist, now);
	    }

	    continue;
	}

	if (playlist.definition.settings.mode != "timer") {
	    continue;
	}

	// WE only writes a playlist of more than one item into its config (the UI's `1 < items.length`), a single
	// wallpaper is a plain selection that loops, so one item keeps looping here too
	if (playlist.definition.items.size () <= 1) {
	    continue;
	}

	// videosequence: a video of a timer playlist plays once and the playlist moves
	// on when it ends, the timer never takes it away. The playintro item is treated the same while it is the first
	// one shown
	if (playlist.definition.settings.videoSequence || playlist.introPlaying) {
	    auto* current = this->shownWallpaper (screen);

	    if (auto* video = current != nullptr && current->is<WallpaperEngine::Render::Wallpapers::CVideo> ()
		    ? current->as<WallpaperEngine::Render::Wallpapers::CVideo> ()
		    : nullptr;
		// one that cannot be played has no end, the timer takes it away
		video != nullptr && !video->hasFailed ()) {
		video->setLoop (false);

		if (video->hasEnded () && now >= playlist.retryAfter) {
		    // an ended video asks again with every frame, that has to stop once nothing can be loaded (the disk
		    // with the wallpapers is gone)
		    if (this->advancePlaylist (screen, playlist, now)) {
			playlist.failedInARow = 0;
		    } else if (++playlist.failedInARow >= playlist.order.size ()) {
			playlist.failedInARow = 0;
			playlist.retryAfter = now + SCHEDULE_RETRY_AFTER;
		    }
		}

		continue;
	    }
	}

	if (now < playlist.nextSwitch) {
	    continue;
	}

	this->advancePlaylist (screen, playlist, now);
    }
}

void WallpaperApplication::updateSessionMonitor () {
    if (!this->m_context.settings.render.pauseOnLock) {
	this->m_sessionMonitor.reset ();
    } else if (!this->m_sessionMonitor) {
	this->m_sessionMonitor = std::make_unique<WallpaperEngine::Desktop::SessionMonitor> ();
    }
}

void WallpaperApplication::updatePowerMonitor () {
    const auto& render = this->m_context.settings.render;

    if (!render.batteryFPS.has_value () && render.idlePauseMinutes <= 0) {
	this->m_powerMonitor.reset ();
	return;
    }

    if (!this->m_powerMonitor) {
	this->m_powerMonitor = std::make_unique<WallpaperEngine::Desktop::PowerMonitor> ();
	sLog.out ("Power: ", this->m_powerMonitor->onBattery () ? "running on battery" : "on external power");
    }

    this->m_powerMonitor->setIdleTimeout (render.idlePauseMinutes);
}

int WallpaperApplication::frameRateLimit () const {
    const auto& render = this->m_context.settings.render;

    if (render.batteryFPS.value_or (0) > 0 && this->m_powerMonitor && this->m_powerMonitor->onBattery ()) {
	return std::min (*render.batteryFPS, render.maximumFPS);
    }

    return render.maximumFPS;
}

uint32_t WallpaperApplication::pauseReasons () const {
    const auto& render = this->m_context.settings.render;
    uint32_t reasons = 0;

    if (this->m_fullScreenDetector->anythingFullscreen ()) {
	reasons |= PauseWindows;
    }

    if (this->m_powerMonitor) {
	if (render.batteryFPS == 0 && this->m_powerMonitor->onBattery ()) {
	    reasons |= PauseBattery;
	}

	if (render.idlePauseMinutes > 0 && this->m_powerMonitor->idle ()) {
	    reasons |= PauseIdle;
	}
    }

    // a screenshot run has to reach its frame whatever the session does meanwhile
    if (render.pauseOnLock && this->m_sessionMonitor && !this->m_context.settings.screenshot.take) {
	if (this->m_sessionMonitor->locked ()) {
	    reasons |= PauseLocked;
	}

	if (this->m_sessionMonitor->displayOff ()) {
	    reasons |= PauseDisplayOff;
	}
    }

    if (render.userPause && !(this->m_renderContext && this->m_renderContext->playingIn ())) {
	reasons |= PauseUser;
    }

    return reasons;
}

void WallpaperApplication::logPauseReasons (uint32_t reasons) {
    const std::string cause = (reasons & PauseWindows) != 0 && this->m_fullScreenDetector != nullptr
	? this->m_fullScreenDetector->pauseCause ()
	: std::string ();

    if (reasons == this->m_pauseReasons && cause == this->m_pauseCauseLogged) {
	return;
    }

    const bool reasonsChanged = reasons != this->m_pauseReasons;

    this->m_pauseReasons = reasons;
    this->m_pauseCauseLogged = cause;

    if (reasons == 0) {
	sLog.out ("Resumed");
	return;
    }

    std::string names;

    for (const auto& [bit, name] : { std::pair { PauseWindows, "windows" }, std::pair { PauseBattery, "battery" },
				     std::pair { PauseIdle, "idle" }, std::pair { PauseLocked, "lock" },
				     std::pair { PauseDisplayOff, "display off" }, std::pair { PauseUser, "user" } }) {
	if (reasons & bit) {
	    names += names.empty () ? name : std::string (", ") + name;
	}
    }

    if (reasonsChanged) {
	sLog.out ("Paused: ", names);
    }

    if (!cause.empty ()) {
	sLog.out ("Paused by window: ", cause);
    }
}

void WallpaperApplication::applyAudioPolicy () {
    if (!this->m_renderContext) {
	return;
    }

    std::map<WallpaperEngine::Render::CWallpaper*, bool> wantMuted;

    for (const auto& [screen, wallpaper] : this->m_renderContext->getWallpapers ()) {
	const bool muted = this->screenMuted (screen);
	auto [it, inserted] = wantMuted.try_emplace (wallpaper.get (), muted);

	if (!inserted) {
	    it->second = it->second && muted;
	}
    }

    for (const auto& [wallpaper, muted] : wantMuted) {
	wallpaper->setAudioPolicy (muted, this->ambientVolume ());
    }
}

bool WallpaperApplication::screenMuted (const std::string& screen) const {
    const auto& audioScreen = this->m_context.settings.audio.audioScreen;

    // a span group is heard when one of its monitors is
    if (const auto* spanGroup = this->findSpanGroup (screen)) {
	return std::ranges::all_of (spanGroup->screens, [this] (const std::string& name) {
	    return this->screenMuted (name);
	});
    }

    if (const auto* split = this->m_context.findSplitScreen (screen); split != nullptr) {
	const bool named
	    = audioScreen.has_value () && std::ranges::find (split->slots, *audioScreen) != split->slots.end ();
	const std::string& audible = named ? *audioScreen : split->slots.front ();

	return screen != audible || (audioScreen.has_value () && !named && *audioScreen != split->screen);
    }

    return audioScreen.has_value () && screen != *audioScreen;
}

std::optional<int> WallpaperApplication::ambientVolume () const {
    return this->m_mutedVolume.has_value () ? std::optional<int> (0) : this->m_context.settings.audio.ambientVolume;
}

void WallpaperApplication::setupPropertiesForProject (const Project& project) const {
    const auto& properties = project.overrides.properties;

    for (const auto& [key, cur] : project.properties) {
	if (const auto override = properties.find (key); override != properties.end ()) {
	    sLog.out ("Applying override value for ", key);

	    try {
		cur->update (override->second, DynamicValue::UpdateSource::User);
	    } catch (const std::exception& e) {
		sLog.error ("Ignoring invalid value for property ", key, " (", override->second, "): ", e.what ());
	    }
	}

	if (this->m_context.settings.general.onlyListProperties) {
	    sLog.out (cur->dump ());
	}
    }
}

void WallpaperApplication::applyOverrides (const std::string& background, Project& project) {
    project.overrides = this->overridesOf (background);

    this->setupPropertiesForProject (project);
    setupAudioSensitivityForProject (project);
    setupSoundVolumeForProject (project);
}

void WallpaperApplication::listObjectsForProject (const std::string& background, const Project& project) {
    if (!project.wallpaper->is<Scene> ()) {
	return;
    }

    const auto scene = project.wallpaper->as<Scene> ();

    sLog.out ("Objects for ", background, ":");

    for (const auto& object : scene->objects) {
	std::string type = "unknown";

	if (object->is<Image> ()) {
	    type = "image";
	} else if (object->is<Particle> ()) {
	    type = "particle";
	} else if (object->is<Text> ()) {
	    type = "text";
	} else if (object->is<Sound> ()) {
	    type = "sound";
	}

	sLog.out ("  ", object->id, " - ", object->name, " (", type, ")");
    }
}

void WallpaperApplication::listObjects () const {
    if (!this->m_context.settings.general.onlyListObjects) {
	return;
    }

    for (const auto& [background, info] : this->m_backgrounds) {
	WallpaperEngine::Application::WallpaperApplication::listObjectsForProject (background, *info);
    }
}

void WallpaperApplication::listEffectsForProject (const std::string& background, const Project& project) {
    if (!project.wallpaper->is<Scene> ()) {
	return;
    }

    const auto scene = project.wallpaper->as<Scene> ();

    sLog.out ("Effects for ", background, ":");

    for (const auto& object : scene->objects) {
	if (!object->is<Image> ()) {
	    continue;
	}

	const auto* image = object->as<Image> ();

	for (const auto& effect : image->effects) {
	    sLog.out (
		"  ", effect->id, " - ", effect->name, " (object=", object->id, " objectName=\"", object->name,
		"\" group=\"", effect->effect->group, "\")"
	    );
	}
    }
}

void WallpaperApplication::listEffects () const {
    if (!this->m_context.settings.general.onlyListEffects) {
	return;
    }

    for (const auto& [background, info] : this->m_backgrounds) {
	WallpaperEngine::Application::WallpaperApplication::listEffectsForProject (background, *info);
    }
}

void WallpaperApplication::listFontsForProject (const std::string& background, const Project& project) {
    if (!project.wallpaper->is<Scene> ()) {
	return;
    }

    struct Need {
	Render::Fonts::FontReport report;
	std::string kind;
	std::vector<std::string> objects;
    };

    std::vector<Need> needs;
    const auto add
	= [&needs] (const std::string& kind, const Render::Fonts::FontReport& report, const std::string& object) {
	      for (auto& need : needs) {
		  if (need.kind == kind && need.report.family == report.family) {
		      if (std::ranges::find (need.objects, object) == need.objects.end ()) {
			  need.objects.push_back (object);
		      }

		      return;
		  }
	      }

	      needs.push_back ({ report, kind, { object } });
	  };

    for (const auto& object : project.wallpaper->as<Scene> ()->objects) {
	if (!object->is<Text> ()) {
	    continue;
	}

	const auto* text = object->as<Text> ();
	const auto systemFont = Render::Fonts::systemFontReport (text->font);

	if (!systemFont.family.empty ()) {
	    add ("font", systemFont, object->name);
	}

	if (text->text != nullptr && text->text->value != nullptr
	    && Render::Fonts::containsEmoji (text->text->value->getString ())) {
	    add ("emoji", Render::Fonts::emojiReport (), object->name);
	}
    }

    sLog.out ("Fonts for ", background, ":");

    for (const auto& need : needs) {
	const char* status = need.report.status == Render::Fonts::FontStatus::Exact ? "installed"
	    : need.report.status == Render::Fonts::FontStatus::Compatible           ? "compatible"
										    : "missing";
	std::string objects;

	for (const auto& name : need.objects) {
	    objects += (objects.empty () ? "" : ", ") + name;
	}

	sLog.out (
	    "  ", need.kind, " family=\"", need.report.family, "\" status=", status, " using=\"", need.report.using_,
	    "\" objects=\"", objects, "\""
	);
    }
}

void WallpaperApplication::listFonts () const {
    if (!this->m_context.settings.general.onlyListFonts) {
	return;
    }

    for (const auto& [background, info] : this->m_backgrounds) {
	WallpaperEngine::Application::WallpaperApplication::listFontsForProject (background, *info);
    }
}

namespace {
struct AudioReactiveProperty {
    std::string name;
    DynamicValue* value;
};

void considerAudioReactive (
    std::vector<AudioReactiveProperty>& result, const std::string& name, const UserSettingUniquePtr& setting
) {
    if (!setting || !setting->value) {
	return;
    }

    const auto& source = setting->value->getScriptSource ();

    if (source.has_value () && source->find ("registerAudioBuffers") != std::string::npos) {
	result.push_back ({ name, setting->value.get () });
    }
}

std::vector<AudioReactiveProperty> collectAudioReactiveProperties (const Object& object) {
    std::vector<AudioReactiveProperty> result;

    considerAudioReactive (result, "origin", object.origin);
    considerAudioReactive (result, "visible", object.visible);

    if (object.is<Image> ()) {
	const auto* image = object.as<Image> ();
	considerAudioReactive (result, "scale", image->scale);
	considerAudioReactive (result, "angles", image->angles);
	considerAudioReactive (result, "alpha", image->alpha);
	considerAudioReactive (result, "color", image->color);
	considerAudioReactive (result, "parallaxDepth", image->parallaxDepth);
    } else if (object.is<Text> ()) {
	const auto* text = object.as<Text> ();
	considerAudioReactive (result, "scale", text->scale);
	considerAudioReactive (result, "color", text->color);
	considerAudioReactive (result, "alpha", text->alpha);
	considerAudioReactive (result, "pointSize", text->pointSize);
	considerAudioReactive (result, "text", text->text);
	considerAudioReactive (result, "parallaxDepth", text->parallaxDepth);
    } else if (object.is<Particle> ()) {
	const auto* particle = object.as<Particle> ();
	considerAudioReactive (result, "scale", particle->scale);
	considerAudioReactive (result, "angles", particle->angles);
	considerAudioReactive (result, "parallaxDepth", particle->parallaxDepth);
    } else {
	considerAudioReactive (result, "scale", object.groupScale);
	considerAudioReactive (result, "angles", object.groupAngles);
    }

    return result;
}

float readScriptPropertyFloat (DynamicValue& value, const std::string& key) {
    auto& properties = value.getProperties ();
    const auto it = properties.find (key);

    return it != properties.end () && it->second && it->second->value ? it->second->value->getFloat () : 0.0f;
}
}

void WallpaperApplication::listAudioObjectsForProject (const std::string& background, const Project& project) {
    if (!project.wallpaper->is<Scene> ()) {
	return;
    }

    const auto scene = project.wallpaper->as<Scene> ();

    sLog.out ("Audio-reactive objects for ", background, ":");

    for (const auto& object : scene->objects) {
	for (const auto& reactive : collectAudioReactiveProperties (*object)) {
	    sLog.out (
		"  ", object->id, " - ", object->name, " (", reactive.name,
		"): minvalue=", readScriptPropertyFloat (*reactive.value, "minvalue"),
		" maxvalue=", readScriptPropertyFloat (*reactive.value, "maxvalue"),
		" frequency=", readScriptPropertyFloat (*reactive.value, "frequency"),
		" smoothing=", readScriptPropertyFloat (*reactive.value, "smoothing")
	    );
	}
    }
}

void WallpaperApplication::listAudioObjects () const {
    if (!this->m_context.settings.general.onlyListAudioObjects) {
	return;
    }

    for (const auto& [background, info] : this->m_backgrounds) {
	WallpaperEngine::Application::WallpaperApplication::listAudioObjectsForProject (background, *info);
    }
}

void WallpaperApplication::setupAudioSensitivityForProject (const Project& project) {
    if (!project.wallpaper->is<Scene> ()) {
	return;
    }

    const auto scene = project.wallpaper->as<Scene> ();

    for (const auto& object : scene->objects) {
	const auto sensitivity = project.overrides.objectAudioSensitivity (object->id, object->name);

	if (!sensitivity.has_value ()) {
	    continue;
	}

	for (const auto& reactive : collectAudioReactiveProperties (*object)) {
	    auto& scriptProps = reactive.value->getProperties ();
	    const auto minIt = scriptProps.find ("minvalue");
	    const auto maxIt = scriptProps.find ("maxvalue");

	    if (minIt == scriptProps.end () || maxIt == scriptProps.end () || !minIt->second->value
		|| !maxIt->second->value) {
		continue;
	    }

	    const auto& [unscaledMin, unscaledMax]
		= project.unscaledAudioRanges
		      .try_emplace (
			  reactive.value, minIt->second->value->getFloat (), maxIt->second->value->getFloat ()
		      )
		      .first->second;
	    const auto [newMin, newMax]
		= WallpaperEngine::Data::Utils::scaleAudioRange (unscaledMin, unscaledMax, sensitivity.value ());

	    minIt->second->value->update (newMin, DynamicValue::UpdateSource::User);
	    maxIt->second->value->update (newMax, DynamicValue::UpdateSource::User);

	    sLog.debug (
		"Applying audio sensitivity ", sensitivity.value (), " to ", object->id, " - ", object->name, " (",
		reactive.name, ")"
	    );
	}
    }
}

void WallpaperApplication::setupSoundVolumeForProject (const Project& project) {
    if (!project.wallpaper->is<Scene> ()) {
	return;
    }

    const auto scene = project.wallpaper->as<Scene> ();

    for (const auto& object : scene->objects) {
	if (!object->is<Sound> ()) {
	    continue;
	}

	const auto* sound = object->as<Sound> ();
	const auto volume = project.overrides.objectSoundVolume (object->id, object->name);

	if (!volume.has_value () || !sound->volume || !sound->volume->value) {
	    continue;
	}

	sound->volume->value->update (std::clamp (volume.value (), 0.0f, 1.0f), DynamicValue::UpdateSource::User);

	sLog.debug ("Applying sound volume ", volume.value (), " to ", object->id, " - ", object->name);
    }
}

void WallpaperApplication::setupBrowser () {
    // CEF allows one CefInitialize/CefShutdown per process, so only the --web-host process hosts it
    if (!this->m_context.settings.general.webHost || this->m_browserContext) {
	return;
    }

    this->m_browserContext = std::make_unique<WebBrowser::WebBrowserContext> (*this);
}

void WallpaperApplication::setupOutput () {
    const char* XDG_SESSION_TYPE = getenv ("XDG_SESSION_TYPE");

    if (!XDG_SESSION_TYPE) {
	sLog.exception (
	    "Cannot read environment variable XDG_SESSION_TYPE, window server detection failed. Please ensure proper "
	    "values are set"
	);
    }

    std::string sessionType = XDG_SESSION_TYPE;

#ifdef ENABLE_WAYLAND
    const auto drivers = sVideoFactories.getRegisteredDrivers ();

    if (sessionType == "wayland" && this->m_context.settings.render.mode == ApplicationContext::DESKTOP_BACKGROUND
	&& getenv ("DISPLAY") != nullptr && std::ranges::find (drivers, "x11") != drivers.end ()
	&& WallpaperEngine::Desktop::compositorLacksLayerShell ()) {
	sLog.out ("The compositor has no layer shell, drawing through XWayland into a background window instead");
	setenv ("LWE_X11_BACKGROUND_WINDOW", "1", 0);
	setenv ("LWE_XWAYLAND_FALLBACK", "1", 1);
	unsetenv ("WAYLAND_DISPLAY");
	setenv ("XDG_SESSION_TYPE", "x11", 1);
	sessionType = "x11";
    }
#endif

    sLog.debug ("Checking for window servers: ");

    for (const auto& windowServer : sVideoFactories.getRegisteredDrivers ()) {
	sLog.debug ("\t", windowServer);
    }

    this->m_videoDriver
	= sVideoFactories.createVideoDriver (this->m_context.settings.render.mode, sessionType, this->m_context, *this);
    this->m_fullScreenDetector
	= sVideoFactories.createFullscreenDetector (sessionType, this->m_context, *this->m_videoDriver);
}

void WallpaperApplication::setupAudio () {
    // one recorder for the whole run: wallpapers keep a reference to it, its capture starts with the first wallpaper
    // that processes audio
    if (this->m_context.settings.audio.audioprocessing) {
	this->m_audioRecorder
	    = std::make_unique<WallpaperEngine::Audio::Drivers::Recorders::PulseAudioPlaybackRecorder> (
		this->audioInput ()
	    );
    } else {
	this->m_audioRecorder = std::make_unique<WallpaperEngine::Audio::Drivers::Recorders::PlaybackRecorder> ();
    }

    if (this->m_context.settings.audio.automute) {
	m_audioDetector = std::make_unique<WallpaperEngine::Audio::Drivers::Detectors::PulseAudioPlayingDetector> (
	    this->m_context, *this->m_fullScreenDetector
	);
    } else {
	m_audioDetector = std::make_unique<WallpaperEngine::Audio::Drivers::Detectors::AudioPlayingDetector> (
	    this->m_context, *this->m_fullScreenDetector
	);
    }

    m_audioDriver = std::make_unique<WallpaperEngine::Audio::Drivers::SDLAudioDriver> (
	this->m_context, *this->m_audioDetector, *this->m_audioRecorder
    );
    m_audioContext = std::make_unique<WallpaperEngine::Audio::AudioContext> (*m_audioDriver);

    for (const auto& [background, project] : this->m_backgrounds) {
	this->ensureAudioCapture (*project);
    }
}

void WallpaperApplication::ensureAudioCapture (const Project& project) {
    if (project.supportsAudioProcessing && this->m_audioDriver) {
	this->m_audioRecorder->start ();
    }
}

ApplicationContext::SpanGroup* WallpaperApplication::findSpanGroup (const std::string& screen) {
    return const_cast<ApplicationContext::SpanGroup*> (std::as_const (*this).findSpanGroup (screen));
}

const ApplicationContext::SpanGroup* WallpaperApplication::findSpanGroup (const std::string& screen) const {
    if (!screen.starts_with ("span:")) {
	return nullptr;
    }

    for (const auto& spanGroup : this->m_context.settings.general.spanGroups) {
	if (!spanGroup.screens.empty () && "span:" + spanGroup.screens.front () == screen) {
	    return &spanGroup;
	}
    }

    return nullptr;
}

namespace {
/** The audio thread keeps mixing while the render thread builds the next wallpaper, so the outgoing one is silenced */
struct OutgoingHush {
    std::vector<std::weak_ptr<WallpaperEngine::Render::CWallpaper>> held;

    OutgoingHush () = default;
    OutgoingHush (const OutgoingHush&) = delete;
    OutgoingHush& operator= (const OutgoingHush&) = delete;

    void add (const std::shared_ptr<WallpaperEngine::Render::CWallpaper>& wallpaper) {
	wallpaper->setAudioHushed (true);
	this->held.push_back (wallpaper);
    }

    ~OutgoingHush () {
	for (const auto& weak : this->held) {
	    if (const auto wallpaper = weak.lock ()) {
		wallpaper->setAudioHushed (false);
	    }
	}
    }
};
}

std::shared_ptr<WallpaperEngine::Render::CWallpaper> WallpaperApplication::buildScreenWallpaper (
    const std::string& screen, const Project& project, const std::filesystem::path& path,
    const WallpaperEngine::Render::SoundStart& sounds
) {
    const BuildInputs inputs = this->buildInputs (screen);

    return WallpaperEngine::Render::CWallpaper::fromWallpaper (
	*project.wallpaper, *this->m_renderContext, *this->m_audioContext, path, this->resolveScreenScaling (screen),
	inputs.clamp, inputs.renderSize, sounds
    );
}

WallpaperApplication::BuildInputs WallpaperApplication::buildInputs (const std::string& screen) const {
    const auto& general = this->m_context.settings.general;
    const auto clampIt = general.screenClamps.find (screen);

    return {
	.expandCanvas = general.expandCanvas,
	.repairAssets = general.repairAssets,
	.clamp
	= clampIt != general.screenClamps.end () ? clampIt->second : this->m_context.settings.render.window.clamp,
	.renderSize = this->resolveScreenRenderSize (screen),
    };
}

// one hidden draw does the first-frame work (textures, shaders) before the switch; render() also presents, so it goes
// to a scratch target that is thrown away
void WallpaperApplication::warmWallpaper (WallpaperEngine::Render::CWallpaper& wallpaper, const glm::ivec2& size) {
    const auto width = static_cast<uint32_t> (size.x);
    const auto height = static_cast<uint32_t> (size.y);
    const WallpaperEngine::Render::CFBO target (
	"_rt_Warm", WallpaperEngine::Data::Assets::TextureFormat_ARGB8888,
	WallpaperEngine::Data::Assets::TextureFlags_ClampUVs, 1.0f, width, height, width, height
    );

    wallpaper.setDestinationFramebuffer (target.getFramebuffer ());
    wallpaper.render (glm::ivec4 (0, 0, size.x, size.y), false);
    wallpaper.setDestinationFramebuffer (0);
    WallpaperEngine::Render::DrawStats::bindFramebuffer (GL_FRAMEBUFFER, 0);
    // the draw took the LED feed if nothing held it, a hidden wallpaper must not keep it from the ones on screen
    WallpaperEngine::Led::releaseFeed (&wallpaper);
}

std::optional<std::filesystem::path> WallpaperApplication::prepareReadyFile () const {
    const auto controlFile = this->hotswapControlFile ();

    if (!controlFile.has_value ()) {
	return std::nullopt;
    }

    return controlFile->string () + ".ready";
}

void WallpaperApplication::reportPrepare (const bool built, const std::string& path) {
    if (const auto readyFile = this->prepareReadyFile ()) {
	writeFileAtomic (*readyFile, { built ? "prepared " : "failed ", path, "\n" });
    }
}

void WallpaperApplication::installWallpaper (
    const std::string& screen, const Project& project, const std::filesystem::path& path, const bool holdPrevious,
    const bool animate, std::shared_ptr<WallpaperEngine::Render::CWallpaper> prebuilt
) try {
    LWE_ZONE_TEXT ("install wallpaper", screen);
    const auto* spanGroup = this->findSpanGroup (screen);

    OutgoingHush outgoing;

    if (holdPrevious) {
	const auto& installed = this->m_renderContext->getWallpapers ();
	std::vector<std::string> names { screen };

	if (spanGroup != nullptr) {
	    names = spanGroup->screens;
	}

	for (const auto& name : names) {
	    if (const auto it = installed.find (name); it != installed.end ()) {
		outgoing.add (it->second);
	    }
	}
    }

    const auto configure
	= [&] (auto& wallpaper, const auto& zoom, const auto& offset, const auto& alignment, const auto& cornerColor) {
	      wallpaper.setAudioPolicy (this->screenMuted (screen), this->ambientVolume ());
	      wallpaper.setStorageScreen (this->storageScreen (screen));
	      wallpaper.setZoom (zoom);
	      wallpaper.setOffset (offset.x, offset.y);
	      wallpaper.setAlignment (alignment);
	      wallpaper.setCornerColor (cornerColor);
	      wallpaper.setImageAdjustments (project.overrides.imageAdjustments.over (project.imageAdjustments));

	      if (wallpaper.template is<WallpaperEngine::Render::Wallpapers::CVideo> ()) {
		  wallpaper.template as<WallpaperEngine::Render::Wallpapers::CVideo> ()->setSegments (
		      project.overrides.videoSegments
		  );
	      }
	  };

    // the sounds of a scene start while it still loads, on a screen that has to be silent too
    const WallpaperEngine::Render::SoundStart sounds {
	.volume = this->screenMuted (screen) ? std::optional<int> (0) : this->ambientVolume (),
    };

    if (spanGroup == nullptr) {
	const bool reused = prebuilt != nullptr;
	auto wallpaper = reused ? std::move (prebuilt) : this->buildScreenWallpaper (screen, project, path, sounds);

	// built by prepare=: the live settings may have changed since (the build inputs have not, see canShowStaged)
	if (reused) {
	    wallpaper->setScalingMode (this->resolveScreenScaling (screen));
	    wallpaper->setStaged (false);
	    wallpaper->applyPlaybackSettings ();
	}

	configure (
	    *wallpaper, this->resolveScreenZoom (screen), this->resolveScreenOffset (screen),
	    this->resolveScreenAlignment (screen), this->resolveScreenCornerColor (screen)
	);
	this->m_renderContext->setWallpaper (screen, std::move (wallpaper), holdPrevious, animate);
	return;
    }

    const auto& viewports = this->m_renderContext->getOutput ().getViewports ();
    glm::ivec2 low (INT_MAX);
    glm::ivec2 high (INT_MIN);

    for (const auto& name : spanGroup->screens) {
	const auto it = viewports.find (name);

	if (it == viewports.end ()) {
	    sLog.error ("Span group screen not found: ", name);
	    continue;
	}

	low = glm::min (low, it->second->globalPosition);
	high = glm::max (high, it->second->globalPosition + it->second->logicalSize);
    }

    if (high.x <= low.x || high.y <= low.y) {
	// built all the same like for a single output that is not there, the bounds follow its first monitor
	low = glm::ivec2 (0);
	high = this->resolveScreenRenderSize (screen);
    }

    std::shared_ptr<WallpaperEngine::Render::CWallpaper> wallpaper
	= WallpaperEngine::Render::CWallpaper::fromWallpaper (
	    *project.wallpaper, *this->m_renderContext, *this->m_audioContext, path, spanGroup->scaling,
	    spanGroup->clamp, high - low, sounds
	);
    configure (*wallpaper, spanGroup->zoom, spanGroup->offset, spanGroup->alignment, spanGroup->cornerColor);
    wallpaper->setSpanInfo ({ .screens = spanGroup->screens, .totalBounds = { low, high - low } });

    for (const auto& name : spanGroup->screens) {
	this->m_renderContext->setWallpaper (name, wallpaper, holdPrevious, animate);
    }
} catch (const std::exception& e) {
    throw std::runtime_error ("Cannot set up wallpaper '" + path.string () + "' on " + screen + ": " + e.what ());
}

void WallpaperApplication::prepareOutputs () {
    m_renderContext
	= std::make_unique<WallpaperEngine::Render::RenderContext> (*m_videoDriver, *this, *this->m_mediaSource);

    for (const auto& [background, info] : this->m_backgrounds) {
	if (this->findSpanGroup (background) == nullptr) {
	    this->installWallpaper (background, *info, this->resolveScreenBackgroundPath (background), false);
	    continue;
	}

	try {
	    this->installWallpaper (background, *info, this->resolveScreenBackgroundPath (background), false);
	} catch (const std::runtime_error& e) {
	    sLog.error ("Skipping span group ", background, ": ", e.what ());
	}
    }

    this->applyAudioPolicy ();
}

void WallpaperApplication::setupOpenGLDebugging () {
    glDebugMessageCallback (CustomGLDebugCallback, nullptr);
    glEnable (GL_DEBUG_OUTPUT_SYNCHRONOUS);
}

void WallpaperApplication::setup () {
    this->setupOutput ();

    // we_manager's LD_PRELOAD (system libEGL) has done its job here, but CEF's subprocesses would inherit it and WebGL
    // silently stops painting only affects processes started after this point
    unsetenv ("LD_PRELOAD");

    this->setupAudio ();
    this->prepareOutputs ();
    WallpaperEngine::Application::WallpaperApplication::setupOpenGLDebugging ();
    this->updatePowerMonitor ();
    this->updateSessionMonitor ();

    if (this->m_context.settings.general.dumpStructure) {
	auto prettyPrinter = Data::Dumpers::StringPrinter ();

	for (const auto& [background, info] : this->m_renderContext->getWallpapers ()) {
	    prettyPrinter.printWallpaper (info->getWallpaperData ());
	}

	std::cout << prettyPrinter.str () << std::endl;
    }

#if DEMOMODE
    if (this->m_renderContext->getWallpapers ().size () > 1) {
	sLog.exception ("Demo mode only supports one background");
    }

    this->m_demo.width = this->m_renderContext->getWallpapers ().begin ()->second->getFramebufferWidth ();
    this->m_demo.height = this->m_renderContext->getWallpapers ().begin ()->second->getFramebufferHeight ();
    this->m_demo.pixels.assign (static_cast<size_t> (this->m_demo.width) * this->m_demo.height * 3, 0);
    this->m_demo.initialized = false;
    this->m_demo.frame = 0;
#endif
}

void WallpaperApplication::render () {
    LWE_ZONE ("main loop");

    if (this->m_isPaused ? !this->updatePausedFrame () : !this->advanceFrame ()) {
	// a prepare queued in the frame a hotswap woke the engine for would otherwise wait for the pause to end
	if (this->m_isPaused && this->m_context.state.general.keepRunning) {
	    this->runPendingPrepare ();
	}

	return;
    }

    // nothing is loaded any more on the way out
    if (!this->m_context.state.general.keepRunning) {
	return;
    }

    this->checkHotswapRequest ();
    this->runPendingPrepare ();
    this->updatePlaylists ();
    this->takeScheduledScreenshot ();
}

bool WallpaperApplication::updatePausedFrame () {
    usleep (FULLSCREEN_CHECK_WAIT_TIME);
    m_videoDriver->dispatchWhilePaused ();
    // a compositor that went away during a pause would leave the engine behind for ever
    this->stopWithDriver ();

    if (!this->m_context.state.general.keepRunning) {
	return false;
    }

    // unread messages count against the session bus quota, once it is used up the broker kicks other programs
    m_videoDriver->getInputContext ().drain ();
    m_mediaSource->discard ();

    // the delay spares the script reloads for alt-tab
    if (!this->m_inputSuspended && std::chrono::steady_clock::now () - this->m_pauseStart >= INPUT_SUSPEND_AFTER) {
	m_videoDriver->getInputContext ().suspend (true);
	this->m_inputSuspended = true;
    }

    // automute keeps following other programs' sound, or the music stays on until the wallpaper resumes
    if (this->m_audioDriver != nullptr) {
	this->m_audioDriver->getAudioDetector ().update ();
    }

    this->checkPauseFile ();

    const uint32_t reasons = this->pauseReasons ();
    this->logPauseReasons (reasons);

    // fullscreen pauses delay a hotswap, battery/idle pauses take it at once (it may lift them) and show one frame
    const bool takeHotswap = this->m_hotswapRequested && (reasons & PauseWindows) == 0 && this->hasViewport ();
    // a monitor that was plugged in or woke up meanwhile gets its wallpaper from a running engine
    const bool attachOutput = m_videoDriver->outputWaiting ();

    if (reasons != 0 && !takeHotswap && !attachOutput) {
	return false;
    }

    this->m_showFrameWhilePaused = takeHotswap || attachOutput;
    this->m_showTimeLeft = SHOW_WHILE_PAUSED_SECONDS;
    m_renderContext->setPause (false);

    const auto pausedNow = std::chrono::steady_clock::now ();
    const auto pausedDuration = pausedNow - this->m_pauseStart;

    for (auto& [_, playlist] : this->m_activePlaylists) {
	if (!playlist.definition.settings.updateOnPause) {
	    playlist.nextSwitch += pausedDuration;
	    playlist.lastUpdate += pausedDuration;
	}
    }

    if (this->m_inputSuspended) {
	m_videoDriver->getInputContext ().suspend (false);
	this->m_inputSuspended = false;
    }

    this->m_isPaused = false;

    return true;
}

WallpaperApplication::FrameClock WallpaperApplication::stepClocks () {
    static std::optional<double> rawTimeLast;

    g_Daytime = localDayFraction ();

    static const float fixedTimestep = [] {
	const char* value = std::getenv ("LWE_FIXED_TIMESTEP");
	return value != nullptr ? std::max (0.0f, std::strtof (value, nullptr)) : 0.0f;
    }();

    const double rawTimeNow = m_videoDriver->getRenderTime ();
    // live WE 2.9: the first update's frametime is about 0 (0.0002 s), the time spent loading does not count, and the
    // second comes a whole frame later: the limiter measures the first frame from here, not from the start of the load
    if (!rawTimeLast.has_value ()) {
	this->m_frameEnd = std::chrono::steady_clock::now ();
    }

    const float rawDelta
	= fixedTimestep > 0.0f ? fixedTimestep : static_cast<float> (rawTimeNow - rawTimeLast.value_or (rawTimeNow));
    rawTimeLast = rawTimeNow;

    g_TimeLast = g_Time;
    if (!this->m_context.settings.render.freezeAnimations) {
	// WE clamps a frame's step to [1e-4, 0.25] (2.8.42), a stall doesn't make scripts catch up at
	// once
	g_Time += std::clamp (
	    std::min (rawDelta, MAX_FRAME_STEP) * this->m_context.settings.render.playbackSpeed, 0.0001f, MAX_FRAME_STEP
	);
    }
    g_RealTime = fixedTimestep > 0.0f ? g_RealTime + fixedTimestep : rawTimeNow;

    // fixed steps keep the rounding the reference renders were made with
    if (fixedTimestep > 0.0f) {
	g_Time = static_cast<float> (g_Time);
	g_RealTime = static_cast<float> (g_RealTime);
    }

    return { fixedTimestep, rawDelta };
}

bool WallpaperApplication::advanceFrame () {
    const auto [fixedTimestep, rawDelta] = this->stepClocks ();

    {
	LWE_ZONE ("audio media input");
	m_audioDriver->update (rawDelta * this->m_context.settings.render.playbackSpeed);
	m_mediaSource->update ();
	m_videoDriver->getInputContext ().update ();
    }

    static const int64_t hotswapFrame = [] {
	const char* value = std::getenv ("LWE_HOTSWAP_AT_FRAME");
	return value != nullptr ? std::strtoll (value, nullptr, 10) : -1;
    }();

    if (hotswapFrame >= 0 && m_videoDriver->getFrameCounter () == static_cast<uint64_t> (hotswapFrame)) {
	this->m_hotswapRequested = true;
	this->checkHotswapRequest ();
    }

    {
	LWE_ZONE ("dispatch events");
	m_videoDriver->dispatchEventQueue ();
    }

    this->m_renderContext->holdUnplugged ();
    this->m_renderContext->countPlayIn (std::min (rawDelta, MAX_FRAME_STEP));
    this->m_showTimeLeft -= std::min (rawDelta, MAX_FRAME_STEP);

    if (fixedTimestep <= 0.0f && !this->m_context.settings.render.freezeAnimations) {
	this->waitForSpriteSheets ();
    }

    this->limitFrameRate ();

    this->stopWithDriver ();
    this->recordDemoFrame ();

    return !this->enterPauseIfNeeded ();
}

void WallpaperApplication::stopWithDriver () {
    if (this->m_context.state.general.keepRunning && m_videoDriver->closeRequested ()) {
	sLog.out ("Stop requested by driver");
	this->m_context.state.general.keepRunning = false;
    }
}

// spritesheetrefreshsync: sleep until the first image's next sprite frame
void WallpaperApplication::waitForSpriteSheets () {
    std::optional<float> syncDelay;

    for (const auto& [screen, wallpaper] : this->m_renderContext->getWallpapers ()) {
	if (!wallpaper->is<WallpaperEngine::Render::Wallpapers::CScene> ()
	    || this->m_renderContext->isUnplugged (wallpaper)) {
	    continue;
	}

	if (const auto delay = wallpaper->as<WallpaperEngine::Render::Wallpapers::CScene> ()->spriteSheetSyncDelay ();
	    delay.has_value ()) {
	    syncDelay = std::min (syncDelay.value_or (*delay), *delay);
	}
    }

    if (syncDelay.has_value ()) {
	float wait = *syncDelay;
	const float speed = this->m_context.settings.render.playbackSpeed;

	if (speed > 0.001f) {
	    wait /= speed;
	}

	std::this_thread::sleep_for (std::chrono::milliseconds (static_cast<int> (std::min (wait, 0.25f) * 1000.0f)));
    }
}

void WallpaperApplication::limitFrameRate () {
    const auto frameDone = std::chrono::steady_clock::now ();
    const auto pause = this->m_framePacer.beginSleep (
	frameDone - this->m_frameEnd, this->frameRateLimit (), this->m_context.settings.render.frameLimiter == "fixed"
    );

    if (pause > std::chrono::nanoseconds::zero ()) {
	LWE_ZONE ("frame limiter sleep");
	std::this_thread::sleep_for (pause);
    }

    this->m_frameEnd = std::chrono::steady_clock::now ();
    this->m_framePacer.endSleep (this->m_frameEnd - frameDone);

    static const bool paceStats = std::getenv ("LWE_FRAME_STATS") != nullptr;
    static auto paceWindowStart = this->m_frameEnd;

    if (paceStats && this->m_frameEnd - paceWindowStart >= std::chrono::seconds (2)) {
	this->logFramePace (paceWindowStart);
	paceWindowStart = this->m_frameEnd;
    }
}

void WallpaperApplication::logFramePace (const std::chrono::steady_clock::time_point windowStart) {
    const auto stats = this->m_framePacer.takeStats ();
    const auto millis
	= [] (std::chrono::nanoseconds time) { return std::chrono::duration<double, std::milli> (time).count (); };
    const double n = std::max (1, stats.frames);

    sLog.out (
	"FRAME-PACE: limit ", this->frameRateLimit (), " fps, loop ",
	n * 1000.0 / millis (this->m_frameEnd - windowStart), " fps | work avg ", millis (stats.work) / n, " max ",
	millis (stats.workMax), " | sleep asked avg ", millis (stats.asked) / n, " got avg ", millis (stats.slept) / n,
	" (worst overshoot ", millis (stats.overshootMax), ") | no sleep ", stats.late, " of ", stats.frames,
	" frames (ms)"
    );
}

void WallpaperApplication::recordDemoFrame () {
#if DEMOMODE
    // wait a full render cycle before starting, giving video/web decoders time to set up
    if (m_videoDriver->getFrameCounter () > (uint32_t)this->m_context.settings.render.maximumFPS) {
	if (!this->m_demo.initialized) {
	    this->m_demo.width = this->m_renderContext->getWallpapers ().begin ()->second->getFramebufferWidth ();
	    this->m_demo.height = this->m_renderContext->getWallpapers ().begin ()->second->getFramebufferHeight ();
	    this->m_demo.pixels.assign (static_cast<size_t> (this->m_demo.width) * this->m_demo.height * 3, 0);
	    init_encoder ("output.webm", this->m_demo.width, this->m_demo.height);
	    this->m_demo.initialized = true;
	}

	DrawStats::bindFramebuffer (
	    GL_FRAMEBUFFER, this->m_renderContext->getWallpapers ().begin ()->second->getWallpaperFramebuffer ()
	);

	glPixelStorei (GL_PACK_ALIGNMENT, 1);
	glReadPixels (
	    0, 0, this->m_demo.width, this->m_demo.height, GL_RGB, GL_UNSIGNED_BYTE, this->m_demo.pixels.data ()
	);
	write_video_frame (this->m_demo.pixels.data ());
	this->m_demo.frame++;

	if (this->m_demo.frame >= FRAME_COUNT) {
	    this->m_context.state.general.keepRunning = false;
	}
    }
#endif
}

bool WallpaperApplication::enterPauseIfNeeded () {
    this->checkPauseFile ();

    const uint32_t reasons = this->pauseReasons ();

    if (reasons != 0 && this->m_showFrameWhilePaused && (reasons & PauseWindows) == 0 && this->m_showTimeLeft > 0.0f
	&& !this->m_renderContext->settled ()) {
	return false;
    }

    // stopped half way, a transition would show both pictures mixed for the whole pause; where nobody looks it can wait
    if (reasons != 0 && (reasons & (PauseWindows | PauseLocked | PauseDisplayOff)) == 0
	&& this->m_renderContext->inTransition ()) {
	return false;
    }

    if (reasons != 0 && !this->m_showFrameWhilePaused && this->m_context.state.general.keepRunning) {
	this->logPauseReasons (reasons);
	this->m_isPaused = true;
	this->m_pauseStart = std::chrono::steady_clock::now ();

	m_renderContext->setPause (true);
	return true;
    }

    if (reasons == 0) {
	this->logPauseReasons (0);
    }

    this->m_showFrameWhilePaused = false;

    return false;
}

void WallpaperApplication::writeScreenshotStats (const std::string& target) {
    static const bool enabled = std::getenv ("LWE_SCREENSHOT_STATS") != nullptr;

    if (!enabled) {
	return;
    }

    const auto frame = this->m_videoDriver->getFrameCounter ();
    const auto frames = std::max<uint32_t> (1, frame - this->m_statsFrame);
    const auto totals = Render::DrawStats::take ();

    this->m_statsFrame = frame;

    std::ostringstream out;

    out << "{\"draws\": " << totals.draws / frames << ", \"primitives\": " << totals.primitives / frames
	<< ", \"programs\": " << totals.programs << ", \"copies\": " << totals.copies / frames
	<< ", \"targetChanges\": " << totals.targetChanges / frames << ", \"particles\": " << totals.particles
	<< ", \"particleCapacity\": " << totals.particleCapacity << ", \"particleBytes\": " << totals.particleBytes
	<< ", \"particleMs\": " << totals.particleMilliseconds
	<< ", \"scriptMs\": " << totals.scriptMilliseconds / frames
	<< ", \"clippingPasses\": " << totals.clippingPasses / frames << ", \"particleBoxes\": [";

    const char* between = "";

    for (const auto& [layer, box] : Render::DrawStats::particleBoxes ()) {
	out << between << "[" << layer;

	for (const float edge : box) {
	    out << ", " << edge;
	}

	out << "]";
	between = ", ";
    }

    out << "]}\n";
    WallpaperEngine::Data::Utils::writeFileAtomic (target + ".stats", out.str ());
}

void WallpaperApplication::takeScheduledScreenshot () {
    const auto& shot = this->m_context.settings.screenshot;

    if (!shot.take || this->m_screenShotTaken == true) {
	return;
    }

    if (this->m_videoDriver->getFrameCounter () < this->m_nextFrameScreenshot) {
	return;
    }

    auto target = shot.path;

    if (shot.sequence) {
	target = screenshotPatternPath (target.string (), this->m_screenshotNumber++);
    }

    this->takeScreenshot (target);
    this->writeScreenshotStats (target);

    if (shot.sequence && shot.count > 0 && this->m_screenshotNumber >= shot.count) {
	this->m_context.state.general.keepRunning = false;

	return;
    }

    if (shot.repeat) {
	this->m_nextFrameScreenshot = this->m_videoDriver->getFrameCounter () + std::max<uint32_t> (1, shot.delay);

	return;
    }

    this->m_screenShotTaken = true;
}

void WallpaperApplication::cleanup () {
    sLog.out ("Stopping");

#if DEMOMODE
    close_encoder ();
#endif
}

void WallpaperApplication::show () {
    setup ();

    if (const auto& leds = this->m_context.settings.leds; leds.enabled) {
	WallpaperEngine::Led::sharedOutput ().start (
	    {
		.host = leds.host,
		.port = leds.port,
		.brightness = { .boost = leds.boost, .factor = leds.brightness },
		.reduceFps = leds.reduceFps,
		.skipDevices = leds.skipDevices,
		.offDevices = leds.offDevices,
	    }
	);
    }

    while (this->m_context.state.general.keepRunning) {
	render ();
    }

    WallpaperEngine::Led::sharedOutput ().stop ();
    WallpaperEngine::Scripting::LocalStorage::flushAll ();
    cleanup ();
}

void WallpaperApplication::update (Render::Drivers::Output::OutputViewport* viewport) {
    m_renderContext->render (viewport);
}

void WallpaperApplication::signal (int signal) {
    if (signal == SIGUSR1) {
	this->m_hotswapRequested = true;
	return;
    }

    if (signal == SIGUSR2) {
	this->m_pauseFileChanged = true;
	return;
    }

    // no logger here, it allocates and a signal mid-malloc would deadlock
    static constexpr char message[] = "Stop requested by signal\n";
    std::ignore = write (STDOUT_FILENO, message, sizeof (message) - 1);
    this->m_context.state.general.keepRunning = false;
}

const std::map<std::string, ProjectUniquePtr>& WallpaperApplication::getBackgrounds () const {
    return this->m_backgrounds;
}

bool WallpaperApplication::isProjectLoaded (const uint64_t projectId) const {
    return std::ranges::any_of (
	       this->m_backgrounds,
	       [projectId] (const auto& entry) { return entry.second && entry.second->id == projectId; }
	   )
	|| std::ranges::any_of (this->m_staged, [projectId] (const auto& entry) {
	       return entry.second.project && entry.second.project->id == projectId;
	   });
}

ApplicationContext& WallpaperApplication::getContext () const { return this->m_context; }

const WallpaperEngine::Render::Drivers::Output::Output& WallpaperApplication::getOutput () const {
    return this->m_renderContext->getOutput ();
}

void WallpaperApplication::setDestinationFramebuffer (GLuint framebuffer) {
    this->m_destinationFramebuffer = framebuffer;
    for (const auto& [screen, wallpaper] : this->m_renderContext->getWallpapers ()) {
	wallpaper->setDestinationFramebuffer (framebuffer);
    };
}

GLuint WallpaperApplication::getDestinationFramebuffer () const { return this->m_destinationFramebuffer; }