#include "ApplicationContext.h"
#include "WallpaperEngine/Data/Parsers/Localization.h"

#include "PlaylistSchedule.h"
#include "Steam/FileSystem/FileSystem.h"
#include "WallpaperEngine/Data/JSON.h"
#include "WallpaperEngine/Data/Utils/DecimalNumber.h"
#include "WallpaperEngine/Data/Utils/FiniteFloat.h"
#include "WallpaperEngine/Logging/Log.h"
#include "WallpaperEngine/Render/CFBO.h"
#include "WallpaperEngine/Render/Transition.h"
#include "WallpaperEngine/Render/Wallpapers/CVideo.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <iostream>
#include <limits>
#include <optional>
#include <ranges>
#include <sstream>
#include <stdexcept>
#include <string_view>

#include <argparse/argparse.hpp>

using WallpaperEngine::Data::Utils::parseFiniteFloat;

#define WORKSHOP_APP_ID 431960
#define APP_DIRECTORY "wallpaper_engine"

using namespace WallpaperEngine::Application;
using WallpaperEngine::Data::Model::ImageAdjustments;

namespace {
// CEF and --web-host children re-run the whole argument parsing, the parent already reported all of it
bool isHelperProcess (int argc, char** argv, bool webHost) {
    if (webHost) {
	return true;
    }

    for (int i = 1; i < argc; i++) {
	if (std::string_view (argv[i]).starts_with ("--type=")) {
	    return true;
	}
    }

    return false;
}
}
using WallpaperEngine::Data::JSON::JSON;

std::filesystem::path ApplicationContext::resolvePlaylistItemPath (const std::string& raw) {
    if (raw.empty ()) {
	return {};
    }

    std::string cleaned = raw;

    constexpr std::string_view windowsPrefix = R"(\\?\)";

    if (cleaned.starts_with (windowsPrefix)) {
	cleaned = cleaned.substr (windowsPrefix.length ());
    }

    std::replace (cleaned.begin (), cleaned.end (), '\\', '/');

    if (cleaned.size () > 1 && cleaned[1] == ':') {
	cleaned = cleaned.substr (2);
    }

    if (!cleaned.empty () && cleaned.front () != '/') {
	cleaned.insert (cleaned.begin (), '/');
    }

    std::filesystem::path path = std::filesystem::path (cleaned).lexically_normal ();

    std::error_code error;

    if (std::filesystem::is_regular_file (path, error)) {
	path = path.parent_path ();
    }

    return path;
}

std::filesystem::path ApplicationContext::configFilePath () {
    try {
	return Steam::FileSystem::appDirectory (APP_DIRECTORY, "") / "config.json";
    } catch (std::runtime_error&) {
	sLog.exception ("Cannot locate wallpaper engine installation to read config.json");
	return {};
    }
}

std::optional<JSON> ApplicationContext::parseConfigJson (const std::filesystem::path& path) {
    if (path.empty ()) {
	return std::nullopt;
    }

    std::ifstream configFile (path);

    if (!configFile.is_open ()) {
	sLog.exception ("Cannot open wallpaper engine config file at ", path);
	return std::nullopt;
    }

    try {
	return JSON::parse (configFile);
    } catch (const std::exception& e) {
	sLog.error ("Failed parsing wallpaper engine config.json: ", e.what ());
	return std::nullopt;
    }
}

std::optional<ApplicationContext::PlaylistDefinition>
ApplicationContext::buildPlaylistDefinition (const JSON& playlistJson, const std::string& fallbackName) const {
    PlaylistDefinition definition;
    definition.name = playlistJson.optional<std::string> ("name", fallbackName);
    definition.settings = ApplicationContext::parsePlaylistSettings (playlistJson);
    ApplicationContext::collectPlaylistItems (
	playlistJson, definition.name.empty () ? fallbackName : definition.name, definition
    );

    if (definition.items.empty ()) {
	return std::nullopt;
    }

    if (definition.name.empty ()) {
	if (fallbackName.empty ()) {
	    sLog.error ("Skipping playlist with no name");
	    return std::nullopt;
	}

	definition.name = fallbackName;
    }

    return definition;
}

ApplicationContext::PlaylistSettings ApplicationContext::parsePlaylistSettings (const JSON& playlistJson) {
    PlaylistSettings result;
    const auto settingsJson = playlistJson.optional ("settings");
    result.delayMinutes = settingsJson ? settingsJson->optional<uint32_t> ("delay", 60) : 60;
    result.mode = settingsJson ? settingsJson->optional<std::string> ("mode", "timer") : "timer";
    result.order = settingsJson ? settingsJson->optional<std::string> ("order", "sequential") : "sequential";
    result.updateOnPause = settingsJson ? settingsJson->optional<bool> ("updateonpause", false) : false;
    result.videoSequence = settingsJson ? settingsJson->optional<bool> ("videosequence", false) : false;
    // WE only reads beginfirst in timer mode and playintro with beginfirst on
    if (settingsJson && result.mode == "timer") {
	result.beginFirst = settingsJson->optional<bool> ("beginfirst", false);
	result.playIntro = result.beginFirst && settingsJson->optional<bool> ("playintro", false);
    }

    // WE 2.9: the day and the night list each run in the daynighttiming mode, timer unless that names logon or never
    if (settingsJson && result.mode == "daynight") {
	DayNightSettings dayNight;
	const auto timing = settingsJson->optional<std::string> ("daynighttiming", "timer");
	const auto source = settingsJson->optional<std::string> ("daynightsource", "");
	auto minutes = [&settingsJson] (const char* key) -> std::optional<double> {
	    const auto value = settingsJson->optional (key);

	    return value.has_value () && value->is_number () ? std::optional<double> (value->get<double> ())
							     : std::nullopt;
	};

	result.mode = timing == "logon" || timing == "never" ? timing : "timer";
	dayNight.source = source == "theme" ? DayNightSettings::Source::Theme
	    : source == "location"          ? DayNightSettings::Source::Location
					    : DayNightSettings::Source::Times;
	dayNight.sunrise = dayNightMinutes (minutes ("sunrise"));
	dayNight.sunset = dayNightMinutes (minutes ("sunset"));
	result.dayNight = dayNight;
    }

    // WE's transition ids and its pool of them, drawn by Render/WeTransitions
    if (const auto transition = settingsJson ? settingsJson->optional ("transition") : std::nullopt;
	transition.has_value ()) {
	result.transition = Render::WeTransition::parseChoice (transition, settingsJson->optional ("transitionpool"));
	result.transitionMs = std::clamp (
	    settingsJson->optional<int> ("transitiontime", 500), Render::TRANSITION_MIN_MS, Render::TRANSITION_MAX_MS
	);
    }

    return result;
}

bool ApplicationContext::PlaylistDefinition::selectDayNight (const bool night) {
    if (this->allItems.empty ()) {
	this->allItems = this->items;
	this->allPresets = this->presets;
    }

    std::vector<std::filesystem::path> shownItems;
    std::vector<ItemPreset> shownPresets;

    for (std::size_t index = 0; index < this->allItems.size (); index++) {
	if (this->allPresets[index].night == night) {
	    shownItems.push_back (this->allItems[index]);
	    shownPresets.push_back (this->allPresets[index]);
	}
    }

    if (shownItems.empty ()) {
	return false;
    }

    this->items = std::move (shownItems);
    this->presets = std::move (shownPresets);
    this->slots.assign (this->items.size (), { 0.0f, true });
    this->showingNight = night;
    return true;
}

std::vector<float> ApplicationContext::PlaylistDefinition::scheduleEnds () const {
    std::vector<float> requested;

    requested.reserve (this->slots.size ());

    for (const auto& slot : this->slots) {
	requested.push_back (slot.end);
    }

    const auto all = this->settings.isDayOfWeek () ? dayOfWeekEnds (this->slots.size ()) : daytimeEnds (requested);
    std::vector<float> ends;

    ends.reserve (this->items.size ());

    for (std::size_t slot = 0; slot < this->slots.size (); slot++) {
	if (this->slots[slot].usable) {
	    ends.push_back (all[slot]);
	}
    }

    return ends;
}

std::size_t ApplicationContext::PlaylistDefinition::initialIndex () const {
    if (this->settings.isLogon () && this->items.size () > 1) {
	return logonIndex (logonStateFile (), this->name, this->items.size (), currentSessionToken (), false);
    }

    if (!this->settings.isScheduled () || this->items.size () < 2) {
	return 0;
    }

    return std::min (scheduledIndexNow (this->scheduleEnds (), this->settings.isDayOfWeek ()), this->items.size () - 1);
}

void ApplicationContext::PlaylistDefinition::commitStart () const {
    if (this->settings.isLogon () && this->items.size () > 1) {
	[[maybe_unused]] const auto index
	    = logonIndex (logonStateFile (), this->name, this->items.size (), currentSessionToken ());
    }
}

void ApplicationContext::collectPlaylistItems (
    const JSON& playlistJson, const std::string& name, PlaylistDefinition& definition
) {
    const auto jsonItems = playlistJson.optional ("items");

    if (!jsonItems.has_value () || !jsonItems->is_array ()) {
	sLog.error ("Skipping playlist ", name, ": missing items");
	return;
    }

    for (const auto& rawItem : *jsonItems) {
	// an item is a path or, in daytime playlists, {"file", "daytimeend", "preset"}
	const auto file = rawItem.is_object () ? rawItem.find ("file") : rawItem.end ();
	const bool entry = rawItem.is_string () || (file != rawItem.end () && file->is_string ());

	if (!entry) {
	    continue;
	}

	auto resolvedPath = ApplicationContext::resolvePlaylistItemPath (
	    rawItem.is_string () ? rawItem.get<std::string> () : file->get<std::string> ()
	);

	const auto end = rawItem.is_object () ? rawItem.find ("daytimeend") : rawItem.end ();
	const float requestedEnd = end != rawItem.end () && end->is_number () ? end->get<float> () : 0.0f;

	if (resolvedPath.empty ()) {
	    definition.slots.push_back ({ requestedEnd, false });
	    continue;
	}

	std::error_code error;

	if (!std::filesystem::exists (resolvedPath, error)) {
	    sLog.error ("Skipping playlist item not found: ", resolvedPath.string ());
	    definition.slots.push_back ({ requestedEnd, false });
	    continue;
	}

	const auto preset = rawItem.is_object () ? rawItem.find ("preset") : rawItem.end ();

	PlaylistDefinition::ItemPreset details;

	if (preset != rawItem.end () && preset->is_string ()) {
	    details.file = file != rawItem.end () ? file->get<std::string> () : "";
	    details.name = preset->get<std::string> ();
	}

	const auto tag = rawItem.is_object () ? rawItem.find ("tag") : rawItem.end ();

	details.night = tag != rawItem.end () && tag->is_string () && tag->get<std::string> () == "night";

	definition.slots.push_back ({ requestedEnd, true });
	definition.addItem (std::move (resolvedPath), std::move (details));
    }

    if (definition.items.empty ()) {
	sLog.error ("Skipping playlist ", name, ": no usable items found");
    }
}

void ApplicationContext::registerPlaylist (PlaylistDefinition&& definition) {
    this->m_configPlaylists.insert_or_assign (definition.name, std::move (definition));
}

namespace {
const JSON* findSavedPreset (const std::optional<JSON>& wpresets, const std::string& file, const std::string& name) {
    if (!wpresets.has_value () || !wpresets->is_object ()) {
	return nullptr;
    }

    const auto forFile = wpresets->find (file);

    if (forFile == wpresets->end () || !forFile->is_object ()) {
	return nullptr;
    }

    const auto list = forFile->find ("presets");

    if (list == forFile->end () || !list->is_array ()) {
	return nullptr;
    }

    for (const auto& saved : *list) {
	const auto savedName = saved.is_object () ? saved.find ("name") : saved.end ();

	if (savedName != saved.end () && savedName->is_string () && savedName->get<std::string> () == name) {
	    // the first entry with that name wins, its values are the "properties" object (values next
	    // to "name" are not read)
	    const auto values = saved.find ("properties");

	    return values != saved.end () && values->is_object () ? &*values : nullptr;
	}
    }

    return nullptr;
}
}

void ApplicationContext::loadPlaylistsFromConfig () {
    if (this->m_loadedConfigPlaylists) {
	return;
    }

    this->m_loadedConfigPlaylists = true;

    const auto configPath = ApplicationContext::configFilePath ();
    const auto root = ApplicationContext::parseConfigJson (configPath);
    if (!root.has_value ()) {
	return;
    }

    const auto steamUser = root->optional ("steamuser");

    if (!steamUser.has_value ()) {
	sLog.exception ("Cannot find steamuser section in config.json");
    }

    // general.wpresets.<file>.presets is a list of {"name":..., "properties": {<property>: <value>}}
    const auto general = steamUser->optional ("general");
    const auto savedPresets = general ? general->optional ("wpresets") : std::nullopt;
    std::optional<GeoLocation> place;

    if (const auto user = general ? general->optional ("user") : std::nullopt) {
	const auto where = user->optional ("geolocation");
	const auto latitude = where ? where->optional ("latitude") : std::nullopt;
	const auto longitude = where ? where->optional ("longitude") : std::nullopt;

	if (latitude && longitude && latitude->is_number () && longitude->is_number ()) {
	    place = GeoLocation { latitude->get<double> (), longitude->get<double> () };
	}
    }

    auto addPlaylist = [this, &savedPresets, &place] (const JSON& playlistJson, const std::string& fallbackName) {
	auto definition = this->buildPlaylistDefinition (playlistJson, fallbackName);
	if (!definition) {
	    return;
	}

	definition->settings.place = place;

	for (auto& preset : definition->presets) {
	    if (preset.name.empty ()) {
		continue;
	    }

	    if (const auto* saved = findSavedPreset (savedPresets, preset.file, preset.name)) {
		preset.values = *saved;
	    }

	    if (!preset.values.has_value ()) {
		sLog.error (
		    "Playlist ", definition->name, ": preset '", preset.name, "' of ", preset.file, " not found"
		);
	    }
	}

	this->registerPlaylist (std::move (*definition));
    };

    if (general) {
	if (const auto playlists = general->optional ("playlists")) {
	    for (const auto& playlist : *playlists) {
		try {
		    addPlaylist (playlist, playlist.optional<std::string> ("name", ""));
		} catch (const std::exception& e) {
		    sLog.error ("Failed parsing playlist: ", e.what ());
		}
	    }
	}
    }

    if (const auto wallpaperConfig = steamUser->optional ("wallpaperconfig")) {
	if (const auto selected = wallpaperConfig->optional ("selectedwallpapers")) {
	    for (const auto& entry : selected->items ()) {
		const auto playlist = entry.value ().optional ("playlist");

		if (!playlist.has_value ()) {
		    continue;
		}

		try {
		    addPlaylist (*playlist, entry.key ());
		} catch (const std::exception& e) {
		    sLog.error ("Failed parsing playlist for ", entry.key (), ": ", e.what ());
		}
	    }
	}
    }
}

const ApplicationContext::PlaylistDefinition& ApplicationContext::getPlaylistFromConfig (const std::string& name) {
    if (!this->m_loadedConfigPlaylists) {
	this->loadPlaylistsFromConfig ();
    }

    const auto cur = this->m_configPlaylists.find (name);

    if (cur == this->m_configPlaylists.end ()) {
	std::string available;

	for (auto it = this->m_configPlaylists.begin (); it != this->m_configPlaylists.end (); ++it) {
	    available += it->first;
	    if (std::next (it) != this->m_configPlaylists.end ()) {
		available += ", ";
	    }
	}

	const std::string availableText = available.empty () ? "" : std::string (". Available: ") + available;

	sLog.exception ("Playlist not found in config.json: ", name, availableText);
	throw std::runtime_error ("Playlist not found: " + name);
    }

    return cur->second;
}

ApplicationContext::ApplicationContext (int argc, char* argv[]) : m_argc (argc), m_argv (argv) { }

const ApplicationContext::SplitScreen* ApplicationContext::findSplitScreen (const std::string& screenOrSlot) const {
    const auto screen = screenOrSlot.substr (0, screenOrSlot.rfind ('#'));

    for (const auto& split : this->settings.general.splitScreens) {
	if (split.screen == screen) {
	    return &split;
	}
    }

    return nullptr;
}

bool ApplicationContext::isScreenRequested (const std::string& name) const {
    if (this->settings.general.screenBackgrounds.contains (name) || this->findSplitScreen (name) != nullptr) {
	return true;
    }

    return std::ranges::any_of (this->settings.general.spanGroups, [&name] (const auto& spanGroup) {
	return std::ranges::find (spanGroup.screens, name) != spanGroup.screens.end ();
    });
}

WallpaperEngine::Data::Model::WallpaperOverrides
ApplicationContext::launchOverrides (const std::string& background) const {
    const auto& general = this->settings.general;
    const auto& window = this->settings.render.window.imageAdjustments;
    const auto screen = general.screenImageAdjustments.find (background);
    const auto span = std::ranges::find_if (general.spanGroups, [&background] (const SpanGroup& group) {
	return !group.screens.empty () && "span:" + group.screens.front () == background;
    });

    return {
	.disabledObjects = general.disabledObjects,
	.enabledObjects = general.enabledObjects,
	.disabledEffects = general.disabledEffects,
	.enabledEffects = general.enabledEffects,
	.properties = general.properties,
	.audioSensitivity = general.audioSensitivity,
	.soundVolume = general.soundVolume,
	.imageAdjustments = span != general.spanGroups.end () ? span->imageAdjustments.over (window)
	    : screen != general.screenImageAdjustments.end () ? screen->second.over (window)
							      : window,
	.videoSegments = this->settings.render.videoSegments,
    };
}

std::vector<std::string> ApplicationContext::describeRequestedScreens () const {
    std::vector<std::string> lines;

    for (const auto& screen : this->settings.general.screenBackgrounds | std::views::keys) {
	if (screen.find ('#') == std::string::npos && !screen.starts_with ("span:")) {
	    lines.push_back (screen);
	}
    }

    for (const auto& split : this->settings.general.splitScreens) {
	lines.push_back (split.screen + " (split into " + std::to_string (split.slots.size ()) + ")");
    }

    for (const auto& spanGroup : this->settings.general.spanGroups) {
	for (const auto& screen : spanGroup.screens) {
	    lines.push_back (screen + " (span group)");
	}
    }

    return lines;
}

namespace {
// both audio input options read a plain decimal number: an optional sign, no blanks, no hex, "inf" or "nan"; one too
// big (or too small) for the type is still a number and clamps like any other
std::optional<double> parseDecimal (const std::string& value) {
    const char* position = value.c_str ();
    double number = 0.0;

    if (!WallpaperEngine::Data::Utils::readDecimalNumber (position, number) || *position != '\0') {
	return std::nullopt;
    }

    return number;
}
}

std::optional<int> ApplicationContext::parseAudioInputVolume (const std::string& value) {
    const auto number = parseDecimal (value);

    if (!number.has_value () || value.find_first_of (".eE") != std::string::npos) {
	return std::nullopt;
    }

    return static_cast<int> (std::clamp (*number, 0.0, 100.0));
}

std::optional<float> ApplicationContext::parseAudioInputThreshold (const std::string& value) {
    const auto number = parseDecimal (value);

    if (!number.has_value ()) {
	return std::nullopt;
    }

    return static_cast<float> (std::clamp (*number, 0.0, static_cast<double> (std::numeric_limits<float>::max ())));
}

std::optional<ApplicationContext::HRTF_MODE> ApplicationContext::parseHrtfMode (const std::string& value) {
    if (value == "auto") {
	return HRTF_AUTO;
    }

    if (value == "on") {
	return HRTF_ON;
    }

    if (value == "off") {
	return HRTF_OFF;
    }

    return std::nullopt;
}

void ApplicationContext::applyParsedSettings () {
    if (this->settings.general.onlyListAudioInputs) {
	return;
    }

    if (this->settings.general.defaultBackground.empty ()) {
	throw std::runtime_error ("At least one background ID must be specified");
    }

    this->settings.audio.volume = std::max (0, std::min (this->settings.audio.volume, 128));
    if (this->settings.audio.ambientVolume.has_value ()) {
	this->settings.audio.ambientVolume = std::max (0, std::min (*this->settings.audio.ambientVolume, 128));
    }
    this->settings.render.maximumFPS = std::max (1, this->settings.render.maximumFPS);
    this->settings.screenshot.delay
	= std::max<uint32_t> (0, std::min<uint32_t> (this->settings.screenshot.delay, 5000));

    // std::cout directly, in case logging is disabled, so this is still visible
    std::stringbuf buffer;
    std::ostream bufferStream (&buffer);

    bufferStream << "Running with: ";

    for (int i = 0; i < this->m_argc; i++) {
	bufferStream << this->m_argv[i];
	bufferStream << " ";
    }

    if (!isHelperProcess (this->m_argc, this->m_argv, this->settings.general.webHost)) {
	std::cout << buffer.str () << std::endl;
    }

    this->validateAssets ();
    this->validateScreenshot ();

    this->state.general.keepRunning = true;
    this->state.audio.enabled = this->settings.audio.enabled;
    this->state.audio.volume = this->settings.audio.volume;
    this->state.mouse.enabled = this->settings.mouse.enabled;

#if DEMOMODE
    sLog.error ("WARNING: RUNNING IN DEMO MODE WILL STOP WALLPAPERS AFTER 5 SECONDS SO VIDEO CAN BE RECORDED");
    this->settings.render.maximumFPS = 30;
    this->settings.screenshot.take = false;
    this->settings.render.pauseOnFullscreen = false;
#endif
}

int ApplicationContext::getArgc () const { return this->m_argc; }

char** ApplicationContext::getArgv () const { return this->m_argv; }

std::filesystem::path ApplicationContext::translateBackground (const std::string& bgIdOrPath) {
    if (bgIdOrPath.find ('/') == std::string::npos) {
	return Steam::FileSystem::workshopDirectory (WORKSHOP_APP_ID, bgIdOrPath);
    }

    return bgIdOrPath;
}

void ApplicationContext::validateAssets () {
    if (!this->settings.general.assets.empty ()) {
	if (!isHelperProcess (this->m_argc, this->m_argv, this->settings.general.webHost)) {
	    sLog.out (
		"Using wallpaper engine's assets at ", this->settings.general.assets, " based on --assets-dir parameter"
	    );
	}
    } else {
	try {
	    this->settings.general.assets = Steam::FileSystem::appDirectory (APP_DIRECTORY, "assets");
	} catch (std::runtime_error&) {
	    this->settings.general.assets = std::filesystem::canonical ("/proc/self/exe").parent_path () / "assets";
	}
    }

    // WE's install keeps its interface strings next to the assets (property labels like ui_browse_properties_...)
    Data::Parsers::Localization::setInterfaceStrings (
	(std::filesystem::path (this->settings.general.assets) / ".." / "locale").lexically_normal ()
    );
}

void ApplicationContext::validateScreenshot () const {
    if (!this->settings.screenshot.take) {
	if (this->settings.screenshot.sequence || this->settings.screenshot.repeat
	    || this->settings.screenshot.count > 0 || !this->settings.screenshot.mailbox.empty ()
	    || this->settings.screenshot.dmabufFd >= 0) {
	    sLog.error (
		"--screenshot-sequence, --screenshot-repeat, --screenshot-count, --screenshot-mailbox and "
		"--screenshot-dmabuf-fd only work together with --screenshot"
	    );
	}

	return;
    }

    if (!this->settings.screenshot.path.has_extension ()) {
	sLog.exception ("Cannot determine screenshot format");
    }

    const std::string extension = this->settings.screenshot.path.extension ();

    if (extension != ".bmp" && extension != ".png" && extension != ".jpeg" && extension != ".jpg") {
	sLog.exception ("Cannot determine screenshot format, unknown extension ", extension);
    }

    if (this->settings.screenshot.dmabufFd >= 0
	&& (!this->settings.screenshot.repeat || this->settings.screenshot.sequence)) {
	sLog.exception ("--screenshot-dmabuf-fd needs --screenshot-repeat (and no --screenshot-sequence)");
    }

    if (!this->settings.screenshot.mailbox.empty ()
	&& (!this->settings.screenshot.repeat || this->settings.screenshot.sequence)) {
	sLog.exception ("--screenshot-mailbox needs --screenshot-repeat (and no --screenshot-sequence)");
    }

    if (this->settings.screenshot.sequence && !screenshotPatternValid (this->settings.screenshot.path.string ())) {
	sLog.exception (
	    "--screenshot-sequence needs a path with exactly one integer conversion such as frame_%06d.bmp"
	);
    }
}

bool WallpaperEngine::Application::screenshotPatternValid (const std::string& pattern) {
    size_t conversions = 0;

    for (size_t at = 0; at < pattern.size (); at++) {
	if (pattern[at] != '%') {
	    continue;
	}

	size_t end = at + 1;

	if (end < pattern.size () && pattern[end] == '0') {
	    end++;
	}

	while (end < pattern.size () && pattern[end] >= '0' && pattern[end] <= '9') {
	    end++;
	}

	if (end >= pattern.size () || pattern[end] != 'd' || end - at > 4) {
	    return false;
	}

	conversions++;
	at = end;
    }

    return conversions == 1;
}

std::string WallpaperEngine::Application::screenshotPatternPath (const std::string& pattern, const uint32_t number) {
    const size_t at = pattern.find ('%');

    if (at == std::string::npos) {
	return pattern;
    }

    size_t end = at + 1;
    const bool zeroPad = end < pattern.size () && pattern[end] == '0';

    if (zeroPad) {
	end++;
    }

    size_t width = 0;

    while (end < pattern.size () && pattern[end] >= '0' && pattern[end] <= '9') {
	width = width * 10 + static_cast<size_t> (pattern[end] - '0');
	end++;
    }

    std::string digits = std::to_string (number);

    if (digits.size () < width) {
	digits.insert (0, width - digits.size (), zeroPad ? '0' : ' ');
    }

    return pattern.substr (0, at) + digits + pattern.substr (end + 1);
}
