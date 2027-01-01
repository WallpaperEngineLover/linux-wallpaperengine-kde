#include "ApplicationContext.h"
#include "HotswapRequest.h"

#include "WallpaperEngine/Data/Utils/DecimalNumber.h"
#include "WallpaperEngine/Data/Utils/FiniteFloat.h"
#include "WallpaperEngine/Logging/Log.h"
#include "WallpaperEngine/Render/CFBO.h"
#include "WallpaperEngine/Render/Transition.h"
#include "WallpaperEngine/Render/Wallpapers/CVideo.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <limits>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string_view>

#include <argparse/argparse.hpp>

using WallpaperEngine::Data::Utils::parseFiniteFloat;

using namespace WallpaperEngine::Application;
using WallpaperEngine::Data::Model::ImageAdjustments;

namespace {
constexpr std::string_view SPAN_PREFIX = "span:";

template <class Settings> auto* activeSpan (Settings& settings, const std::string& lastScreen) {
    auto& groups = settings.general.spanGroups;

    return lastScreen.starts_with (SPAN_PREFIX) && !groups.empty () ? &groups.back () : nullptr;
}

int parseIntValue (const std::string& what, const std::string& value) {
    try {
	return std::stoi (value);
    } catch (const std::exception&) {
	sLog.exception ("Invalid ", what, " value: ", value);
    }
}
}

void ApplicationContext::loadSettingsFromArgv () {
    std::string lastScreen;

    argparse::ArgumentParser program ("linux-wallpaperengine", "0.0", argparse::default_arguments::help);

    auto& backgroundGroup = program.add_group ("Background options");

    this->addBackgroundArguments (backgroundGroup, lastScreen);

    auto& performanceGroup = program.add_group ("Performance options");

    this->addPerformanceArguments (performanceGroup, backgroundGroup);
    this->addAudioArguments (program);
    this->addLedArguments (program);
    this->addScreenshotArguments (program);
    this->addContentArguments (program);
    this->addConfigurationArguments (program);
    this->addDebuggingArguments (program);
    addUsageExamples (program);

    try {
	program.parse_known_args (this->m_argc, this->m_argv);

	this->applyParsedSettings ();
    } catch (const std::runtime_error& e) {
	throw std::runtime_error (
	    std::string (e.what ()) + ". Use " + std::string (this->m_argv[0]) + " --help for more information"
	);
    }
}

void ApplicationContext::addDefaultBackgroundArguments (argparse::ArgumentParser& backgroundGroup) {
    backgroundGroup.add_argument ("background id")
	.help ("The background to use as default for screens with no background specified")
	.default_value ("")
	.action ([this] (const std::string& value) -> void {
	    if (!value.empty ()) {
		this->settings.general.defaultBackground = translateBackground (value);
	    }
	});

    backgroundGroup.add_argument ("--web-host").flag ().hidden ().store_into (this->settings.general.webHost);

    backgroundGroup.add_argument ("--editor-draw").flag ().hidden ().store_into (this->settings.render.editorDraw);
    backgroundGroup.add_argument ("--editor-floor").flag ().hidden ().store_into (this->settings.render.editorFloor);

    backgroundGroup.add_argument ("--timeline").hidden ().action ([] (const std::string& value) -> void {
	if (!applyTimelinePreview (value)) {
	    sLog.exception ("Invalid --timeline value: ", value);
	}
    });

    backgroundGroup.add_argument ("--web-host-shm")
	.default_value ("")
	.hidden ()
	.store_into (this->settings.general.webHostShm);

    backgroundGroup.add_argument ("--web-host-frames")
	.default_value ("shm")
	.hidden ()
	.action ([this] (const std::string& value) -> void {
	    if (value != "shm" && value != "dmabuf") {
		sLog.exception ("Invalid --web-host-frames value: ", value);
	    }

	    this->settings.general.webHostFrames = value;
	});

    backgroundGroup.add_argument ("--web-host-socket")
	.default_value (-1)
	.hidden ()
	.action ([this] (const std::string& value) -> void {
	    this->settings.general.webHostSocket = parseIntValue ("--web-host-socket", value);
	});

    backgroundGroup.add_argument ("--web-host-width")
	.default_value (0)
	.hidden ()
	.action ([this] (const std::string& value) -> void {
	    try {
		this->settings.general.webHostWidth = static_cast<uint32_t> (std::stoul (value));
	    } catch (const std::exception&) {
		sLog.exception ("Invalid --web-host-width value: ", value);
	    }
	});

    backgroundGroup.add_argument ("--web-host-height")
	.default_value (0)
	.hidden ()
	.action ([this] (const std::string& value) -> void {
	    try {
		this->settings.general.webHostHeight = static_cast<uint32_t> (std::stoul (value));
	    } catch (const std::exception&) {
		sLog.exception ("Invalid --web-host-height value: ", value);
	    }
	});

    backgroundGroup.add_argument ("--web-host-preset")
	.hidden ()
	.action ([this] (const std::string& value) -> void {
	    const auto equals = value.find ('=');

	    if (equals != std::string::npos) {
		this->settings.general.webHostPreset[value.substr (0, equals)] = value.substr (equals + 1);
	    }
	})
	.append ();
}

void ApplicationContext::addScreenModeArguments (argparse::ArgumentParser& backgroundGroup, std::string& lastScreen) {
    auto& backgroundMode = backgroundGroup.add_mutually_exclusive_group (false);

    backgroundMode.add_argument ("-w", "--window")
	.help ("Window geometry to use for the given screen")
	.action ([this] (const std::string& value) -> void {
	    if (this->settings.render.mode == DESKTOP_BACKGROUND) {
		sLog.exception ("Cannot run in both background and window mode");
	    }
	    if (this->settings.render.mode == EXPLICIT_WINDOW) {
		sLog.exception ("Only one window at a time can be specified in explicit window mode");
	    }

	    this->settings.render.mode = EXPLICIT_WINDOW;

	    if (value.empty ()) {
		sLog.exception ("Window geometry cannot be empty");
	    }

	    const char* str = value.c_str ();
	    const char* delim1 = strchr (str, 'x');
	    const char* delim2 = delim1 ? strchr (delim1 + 1, 'x') : nullptr;
	    const char* delim3 = delim2 ? strchr (delim2 + 1, 'x') : nullptr;

	    if (delim1 == nullptr || delim2 == nullptr || delim3 == nullptr) {
		sLog.exception ("Window geometry must be in the format: XxYxWxH");
	    }

	    this->settings.render.window.geometry.x = static_cast<int> (strtol (str, nullptr, 10));
	    this->settings.render.window.geometry.y = static_cast<int> (strtol (delim1 + 1, nullptr, 10));
	    this->settings.render.window.geometry.z = static_cast<int> (strtol (delim2 + 1, nullptr, 10));
	    this->settings.render.window.geometry.w = static_cast<int> (strtol (delim3 + 1, nullptr, 10));
	})
	.append ();
    backgroundMode.add_argument ("-r", "--screen-root")
	.help ("The screen the following settings will have an effect on")
	.action ([this, &lastScreen] (const std::string& value) -> void {
	    if (this->settings.general.screenBackgrounds.find (value)
		!= this->settings.general.screenBackgrounds.end ()) {
		sLog.exception ("Cannot specify the same screen more than once: ", value);
	    }
	    for (const auto& group : this->settings.general.spanGroups) {
		if (std::find (group.screens.begin (), group.screens.end (), value) != group.screens.end ()) {
		    sLog.exception ("--screen-root: screen '", value, "' already belongs to a span group");
		}
	    }
	    if (this->findSplitScreen (value) != nullptr) {
		sLog.exception ("--screen-root: screen '", value, "' is already split with --screen-slot");
	    }
	    if (this->settings.render.mode == EXPLICIT_WINDOW) {
		sLog.exception ("Cannot run in both background and window mode");
	    }

	    this->settings.render.mode = DESKTOP_BACKGROUND;
	    lastScreen = value;
	    this->settings.general.screenBackgrounds[lastScreen] = "";
	    this->settings.general.screenScalings[lastScreen] = this->settings.render.window.scalingMode;
	    this->settings.general.screenClamps[lastScreen] = this->settings.render.window.clamp;
	})
	.append ();
}

void ApplicationContext::addScreenGroupArguments (argparse::ArgumentParser& backgroundGroup, std::string& lastScreen) {
    backgroundGroup.add_argument ("--screen-span")
	.help ("Comma-separated list of screens to span a single wallpaper across")
	.action ([this, &lastScreen] (const std::string& value) -> void {
	    if (this->settings.render.mode == EXPLICIT_WINDOW) {
		sLog.exception ("Cannot run in both background and window mode");
	    }

	    this->settings.render.mode = DESKTOP_BACKGROUND;

	    SpanGroup group;
	    std::string screen;
	    std::istringstream ss (value);

	    while (std::getline (ss, screen, ',')) {
		if (screen.empty ()) {
		    continue;
		}
		if (this->settings.general.screenBackgrounds.find (screen)
		    != this->settings.general.screenBackgrounds.end ()) {
		    sLog.exception ("--screen-span: screen '", screen, "' is already configured individually");
		}
		if (std::find (group.screens.begin (), group.screens.end (), screen) != group.screens.end ()) {
		    sLog.exception ("--screen-span: duplicate screen name '", screen, "'");
		}
		for (const auto& existing : this->settings.general.spanGroups) {
		    if (std::find (existing.screens.begin (), existing.screens.end (), screen)
			!= existing.screens.end ()) {
			sLog.exception ("--screen-span: screen '", screen, "' already belongs to another span group");
		    }
		}
		if (this->findSplitScreen (screen) != nullptr) {
		    sLog.exception ("--screen-span: screen '", screen, "' is already split with --screen-slot");
		}
		group.screens.push_back (screen);
	    }

	    if (group.screens.size () < 2) {
		sLog.exception ("--screen-span requires at least two comma-separated screen names");
	    }

	    group.scaling = this->settings.render.window.scalingMode;
	    group.clamp = this->settings.render.window.clamp;
	    group.alignment = this->settings.render.window.alignment;
	    lastScreen = std::string (SPAN_PREFIX) + group.screens.front ();
	    this->settings.general.spanGroups.push_back (std::move (group));
	    this->settings.general.screenBackgrounds[lastScreen] = "";
	})
	.append ();
    backgroundGroup.add_argument ("--screen-slot")
	.help (
	    "Adds a slot to the given screen, so several wallpapers share it side by side (top to bottom on a portrait "
	    "screen). Repeat it once per wallpaper; the following --bg, --playlist, --scaling, --clamp, --zoom, etc. "
	    "apply to the slot just added. The slot is called <screen>#<n> (counting from 1) for --audio-screen and "
	    "the control file's screen= line"
	)
	.action ([this, &lastScreen] (const std::string& value) -> void {
	    if (this->settings.render.mode == EXPLICIT_WINDOW) {
		sLog.exception ("Cannot run in both background and window mode");
	    }
	    if (value.empty () || value.find ('#') != std::string::npos || value.starts_with (SPAN_PREFIX)) {
		sLog.exception ("--screen-slot: invalid screen name '", value, "'");
	    }
	    if (this->settings.general.screenBackgrounds.contains (value)) {
		sLog.exception ("--screen-slot: screen '", value, "' is already configured with --screen-root");
	    }
	    for (const auto& group : this->settings.general.spanGroups) {
		if (std::find (group.screens.begin (), group.screens.end (), value) != group.screens.end ()) {
		    sLog.exception ("--screen-slot: screen '", value, "' already belongs to a span group");
		}
	    }

	    this->settings.render.mode = DESKTOP_BACKGROUND;

	    auto& splits = this->settings.general.splitScreens;
	    auto split = std::find_if (splits.begin (), splits.end (), [&value] (const SplitScreen& existing) {
		return existing.screen == value;
	    });

	    if (split == splits.end ()) {
		split = splits.insert (splits.end (), SplitScreen { .screen = value });
	    }

	    lastScreen = value + "#" + std::to_string (split->slots.size () + 1);
	    split->slots.push_back (lastScreen);
	    this->settings.general.screenBackgrounds[lastScreen] = "";
	    this->settings.general.screenScalings[lastScreen] = this->settings.render.window.scalingMode;
	    this->settings.general.screenClamps[lastScreen] = this->settings.render.window.clamp;
	})
	.append ();
    backgroundGroup.add_argument ("--split-layout")
	.help (
	    "How the slots of the previous --screen-slot's screen share it: aspect (default, sized from each "
	    "wallpaper's aspect ratio and stretched to fill the screen), equal (same size slots) or center (each "
	    "wallpaper's own aspect ratio, centered, with bars around them when they don't fill the screen)"
	)
	.choices ("aspect", "equal", "center")
	.action ([this, &lastScreen] (const std::string& value) -> void {
	    const auto hash = lastScreen.rfind ('#');
	    auto& splits = this->settings.general.splitScreens;
	    const auto split = std::find_if (splits.begin (), splits.end (), [&] (const SplitScreen& existing) {
		return hash != std::string::npos && existing.screen == lastScreen.substr (0, hash);
	    });

	    if (split == splits.end ()) {
		sLog.exception ("--split-layout has to follow a --screen-slot");
	    }

	    split->layout = value == "equal" ? SplitScreen::LAYOUT_EQUAL
		: value == "center"          ? SplitScreen::LAYOUT_CENTER
					     : SplitScreen::LAYOUT_ASPECT;
	})
	.append ();
}

void ApplicationContext::addBackgroundSelectionArguments (
    argparse::ArgumentParser& backgroundGroup, std::string& lastScreen
) {
    backgroundGroup.add_argument ("-b", "--bg")
	.help ("After --screen-root, --screen-span or --screen-slot, specifies the background to use")
	.action ([this, &lastScreen] (const std::string& value) -> void {
	    const auto background = translateBackground (value);

	    if (!lastScreen.empty ()) {
		this->settings.general.screenBackgrounds[lastScreen] = background;
	    }

	    this->settings.general.defaultBackground = background;
	    if (auto* span = activeSpan (this->settings, lastScreen)) {
		span->background = background;
	    }
	})
	.append ();
    backgroundGroup.add_argument ("--playlist")
	.help (
	    "Uses a playlist from wallpaper engine's config.json. If used after --screen-root it is applied to that "
	    "screen, otherwise it is used in window mode."
	)
	.action ([this, &lastScreen] (const std::string& value) -> void {
	    auto playlist = this->getPlaylistFromConfig (value);

	    // WE shows nothing while the list for the time is empty, here the other list fills in
	    if (playlist.settings.dayNight.has_value ()) {
		const auto& settings = *playlist.settings.dayNight;
		const bool dark
		    = settings.source == DayNightSettings::Source::Theme && desktopPrefersDark ().value_or (false);
		const bool night = isNightNow (settings, playlist.settings.place, dark);

		if (!playlist.selectDayNight (night)) {
		    [[maybe_unused]] const bool other = playlist.selectDayNight (!night);
		}
	    }

	    const auto first = playlist.items.empty () ? 0 : playlist.initialIndex ();

	    playlist.startIndex = first;

	    if (lastScreen.empty ()) {
		this->settings.general.defaultPlaylist = playlist;
		if (this->settings.general.defaultBackground.empty () && !playlist.items.empty ()) {
		    this->settings.general.defaultBackground = playlist.items[first];
		}
	    } else {
		this->settings.general.screenPlaylists[lastScreen] = playlist;
		if (!playlist.items.empty ()) {
		    this->settings.general.screenBackgrounds[lastScreen] = playlist.items[first];

		    if (auto* span = activeSpan (this->settings, lastScreen)) {
			span->background = playlist.items[first];
		    }
		}

		if (this->settings.general.defaultBackground.empty () && !playlist.items.empty ()) {
		    this->settings.general.defaultBackground = playlist.items[first];
		}
	    }
	})
	.append ();
}

namespace {
template <class Settings, class Map, class Field, class Window, class Value>
void placeValue (
    Settings& settings, const std::string& lastScreen, Map& perScreen, Field spanField, Window& windowTarget,
    const Value& value
) {
    if (settings.render.mode != ApplicationContext::DESKTOP_BACKGROUND) {
	windowTarget = value;
	return;
    }

    perScreen[lastScreen] = value;

    if (auto* span = activeSpan (settings, lastScreen)) {
	span->*spanField = value;
    }
}

float parseFloatValue (const std::string& what, const std::string& value) {
    try {
	return parseFiniteFloat (value);
    } catch (const std::exception&) {
	sLog.exception ("Invalid ", what, " value: ", value);
    }
}

TextureFlags parseClampMode (const std::string& value) {
    if (value == "clamp") {
	return TextureFlags_ClampUVs;
    }

    if (value == "border") {
	return TextureFlags_ClampUVsBorder;
    }

    if (value == "repeat") {
	return TextureFlags_NoFlags;
    }

    sLog.exception ("Invalid clamp mode: ", value);
}

glm::vec2 parseOffsetPair (const std::string& value) {
    const auto comma = value.find (',');

    if (comma == std::string::npos) {
	sLog.exception ("Offset must be in the format: X,Y");
    }

    try {
	return { parseFiniteFloat (value.substr (0, comma)), parseFiniteFloat (value.substr (comma + 1)) };
    } catch (const std::exception&) {
	sLog.exception ("Invalid offset value: ", value);
    }
}

template <class Settings> void applyRenderScale (Settings& settings, const std::string& lastScreen, const float scale) {
    auto& scales = settings.general.screenRenderScales;

    if (auto* span = activeSpan (settings, lastScreen)) {
	for (const auto& screen : span->screens) {
	    scales[screen] = scale;
	}
    } else if (const auto hash = lastScreen.rfind ('#'); hash != std::string::npos) {
	scales[lastScreen.substr (0, hash)] = scale;
    } else {
	scales[lastScreen] = scale;
    }
}
}

void ApplicationContext::addPlacementArguments (argparse::ArgumentParser& backgroundGroup, std::string& lastScreen) {
    backgroundGroup.add_argument ("--scaling")
	.help (
	    "Scaling mode to use when rendering the background, this applies to the previous --window, --screen-root, "
	    "or --screen-span output, or the default background if no other background is specified"
	)
	.choices ("stretch", "fit", "fill", "center", "free", "default")
	.action ([this, &lastScreen] (const std::string& value) -> void {
	    const auto parsed = WallpaperEngine::Render::WallpaperState::parseScalingMode (value);

	    if (!parsed.has_value ()) {
		sLog.exception ("Invalid scaling mode: ", value);
	    }

	    placeValue (
		this->settings, lastScreen, this->settings.general.screenScalings, &SpanGroup::scaling,
		this->settings.render.window.scalingMode, *parsed
	    );
	})
	.append ();
    backgroundGroup.add_argument ("--clamp")
	.help (
	    "Clamp mode to use when rendering the background, this applies to the previous --window, --screen-root, "
	    "or --screen-span output, or the default background if no other background is specified"
	)
	.choices ("clamp", "border", "repeat")
	.action ([this, &lastScreen] (const std::string& value) -> void {
	    placeValue (
		this->settings, lastScreen, this->settings.general.screenClamps, &SpanGroup::clamp,
		this->settings.render.window.clamp, parseClampMode (value)
	    );
	})
	.append ();

    backgroundGroup.add_argument ("--zoom")
	.help (
	    "Manual zoom factor layered on top of --scaling (e.g. 1.5 zooms in 50%, 0.5 zooms out to half size), "
	    "this applies to the previous --window, --screen-root, or --screen-span output, or the default "
	    "background if no other background is specified"
	)
	.action ([this, &lastScreen] (const std::string& value) -> void {
	    placeValue (
		this->settings, lastScreen, this->settings.general.screenZooms, &SpanGroup::zoom,
		this->settings.render.window.zoom, parseFloatValue ("zoom", value)
	    );
	})
	.append ();

    backgroundGroup.add_argument ("--render-scale")
	.help (
	    "Renders the output below its native size, between 0.1 and 1 (0.5 draws a quarter of the pixels), and lets "
	    "the compositor scale it up. Wayland only, needs wp_viewporter. Meant for secondary or very large "
	    "outputs; this applies to the previous --screen-root output, every screen of the previous --screen-span "
	    "group or the screen of the previous --screen-slot"
	)
	.action ([this, &lastScreen] (const std::string& value) -> void {
	    const float scale = parseFloatValue ("render scale", value);

	    if (scale < 0.1f || scale > 1.0f) {
		sLog.exception ("--render-scale must be between 0.1 and 1, got ", value);
	    }

	    if (lastScreen.empty () || this->settings.render.mode != DESKTOP_BACKGROUND) {
		sLog.error ("--render-scale only applies after a --screen-root or --screen-span, ignoring it");
		return;
	    }

	    applyRenderScale (this->settings, lastScreen, scale);
	})
	.append ();

    backgroundGroup.add_argument ("--offset")
	.help (
	    "Re-centers the visible crop window a cropping scaling mode (e.g. --scaling fill) or --zoom produces, "
	    "as \"X,Y\" with each axis in [-1, 1] (0,0 is centered/default, e.g. -1,0 shows as much of the left "
	    "edge as the crop allows, 0,1 shows as much of the top edge as the crop allows). Has no visible "
	    "effect where nothing is being cropped. This applies to the previous --window, --screen-root, or "
	    "--screen-span output, or the default background if no other background is specified"
	)
	// "-1,0" would otherwise look like another option to argparse
	.allow_optional_like_value ()
	.action ([this, &lastScreen] (const std::string& value) -> void {
	    placeValue (
		this->settings, lastScreen, this->settings.general.screenOffsets, &SpanGroup::offset,
		this->settings.render.window.offset, parseOffsetPair (value)
	    );
	})
	.append ();
}

void ApplicationContext::addAlignmentArguments (argparse::ArgumentParser& backgroundGroup, std::string& lastScreen) {
    // WE's alignment settings in its own units
    const auto addAlignmentArgument = [this, &backgroundGroup, &lastScreen] (
					  const char* name, const char* help, const float maximum,
					  float WallpaperEngine::Render::WallpaperState::Alignment::* field
				      ) {
	backgroundGroup.add_argument (name)
	    .help (help)
	    .action ([this, &lastScreen, name, maximum, field] (const std::string& value) -> void {
		float parsed = parseFloatValue (name, value);

		if (parsed < 0.0f || parsed > maximum) {
		    sLog.exception (name, " must be between 0 and ", maximum, ": ", value);
		}

		parsed = WallpaperEngine::Render::WallpaperState::alignmentFraction (parsed);

		if (this->settings.render.mode == DESKTOP_BACKGROUND) {
		    auto& alignment = this->settings.general.screenAlignments
					  .try_emplace (lastScreen, this->settings.render.window.alignment)
					  .first->second;
		    alignment.*field = parsed;

		    if (auto* span = activeSpan (this->settings, lastScreen)) {
			span->alignment.*field = parsed;
		    }
		} else {
		    this->settings.render.window.alignment.*field = parsed;
		}
	    })
	    .append ();
    };

    addAlignmentArgument (
	"--alignment-position",
	"Wallpaper Engine's alignment position, 0-100 (default 50): where --scaling fill/default crops (0 keeps the "
	"right or top edge) and --scaling fit places the letterboxed wallpaper (0 = left or top). This applies to the "
	"previous --window, --screen-root, or --screen-span output, or the default background",
	100.0f, &WallpaperEngine::Render::WallpaperState::Alignment::position
    );
    addAlignmentArgument (
	"--alignment-x",
	"Wallpaper Engine's horizontal alignment for --scaling center and free, 0-100 (default 50, 0 = left). This "
	"applies to the previous --window, --screen-root, or --screen-span output, or the default background",
	100.0f, &WallpaperEngine::Render::WallpaperState::Alignment::x
    );
    addAlignmentArgument (
	"--alignment-y",
	"Wallpaper Engine's vertical alignment for --scaling center and free, 0-100 (default 50, 0 = top). This "
	"applies to the previous --window, --screen-root, or --screen-span output, or the default background",
	100.0f, &WallpaperEngine::Render::WallpaperState::Alignment::y
    );
    addAlignmentArgument (
	"--alignment-zoom",
	"Wallpaper Engine's zoom for --scaling free, 0-200 (default 100 = native size, higher zooms in). This applies "
	"to the previous --window, --screen-root, or --screen-span output, or the default background",
	200.0f, &WallpaperEngine::Render::WallpaperState::Alignment::zoom
    );

    backgroundGroup.add_argument ("--corner-color")
	.help (
	    "Color to show outside the wallpaper's bounds (Center/Fit letterboxing, zoomed-out scaling) when "
	    "--clamp is border, as a hex RGB or RGBA value (e.g. \"000000\" or \"#1a1a1aff\"). Default: opaque "
	    "black, for a picture wallpaper its project's scheme color like Wallpaper Engine. This applies to the "
	    "previous --window, --screen-root, or --screen-span output, or the "
	    "default background if no other background is specified"
	)
	.action ([this, &lastScreen] (const std::string& value) -> void {
	    const auto color = WallpaperEngine::Render::CFBO::parseColor (value);

	    if (!color.has_value ()) {
		sLog.exception ("Invalid corner color: ", value);
	    }

	    placeValue (
		this->settings, lastScreen, this->settings.general.screenCornerColors, &SpanGroup::cornerColor,
		this->settings.render.window.cornerColor, *color
	    );
	})
	.append ();
}

void ApplicationContext::addImageArguments (argparse::ArgumentParser& backgroundGroup, std::string& lastScreen) {
    const auto updateImageAdjustments = [this, &lastScreen] (const std::function<void (ImageAdjustments&)>& update) {
	if (this->settings.render.mode == DESKTOP_BACKGROUND) {
	    update (this->settings.general.screenImageAdjustments[lastScreen]);
	    if (auto* span = activeSpan (this->settings, lastScreen)) {
		update (span->imageAdjustments);
	    }
	} else {
	    update (this->settings.render.window.imageAdjustments);
	}
    };
    const auto parseSlider = [] (const std::string& name, const std::string& value) -> float {
	const float result = parseFloatValue (name, value);

	if (result < 0.0f || result > 100.0f) {
	    sLog.exception (name, " must be between 0 and 100: ", value);
	}

	return result;
    };

    backgroundGroup.add_argument ("--image-filter")
	.help (
	    "Applies one of Wallpaper Engine's image filters (a color lookup table from the assets' materials/lut "
	    "folder, e.g. \"lutx32_amber\" or \"k23_b\"), \"none\" removes it. Scene and video wallpapers only. "
	    "This applies to the previous --window, --screen-root, or --screen-span output, or the default "
	    "background if no other background is specified"
	)
	.action ([updateImageAdjustments] (const std::string& value) -> void {
	    updateImageAdjustments ([&value] (ImageAdjustments& adjustments) {
		adjustments.filter = value == "none" ? "" : value;
	    });
	})
	.append ();

    backgroundGroup.add_argument ("--image-filter-strength")
	.help ("How strongly --image-filter applies, 0-100. Default: 100")
	.action ([updateImageAdjustments, parseSlider] (const std::string& value) -> void {
	    const float strength = parseSlider ("image filter strength", value);

	    updateImageAdjustments ([strength] (ImageAdjustments& adjustments) {
		adjustments.filterStrength = strength;
	    });
	})
	.append ();

    for (const auto& [option, name] : std::initializer_list<std::pair<const char*, const char*>> {
	     { "--brightness", "brightness" },
	     { "--contrast", "contrast" },
	     { "--saturation", "saturation" },
	     { "--hue", "hue" },
	 }) {
	backgroundGroup.add_argument (option)
	    .help (
		std::string ("Wallpaper Engine's ") + name
		+ " color option, 0-100 with 50 leaving the image unchanged. Scene and video wallpapers only"
	    )
	    .action ([updateImageAdjustments, parseSlider, name] (const std::string& value) -> void {
		const float amount = parseSlider (name, value);
		const std::string_view which = name;

		updateImageAdjustments ([amount, which] (ImageAdjustments& adjustments) {
		    adjustments.colorEnabled = true;

		    if (which == "brightness") {
			adjustments.brightness = amount;
		    } else if (which == "contrast") {
			adjustments.contrast = amount;
		    } else if (which == "saturation") {
			adjustments.saturation = amount;
		    } else {
			adjustments.hue = amount;
		    }
		});
	    })
	    .append ();
    }

    backgroundGroup.add_argument ("--color-options")
	.help (
	    "Turns Wallpaper Engine's color options (--brightness and friends, or the ones a preset carries) on or "
	    "off. Giving any of them turns them on"
	)
	.choices ("on", "off")
	.action ([updateImageAdjustments] (const std::string& value) -> void {
	    updateImageAdjustments ([&value] (ImageAdjustments& adjustments) {
		adjustments.colorEnabled = value == "on";
	    });
	})
	.append ();

    backgroundGroup.add_argument ("--flip")
	.help (
	    "Mirrors the wallpaper horizontally (Wallpaper Engine's \"Flip\" option), \"on\" or \"off\". Scene and "
	    "video wallpapers only"
	)
	.choices ("on", "off")
	.action ([updateImageAdjustments] (const std::string& value) -> void {
	    updateImageAdjustments ([&value] (ImageAdjustments& adjustments) {
		adjustments.flipHorizontal = value == "on";
	    });
	})
	.append ();
}

void ApplicationContext::addDisplayArguments (argparse::ArgumentParser& backgroundGroup) {
    backgroundGroup.add_argument ("--hdr")
	.help (
	    "Wayland-only: sends HDR (PQ, BT.2020) to monitors running in HDR mode and plays HDR videos in HDR, "
	    "like Wallpaper Engine's \"HDR display\" setting. Needs a compositor with the color management "
	    "protocol (wp_color_manager_v1, recent KDE Plasma); other monitors keep getting the usual SDR image"
	)
	.flag ()
	.store_into (this->settings.render.hdr);

    backgroundGroup.add_argument ("--layer")
	.help (
	    "Wayland-only: which wlr-layer-shell layer to anchor the wallpaper to "
	    "(auto, background, bottom, top, overlay). Default: auto, which is bottom, except on COSMIC where it is "
	    "background: cosmic-files draws the desktop's icons on the bottom layer, above a wallpaper there (the "
	    "wallpaper then gets no pointer input, pass bottom to get it back and lose the icons). On KDE 'background' "
	    "shares a layer with "
	    "plasmashell's desktop window, which covers the wallpaper whenever it maps after it (e.g. at login). "
	    "Use 'background' on niri to pair with the `place-within-backdrop` layer-rule, "
	    "otherwise the wallpaper will be cloned to every workspace in the overview."
	)
	.choices ("auto", "background", "bottom", "top", "overlay")
	.default_value (std::string ("auto"))
	.action ([this] (const std::string& value) -> void {
	    this->settings.render.wayland.layerAuto = value == "auto";

	    if (value == "auto" || value == "bottom") {
		this->settings.render.wayland.layer = WAYLAND_LAYER_BOTTOM;
	    } else if (value == "background") {
		this->settings.render.wayland.layer = WAYLAND_LAYER_BACKGROUND;
	    } else if (value == "top") {
		this->settings.render.wayland.layer = WAYLAND_LAYER_TOP;
	    } else if (value == "overlay") {
		this->settings.render.wayland.layer = WAYLAND_LAYER_OVERLAY;
	    } else {
		sLog.exception ("Invalid wlr-layer-shell layer: ", value);
	    }
	});
}

void ApplicationContext::addPowerArguments (argparse::ArgumentParser& performanceGroup) {
    performanceGroup.add_argument ("-f", "--fps")
	.help ("Limits the FPS to the given number, useful to keep battery consumption low")
	.default_value (60)
	.store_into (this->settings.render.maximumFPS);

    performanceGroup.add_argument ("--fps-battery")
	.help (
	    "FPS limit while the computer runs on battery (UPower, else /sys/class/power_supply), 0 pauses. Control "
	    "file: fps-battery=<fps|off>"
	)
	.action ([this] (const std::string& value) -> void {
	    const int fps = parseIntValue ("--fps-battery", value);

	    if (fps < 0) {
		sLog.exception ("--fps-battery can't be negative");
	    }

	    this->settings.render.batteryFPS = fps;
	});

    performanceGroup.add_argument ("--pause-on-battery")
	.help ("Pauses the background while the computer runs on battery, same as --fps-battery 0")
	.flag ()
	.action ([this] (const std::string& value) -> void { this->settings.render.batteryFPS = 0; });

    performanceGroup.add_argument ("--idle-pause")
	.help (
	    "Pauses the background after this many minutes without keyboard or mouse input (0 = never). Uses "
	    "ext-idle-notify-v1 on Wayland, the X11 screen saver extension or GNOME's idle monitor; inhibitors such as "
	    "a playing video keep it running. Control file: idle-pause=<minutes>"
	)
	.action ([this] (const std::string& value) -> void {
	    const int minutes = parseIntValue ("--idle-pause", value);

	    if (minutes < 0) {
		sLog.exception ("--idle-pause can't be negative");
	    }

	    this->settings.render.idlePauseMinutes = minutes;
	});

    performanceGroup.add_argument ("--no-lock-pause")
	.help (
	    "Keeps rendering while the session is locked. By default the background pauses while logind's LockedHint "
	    "is set or a screen saver (org.freedesktop.ScreenSaver, GNOME, Cinnamon, MATE) reports itself active. "
	    "Control file: lock-pause=on|off"
	)
	.flag ()
	.action ([this] (const std::string& value) -> void { this->settings.render.pauseOnLock = false; });
}

void ApplicationContext::addPlaybackArguments (argparse::ArgumentParser& performanceGroup) {
    performanceGroup.add_argument ("--speed")
	.help (
	    "Global playback speed multiplier for animations, particles and effects (e.g. 0.5 for half speed, "
	    "2.0 for double speed). Useful to calm down backgrounds with overly fast particle effects"
	)
	.action ([this] (const std::string& value) -> void {
	    const float speed = parseFloatValue ("speed", value);

	    if (speed <= 0.0f) {
		sLog.exception ("--speed must be a positive number");
	    }

	    if (speed < MIN_PLAYBACK_SPEED) {
		sLog.out ("--speed ", value, " is below the minimum, using ", MIN_PLAYBACK_SPEED);
	    }

	    this->settings.render.playbackSpeed = std::max (speed, MIN_PLAYBACK_SPEED);
	});

    performanceGroup.add_argument ("--hwdec")
	.help (
	    "Hardware video decoding backend handed to mpv for video wallpapers and video textures: auto (default), "
	    "no, vaapi, vaapi-copy, nvdec, nvdec-copy, cuda, vulkan or any other mpv --hwdec value. Try no or a -copy "
	    "variant if videos crash, stay black or fall back to software decoding. Control file: hwdec=<backend>"
	)
	.action ([this] (const std::string& value) -> void {
	    if (!WallpaperEngine::VideoPlayback::MPV::GLPlayer::isValidHwdec (value)) {
		sLog.exception ("Invalid --hwdec value: ", value);
	    }

	    this->settings.render.hwdec = value;
	});

    performanceGroup.add_argument ("--web-frames")
	.help (
	    "How web wallpapers hand their frames to the engine: auto (default), shm (the browser reads every frame "
	    "back "
	    "to shared memory) or dmabuf (the browser's GPU buffers are shared and copied on the GPU, on Wayland and "
	    "X11). auto picks dmabuf where it works and falls back to shm"
	)
	.action ([this] (const std::string& value) -> void {
	    if (value != "auto" && value != "shm" && value != "dmabuf") {
		sLog.exception ("Invalid --web-frames value: ", value, " (auto, shm or dmabuf)");
	    }

	    this->settings.render.webFrames = value;
	});

    performanceGroup.add_argument ("--frame-limiter")
	.help (
	    "How the FPS limit paces frames: budget (default, like Wallpaper Engine: a one second budget shared by the "
	    "frames of that second, so a long frame or a short sleep is made up by the next ones) or fixed (every "
	    "frame "
	    "sleeps 1/fps minus its own work, frames come out perfectly even). Only changes the timing of things that "
	    "count whole frames, like rope trails"
	)
	.action ([this] (const std::string& value) -> void {
	    if (value != "budget" && value != "fixed") {
		sLog.exception ("Invalid --frame-limiter value: ", value, " (budget or fixed)");
	    }

	    this->settings.render.frameLimiter = value;
	});

    performanceGroup.add_argument ("--jpeg-decoder")
	.help (
	    "Which decoder reads JPEG pictures: original (default, IJG libjpeg like Wallpaper Engine, the same "
	    "pixels as on Windows) or fast (stb_image, about twice as fast; most pixels come out the same or a few "
	    "levels off, thin colored edges can differ more). Pictures the chosen one cannot read go to the other"
	)
	.action ([this] (const std::string& value) -> void {
	    if (value != "original" && value != "fast") {
		sLog.exception ("Invalid --jpeg-decoder value: ", value, " (original or fast)");
	    }

	    this->settings.render.jpegDecoder = value;
	});
}

void ApplicationContext::addTransitionArguments (argparse::ArgumentParser& performanceGroup) {
    performanceGroup.add_argument ("--transition")
	.help (
	    "Animation when the wallpaper changes (playlist, hotswap to another wallpaper): none (default), fade, "
	    "slide-left, slide-right (the old picture moves away), wipe-left, wipe-right (the old picture is erased "
	    "from "
	    "the right or the left edge) or zoom (the old picture grows and fades). Wallpaper Engine's own 27 are "
	    "we-<name> "
	    "or we-<id>: we-fade (0), we-mosaic, we-diffuse, we-slide-horizontal, we-slide-vertical, "
	    "we-fade-horizontal, "
	    "we-fade-vertical, we-cloud-blend, we-burnt-paper, we-circular-blend, we-zipper, we-door, we-lines, "
	    "we-zoom, "
	    "we-drip-vertical, we-pixelate, we-bricks, we-paint, we-fade-to-black, we-twister, we-black-hole, we-crt, "
	    "we-radial-wipe, we-glass-shatter, we-bullets, we-ice, we-boilover (26), or we-random (one of them per "
	    "switch). A playlist's own transition "
	    "setting "
	    "(true, a number, \"random\" with a pool) picks among them. Control file: transition=<kind>"
	)
	.action ([this] (const std::string& value) -> void {
	    if (!WallpaperEngine::Render::parseTransition (value).has_value ()) {
		sLog.exception (
		    "Invalid --transition value: ", value,
		    " (none, fade, slide-left, slide-right, wipe-left, wipe-right, zoom or we-<name>, see --help)"
		);
	    }

	    this->settings.render.transition = value;
	    this->settings.render.transitionChosen = true;
	});

    performanceGroup.add_argument ("--transition-duration")
	.help (
	    "How long --transition takes in milliseconds (100 to 5000, default 600). Control file: "
	    "transition-duration=<ms>"
	)
	.action ([this] (const std::string& value) -> void {
	    const int ms = parseIntValue ("--transition-duration", value);

	    this->settings.render.transitionMs = std::clamp (
		ms, WallpaperEngine::Render::TRANSITION_MIN_MS, WallpaperEngine::Render::TRANSITION_MAX_MS
	    );
	    this->settings.render.transitionMsChosen = true;
	});
}

void ApplicationContext::addPauseArguments (
    argparse::ArgumentParser& performanceGroup, argparse::ArgumentParser& backgroundGroup
) {
    performanceGroup.add_argument ("--no-fullscreen-pause")
	.help ("Prevents the background pausing when an app is fullscreen")
	.flag ()
	.action ([this] (const std::string& value) -> void { this->settings.render.pauseOnFullscreen = false; });

    performanceGroup.add_argument ("--fullscreen-pause-only-active")
	.help ("Wayland only: pause only when a fullscreen window is active (activated)")
	.flag ()
	.action ([this] (const std::string& value) -> void {
	    this->settings.render.pauseOnFullscreenOnlyWhenActive = true;
	});

    backgroundGroup.add_argument ("--window-background")
	.help (
	    "X11 only, with --window: make the window behave like the desktop background. It becomes a desktop type "
	    "window below every other window, on all workspaces, off the taskbar, never focused and transparent to "
	    "clicks. For desktops that don't show a root window wallpaper"
	)
	.flag ()
	.action ([this] (const std::string& value) -> void { this->settings.render.window.asBackground = true; });

    backgroundGroup.add_argument ("--window-normal")
	.help (
	    "With --window: a regular window with a title bar that can be moved, resized, closed and covered by other "
	    "windows, instead of the borderless window that stays on top"
	)
	.flag ()
	.action ([this] (const std::string& value) -> void { this->settings.render.window.regular = true; });

    performanceGroup.add_argument ("--pause-on-focus")
	.help (
	    "Also pause while another application has the focus (Wallpaper Engine's \"Other application focused\" "
	    "set to pause; on Wayland only the outputs it is on pause)"
	)
	.flag ()
	.action ([this] (const std::string& value) -> void { this->settings.render.pauseOnFocus = true; });

    performanceGroup.add_argument ("--pause-on-maximized")
	.help (
	    "wlroots compositors: also pause the outputs a maximized window is on (KDE, GNOME and X11 desktops always "
	    "do, like Wallpaper Engine)"
	)
	.flag ()
	.action ([this] (const std::string& value) -> void { this->settings.render.pauseOnMaximized = true; });

    performanceGroup.add_argument ("--fullscreen-pause-ignore-appid")
	.help ("Wayland only: ignore fullscreen windows whose app_id contains this value (repeatable)")
	.action ([this] (const std::string& value) -> void {
	    if (!value.empty ()) {
		this->settings.render.fullscreenPauseIgnoreAppIds.push_back (value);
	    }
	})
	.append ();
}

void ApplicationContext::addAudioArguments (argparse::ArgumentParser& program) {
    auto& audioGroup = program.add_group ("Sound settings");
    auto& audioSettingsGroup = audioGroup.add_mutually_exclusive_group (false);

    audioSettingsGroup.add_argument ("-v", "--volume")
	.help ("Volume for all the sounds in the background")
	.default_value (15)
	.store_into (this->settings.audio.volume);

    audioSettingsGroup.add_argument ("-s", "--silent")
	.help ("Mutes all the sound the wallpaper might produce")
	.flag ()
	.action ([this] (const std::string& value) -> void { this->settings.audio.enabled = false; });

    audioGroup.add_argument ("--automute")
	.help ("Mutes the wallpaper's audio when another app is playing sound")
	.flag ()
	.action ([this] (const std::string& value) -> void { this->settings.audio.automute = true; });

    audioGroup.add_argument ("--noautomute")
	.help ("Disables the automute when an app is playing sound (default)")
	.flag ()
	.action ([this] (const std::string& value) -> void { this->settings.audio.automute = false; });

    audioGroup.add_argument ("--no-audio-processing")
	.help ("Disables audio processing for backgrounds")
	.flag ()
	.action ([this] (const std::string& value) -> void { this->settings.audio.audioprocessing = false; });

    audioGroup.add_argument ("--audio-screen")
	.help (
	    "Only the background on this screen (matches --screen-root names) produces audio; every other screen "
	    "is muted regardless of its own sound. Default: no restriction, every screen can produce sound."
	)
	.action ([this] (const std::string& value) -> void {
	    if (!value.empty ()) {
		this->settings.audio.audioScreen = value;
	    }
	});

    audioGroup.add_argument ("--ambient-volume")
	.help (
	    "Separate volume (0-128) for non-video backgrounds (scene sound objects and web wallpapers), instead "
	    "of --volume; video wallpapers always keep using --volume. Web wallpapers only support mute (0) vs "
	    "unmuted (any other value), since CEF exposes no analog volume control. Default: same as --volume."
	)
	.action ([this] (const std::string& value) -> void {
	    this->settings.audio.ambientVolume = parseIntValue ("--ambient-volume", value);
	});

    audioGroup.add_argument ("--hrtf")
	.help (
	    "Headphones (HRTF) rendering of scene sound objects, like Wallpaper Engine's OpenAL: auto (default) "
	    "uses it while the default output is headphones or a headset, on and off force it. Control file: "
	    "hrtf=<mode>"
	)
	.action ([this] (const std::string& value) -> void {
	    const auto mode = parseHrtfMode (value);

	    if (!mode.has_value ()) {
		sLog.exception ("Invalid --hrtf value: ", value);
	    }

	    this->settings.audio.hrtf = *mode;
	});

    audioGroup.add_argument ("--audio-input")
	.help (
	    "What the audio visualizers listen to, like Wallpaper Engine's audio input device: a source (microphone, "
	    "line in, a monitor) by its name or description, or a sink by its name for its monitor, see "
	    "--list-audio-inputs. Default: the default output. Control file: audio-input=<source>"
	)
	.action ([this] (const std::string& value) -> void { this->settings.audio.input.device = value; });

    audioGroup.add_argument ("--audio-input-volume")
	.help (
	    "How much the audio input is amplified for the visualizers, 0 to 100, 50 leaves it as it is (Wallpaper "
	    "Engine's audioinputvolume). Control file: audio-input-volume=<n>"
	)
	.action ([this] (const std::string& value) -> void {
	    const auto volume = parseAudioInputVolume (value);

	    if (!volume.has_value ()) {
		sLog.exception ("Invalid --audio-input-volume value: ", value);
	    }

	    this->settings.audio.input.volume = *volume;
	});

    audioGroup.add_argument ("--audio-input-threshold")
	.help (
	    "Audio below this level counts as silence for the visualizers, 0 turns it off (Wallpaper Engine's "
	    "audioinputthreshold, the sample level is the value times 0.001). Control file: audio-input-threshold=<n>"
	)
	.action ([this] (const std::string& value) -> void {
	    const auto threshold = parseAudioInputThreshold (value);

	    if (!threshold.has_value ()) {
		sLog.exception ("Invalid --audio-input-threshold value: ", value);
	    }

	    this->settings.audio.input.threshold = *threshold;
	});

    audioGroup.add_argument ("--list-audio-inputs")
	.help ("List the sources --audio-input takes and exit")
	.flag ()
	.store_into (this->settings.general.onlyListAudioInputs);
}

void ApplicationContext::addLedArguments (argparse::ArgumentParser& program) {
    auto& ledGroup = program.add_group ("LED options");

    ledGroup.add_argument ("--leds")
	.help (
	    "Sends the scene's colors to the RGB devices of a running OpenRGB server (openrgb --server), like "
	    "Wallpaper Engine's LED plugin: layers marked as LED source, else the whole scene, shrunk to 80 x 10 and "
	    "read at every led's place on its device"
	)
	.flag ()
	.action ([this] (const std::string& value) -> void { this->settings.leds.enabled = true; });

    ledGroup.add_argument ("--leds-server")
	.help ("Address of the OpenRGB server, host or host:port (default 127.0.0.1:6742). Implies --leds")
	.action ([this] (const std::string& value) -> void {
	    const auto unbracketed = [] (const std::string& host) {
		return host.size () > 2 && host.starts_with ('[') && host.ends_with (']')
		    ? host.substr (1, host.size () - 2)
		    : host;
	    };
	    // "::1" has colons of its own, with a port an IPv6 address is written "[::1]:6742"
	    const bool plainAddress
		= value.starts_with ('[') ? value.ends_with (']') : std::ranges::count (value, ':') > 1;
	    const auto colon = plainAddress ? std::string::npos : value.rfind (':');

	    if (value.empty ()) {
		sLog.exception ("Invalid --leds-server value: ", value);
	    }

	    this->settings.leds.enabled = true;

	    if (colon == std::string::npos) {
		this->settings.leds.host = unbracketed (value);
		return;
	    }

	    int port = 0;

	    try {
		port = std::stoi (value.substr (colon + 1));
	    } catch (const std::exception&) {
		sLog.exception ("Invalid port in --leds-server value: ", value);
	    }

	    if (port < 1 || port > 65535 || colon == 0) {
		sLog.exception ("Invalid --leds-server value: ", value);
	    }

	    this->settings.leds.host = unbracketed (value.substr (0, colon));
	    this->settings.leds.port = static_cast<uint16_t> (port);
	});

    ledGroup.add_argument ("--leds-brightness")
	.help ("Brightness factor of the led colors in percent, 100 leaves them as they are (default 100)")
	.action ([this] (const std::string& value) -> void {
	    float percent = 0.0f;

	    try {
		percent = std::stof (value);
	    } catch (const std::exception&) {
		sLog.exception ("Invalid --leds-brightness value: ", value);
	    }

	    if (!(percent >= 0.0f && percent <= 100.0f)) {
		sLog.exception ("--leds-brightness must be between 0 and 100");
	    }

	    this->settings.leds.brightness = percent / 100.0f;
	});

    ledGroup.add_argument ("--leds-no-boost")
	.help (
	    "Does not raise every led color's strongest channel to full first (Wallpaper Engine's \"Boost LED colors\")"
	)
	.flag ()
	.action ([this] (const std::string& value) -> void { this->settings.leds.boost = false; });

    ledGroup.add_argument ("--leds-reduce-fps")
	.help ("Updates the devices 15 times a second at most instead of 30")
	.flag ()
	.action ([this] (const std::string& value) -> void { this->settings.leds.reduceFps = true; });

    ledGroup.add_argument ("--leds-no-scene")
	.help ("Scene wallpapers do not feed the devices (Wallpaper Engine's LED option \"scene\")")
	.flag ()
	.action ([this] (const std::string& value) -> void { this->settings.leds.scene = false; });

    ledGroup.add_argument ("--leds-no-video")
	.help ("Video wallpapers do not feed the devices (Wallpaper Engine's LED option \"video\")")
	.flag ()
	.action ([this] (const std::string& value) -> void { this->settings.leds.video = false; });

    ledGroup.add_argument ("--leds-monitor")
	.help (
	    "The output whose wallpaper feeds the devices, by name (Wallpaper Engine's LED option \"source monitor\"); "
	    "auto (default) takes the first wallpaper that renders"
	)
	.action ([this] (const std::string& value) -> void {
	    this->settings.leds.sourceMonitor = value == "auto" ? "" : value;
	});

    ledGroup.add_argument ("--leds-skip-device")
	.help ("Leaves the OpenRGB device of this name alone, it keeps its own lighting. Can be given several times")
	.append ()
	.action ([this] (const std::string& value) -> void { this->settings.leds.skipDevices.push_back (value); });

    ledGroup.add_argument ("--leds-off-device")
	.help ("Turns the leds of the OpenRGB device of this name off. Can be given several times")
	.append ()
	.action ([this] (const std::string& value) -> void { this->settings.leds.offDevices.push_back (value); });
}

void ApplicationContext::addScreenshotArguments (argparse::ArgumentParser& program) {
    auto& screenshotGroup = program.add_group ("Screenshot options");

    screenshotGroup.add_argument ("--screenshot")
	.help ("Takes a screenshot of the background for it's use with tools like PyWAL")
	.default_value ("")
	.action ([this] (const std::string& value) -> void {
	    this->settings.screenshot.take = true;
	    this->settings.screenshot.path = value;
	});

    screenshotGroup.add_argument ("--screenshot-delay")
	.help ("Frames to wait before taking the screenshot")
	.default_value<uint32_t> (5)
	.store_into (this->settings.screenshot.delay);

    screenshotGroup.add_argument ("--screenshot-repeat")
	.help (
	    "Keeps taking the screenshot every --screenshot-delay frames and overwrites the file each time (use .bmp, "
	    "it is the cheapest to write)"
	)
	.default_value (false)
	.implicit_value (true)
	.store_into (this->settings.screenshot.repeat);

    screenshotGroup.add_argument ("--screenshot-sequence")
	.help (
	    "Makes --screenshot a printf pattern with one integer conversion (frame_%06d.bmp): every picture gets the "
	    "next number from 0, one every --screenshot-delay frames (1 = every frame)"
	)
	.default_value (false)
	.implicit_value (true)
	.action ([this] (const std::string&) -> void {
	    this->settings.screenshot.sequence = true;
	    this->settings.screenshot.repeat = true;
	});

    screenshotGroup.add_argument ("--screenshot-count")
	.help ("With --screenshot-sequence: ends the engine after that many pictures")
	.default_value<uint32_t> (0)
	.store_into (this->settings.screenshot.count);

    screenshotGroup.add_argument ("--screenshot-mailbox")
	.help (
	    "With --screenshot-repeat: puts every picture into this memory mapped file (32 bit BGRX, three slots, see "
	    "Render/FrameMailbox.h) instead of the --screenshot file, for a tool that shows the live picture"
	)
	.default_value ("")
	.action ([this] (const std::string& value) -> void { this->settings.screenshot.mailbox = value; });

    screenshotGroup.add_argument ("--screenshot-dmabuf-fd")
	.help (
	    "With --screenshot-repeat: a connected unix socket (SOCK_SEQPACKET) descriptor inherited from the parent; "
	    "every "
	    "picture is exported on the GPU as a dma-buf and sent over it (Render/FrameDmabufExporter.h)"
	)
	.default_value<int> (-1)
	.action ([this] (const std::string& value) -> void {
	    try {
		this->settings.screenshot.dmabufFd = std::stoi (value);
	    } catch (const std::exception&) {
		this->settings.screenshot.dmabufFd = -1;
	    }
	});
}

void ApplicationContext::addContentArguments (argparse::ArgumentParser& program) {
    auto& contentGroup = program.add_group ("Content options");

    contentGroup.add_argument ("--assets-dir")
	.help ("Folder where the assets are stored")
	.default_value ("")
	.action ([this] (const std::string& value) -> void { this->settings.general.assets = value; });
}

void ApplicationContext::addVideoArguments (argparse::ArgumentParser& configurationGroup) {
    const auto parseVideoTime = [] (const char* name, const std::string& value) -> double {
	const auto seconds = WallpaperEngine::Render::Wallpapers::CVideo::parseTime (value);

	if (!seconds.has_value ()) {
	    sLog.exception ("Invalid ", name, " value (seconds, m:ss or h:mm:ss): ", value);
	}

	return *seconds;
    };

    const auto singleSegment = [this] () -> WallpaperEngine::VideoPlayback::VideoSegment& {
	auto& segments = this->settings.render.videoSegments;

	if (segments.size () != 1) {
	    segments.assign (1, {});
	}

	return segments.front ();
    };

    configurationGroup.add_argument ("--video-start")
	.help (
	    "Video wallpapers only: where the part of the video that loops starts, in seconds, m:ss or h:mm:ss (e.g. "
	    "\"3:00\"). Without --video-end it loops from here to the end of the video"
	)
	.action ([parseVideoTime, singleSegment] (const std::string& value) -> void {
	    singleSegment ().start = parseVideoTime ("--video-start", value);
	});

    configurationGroup.add_argument ("--video-end")
	.help (
	    "Video wallpapers only: where the part of the video that loops ends, in seconds, m:ss or h:mm:ss (e.g. "
	    "\"4:00\"). Without --video-start it loops from the beginning up to here"
	)
	.action ([parseVideoTime, singleSegment] (const std::string& value) -> void {
	    singleSegment ().end = parseVideoTime ("--video-end", value);
	});

    configurationGroup.add_argument ("--video-segments")
	.help (
	    "Video wallpapers only: plays just these parts one after the other and skips the rest, as a comma "
	    "separated list of start-end times in seconds, m:ss or h:mm:ss (e.g. \"2:00-3:00,4:00-5:00\"). An empty "
	    "side means the start or end of the video (\"4:00-\")"
	)
	.action ([this] (const std::string& value) -> void {
	    const auto segments = WallpaperEngine::Render::Wallpapers::CVideo::parseSegments (value);

	    if (!segments.has_value ()) {
		sLog.exception ("Invalid --video-segments value (start-end,start-end,...): ", value);
	    }

	    this->settings.render.videoSegments = *segments;
	});
}

void ApplicationContext::addSceneArguments (argparse::ArgumentParser& configurationGroup) {
    configurationGroup.add_argument ("--control-file")
	.help (
	    "File the SIGUSR1 hotswap request is read from. Give every engine its own when several run at once, "
	    "otherwise they all read the same one. Default: $XDG_RUNTIME_DIR/lwe-control, /tmp/lwe-control-<uid> "
	    "without it. prepare=<path> builds a wallpaper ahead of a switch to it"
	)
	.action ([this] (const std::string& value) -> void {
	    if (!value.empty ()) {
		this->settings.general.controlFile = value;
	    }
	});

    configurationGroup.add_argument ("--pause-file")
	.help (
	    "File holding on or off, the control file's pause as a state of its own: read at startup and again on "
	    "SIGUSR2, so changing it never replaces a control file request that has not been read yet"
	)
	.action ([this] (const std::string& value) -> void {
	    if (!value.empty ()) {
		this->settings.general.pauseFile = value;
	    }
	});

    configurationGroup.add_argument ("--no-desktop-icons")
	.help (
	    "X11 only: leave the icons of an opaque desktop window (xfdesktop, caja, pcmanfm-qt) under the wallpaper "
	    "instead of drawing them above it, the desktop's background is not touched. Same as LWE_DESKTOP_ICONS=off"
	)
	.flag ()
	.action ([] (const std::string& value) -> void { setenv ("LWE_DESKTOP_ICONS", "off", 1); });

    configurationGroup.add_argument ("--disable-particles")
	.help ("Disables particles for the backgrounds")
	.flag ()
	.action ([this] (const std::string& value) -> void { this->settings.general.disableParticles = true; });

    configurationGroup.add_argument ("--expand-canvas")
	.help (
	    "Grows a scene's render canvas so image layers that extend past the camera's projection (a tall or wide "
	    "picture the author only meant to be revealed by parallax) are shown in full instead of cropped. Layout "
	    "stays centered on the original canvas, so it only ever adds room around it. Combine with "
	    "--disable-parallax and --scaling fit to see the whole picture"
	)
	.flag ()
	.action ([this] (const std::string& value) -> void { this->settings.general.expandCanvas = true; });

    configurationGroup.add_argument ("--effect-bounds")
	.help (
	    "Lets the effect passes of a layer (shake, waterwaves, foliage sway, shimmer, ...) draw only where their "
	    "opacity mask is not zero, instead of over the whole layer buffer. The picture stays the same, big layers "
	    "with small masks cost a fraction of the GPU time. Off by default, Wallpaper Engine draws every pass over "
	    "the whole buffer"
	)
	.flag ()
	.action ([this] (const std::string& value) -> void { this->settings.general.effectBounds = true; });

    configurationGroup.add_argument ("--repair-assets")
	.help (
	    "Loads assets of broken wallpapers the way their author meant where Wallpaper Engine itself shows nothing "
	    "useful, e.g. an image whose material names its texture \"\" (WE draws its missing texture checker, this "
	    "loads materials/.tex). Off by default to match Wallpaper Engine"
	)
	.flag ()
	.action ([this] (const std::string& value) -> void { this->settings.general.repairAssets = true; });

    configurationGroup.add_argument ("--post-processing")
	.help (
	    "Wallpaper Engine's post processing quality: \"disabled\" (no bloom), \"enabled\" (default), \"ultra\" or "
	    "\"displayhdr\". With ultra, scenes that turn on both bloom and hdr render in HDR with Wallpaper Engine's "
	    "HDR bloom; displayhdr "
	    "also lets their highlights go up to an HDR output's peak brightness (with --hdr)"
	)
	.choices ("disabled", "enabled", "ultra", "displayhdr")
	.action ([this] (const std::string& value) -> void {
	    this->settings.general.postProcessingDisabled = value == "disabled";
	    this->settings.general.ultraPostProcessing = value == "ultra" || value == "displayhdr";
	    this->settings.general.displayHDR = value == "displayhdr";
	});
}

void ApplicationContext::addQualityArguments (argparse::ArgumentParser& configurationGroup) {
    configurationGroup.add_argument ("--resolution")
	.help (
	    "Wallpaper Engine's resolution setting: \"full\" (default), \"half\" or \"quarter\". Scenes render the "
	    "buffers "
	    "of their layers at half the width and height when it applies (quarter always, half only for a fixed size "
	    "scene "
	    "more than 3.9 times the output's area or a 3D scene on a small output), effects get softer"
	)
	.choices ("full", "half", "quarter")
	.action ([this] (const std::string& value) -> void {
	    this->settings.general.resolution = value == "quarter" ? 2 : value == "half" ? 1 : 0;
	});

    configurationGroup.add_argument ("--reflections")
	.help (
	    "Wallpaper Engine's reflection setting: \"on\" (default) or \"off\". Off stops refreshing the blurred copy "
	    "of "
	    "the scene that lit materials reflect (REFLECTION), so those reflections stay black, and saves the copy "
	    "and "
	    "its mip chain every frame"
	)
	.choices ("on", "off")
	.action ([this] (const std::string& value) -> void { this->settings.general.reflections = value == "on"; });

    // same names and numbers as Wallpaper Engine's quality settings
    const auto qualityLevel = [] (const std::string& value) {
	return value == "disabled" ? 0 : value == "low" ? 1 : value == "high" ? 3 : value == "ultra" ? 4 : 2;
    };

    configurationGroup.add_argument ("--volumetrics")
	.help ("Wallpaper Engine's volumetric lighting quality: disabled, low, medium (default), high or ultra")
	.choices ("disabled", "low", "medium", "high", "ultra")
	.action ([this, qualityLevel] (const std::string& value) -> void {
	    this->settings.general.volumetricsQuality = qualityLevel (value);
	});

    configurationGroup.add_argument ("--shadows")
	.help ("Wallpaper Engine's shadow quality: disabled, low, medium (default), high or ultra")
	.choices ("disabled", "low", "medium", "high", "ultra")
	.action ([this, qualityLevel] (const std::string& value) -> void {
	    this->settings.general.shadowQuality = qualityLevel (value);
	});

    configurationGroup.add_argument ("--pcss")
	.help (
	    "Wallpaper Engine 2.9's soft shadows (PCSS): shadow edges widen with the distance to what casts them, "
	    "with --shadows high or ultra and Wallpaper Engine 2.9's assets"
	)
	.flag ()
	.store_into (this->settings.general.pcss);

    configurationGroup.add_argument ("--ssao")
	.help (
	    "Wallpaper Engine 2.9's ambient occlusion: disabled (default), low, medium, high or ultra. Darkens the "
	    "ambient light of 3D models in creases, from medium up and with Wallpaper Engine 2.9's assets"
	)
	.choices ("disabled", "low", "medium", "high", "ultra")
	.action ([this, qualityLevel] (const std::string& value) -> void {
	    this->settings.general.ssaoQuality = qualityLevel (value);
	});

    configurationGroup.add_argument ("--msaa")
	.help (
	    "Wallpaper Engine's anti-aliasing setting: none (default), x2, x4 or x8. Like Wallpaper Engine it only "
	    "applies "
	    "to scenes with a 3D model object, which then draw their objects multisampled"
	)
	.choices ("none", "x2", "x4", "x8")
	.action ([this] (const std::string& value) -> void {
	    this->settings.general.msaaSamples = value == "x2" ? 2 : value == "x4" ? 4 : value == "x8" ? 8 : 0;
	});

    configurationGroup.add_argument ("--ssaa")
	.help (
	    "Supersampling for scenes: none (default), x2, x3 or x4. The scene renders at that many times the output "
	    "size per axis and is averaged down, so it costs that factor squared in GPU time and memory. Effects "
	    "measured in pixels (blur, bloom) cover the same pixels as on a screen that much bigger"
	)
	.choices ("none", "x2", "x3", "x4")
	.action ([this] (const std::string& value) -> void {
	    this->settings.general.supersampling = value == "x2" ? 2 : value == "x3" ? 3 : value == "x4" ? 4 : 1;
	});
}

void ApplicationContext::addInteractionArguments (argparse::ArgumentParser& configurationGroup) {
    configurationGroup.add_argument ("--disable-animations")
	.help (
	    "Freezes all scene animation (scripts, particles, effects and puppet meshes) at its current frame. "
	    "Control file: disable-animations=on/off"
	)
	.flag ()
	.action ([this] (const std::string& value) -> void { this->settings.render.freezeAnimations = true; });

    configurationGroup.add_argument ("--disable-mouse")
	.help ("Disables mouse interaction with the backgrounds")
	.flag ()
	.action ([this] (const std::string& value) -> void { this->settings.mouse.enabled = false; });
    configurationGroup.add_argument ("--input-file")
	.help (
	    "File a desktop shell writes the left mouse button to, as {\"leftDown\": true} refreshed while the button "
	    "is held (Wayland). For shells that cover the background surface, which then gets no pointer buttons. "
	    "A file older than 2 seconds counts as released, so a shell that died cannot leave the button pressed"
	)
	.action ([this] (const std::string& value) -> void { this->settings.mouse.inputFile = value; });
    configurationGroup.add_argument ("--disable-parallax")
	.help ("Disables parallax effect for the backgrounds")
	.flag ()
	.action ([this] (const std::string& value) -> void { this->settings.mouse.disableparallax = true; });

    configurationGroup.add_argument ("--allow-parallax-overflow")
	.help (
	    "Lets parallax push an image past its own edges, exposing black corners on layers too small for the "
	    "movement. Disabled by default, which clamps parallax displacement to each image's own size; images "
	    "whose texture tiles/repeats are always exempt from the clamp, since going past their edges is seamless"
	)
	.flag ()
	.action ([this] (const std::string& value) -> void { this->settings.mouse.clampParallaxToImageSize = false; });
}

void ApplicationContext::addObjectArguments (argparse::ArgumentParser& configurationGroup) {
    configurationGroup.add_argument ("-l", "--list-properties")
	.help ("List all the available properties and their configuration")
	.flag ()
	.store_into (this->settings.general.onlyListProperties);

    configurationGroup.add_argument ("--set-property", "--property")
	.help ("Overrides the default value of the given property")
	.action ([this] (const std::string& value) -> void {
	    const std::string::size_type equals = value.find ('=');

	    if (equals == std::string::npos) {
		this->settings.general.properties[value] = "1";
	    } else {
		this->settings.general.properties[value.substr (0, equals)] = value.substr (equals + 1);
	    }
	})
	.append ();

    configurationGroup.add_argument ("--list-objects")
	.help ("List all the objects/layers a background has, with their id, name and type")
	.flag ()
	.store_into (this->settings.general.onlyListObjects);

    configurationGroup.add_argument ("--disable-object")
	.help ("Hides an object/layer (parallax layer, clock, particles, etc), matched by id or name. Can be repeated")
	.action ([this] (const std::string& value) -> void {
	    this->settings.general.disabledObjects.push_back (value);
	})
	.append ();

    configurationGroup.add_argument ("--enable-object")
	.help (
	    "Forces an object/layer to show even if the background hides it by default, matched by id or name. "
	    "Can be repeated"
	)
	.action ([this] (const std::string& value) -> void { this->settings.general.enabledObjects.push_back (value); })
	.append ();

    configurationGroup.add_argument ("--list-effects")
	.help (
	    "List all effects (bloom, blur, glow, etc) attached to a background's objects, with their id, editor "
	    "name and category"
	)
	.flag ()
	.store_into (this->settings.general.onlyListEffects);

    configurationGroup.add_argument ("--list-fonts")
	.help (
	    "List the fonts a background's texts need that this system doesn't have (a Windows font replaced by "
	    "another "
	    "one, emoji without Segoe UI Emoji), with the font drawn instead. Fonts added to the user font folder "
	    "(LWE_FONT_DIR, default ~/.local/share/linux-wallpaperengine/fonts) count as installed"
	)
	.flag ()
	.store_into (this->settings.general.onlyListFonts);

    configurationGroup.add_argument ("--disable-effect")
	.help (
	    "Disables an object's visual effect (bloom, blur, glow, etc), matched by effect id or editor name. "
	    "Can be repeated. Control file: effects=1 plus disable-effect=<id> lines"
	)
	.action ([this] (const std::string& value) -> void {
	    this->settings.general.disabledEffects.push_back (value);
	})
	.append ();

    configurationGroup.add_argument ("--enable-effect")
	.help (
	    "Forces an effect to show even if the scene hides it by default, matched by effect id or editor name. "
	    "Can be repeated. Control file: effects=1 plus enable-effect=<id> lines"
	)
	.action ([this] (const std::string& value) -> void { this->settings.general.enabledEffects.push_back (value); })
	.append ();

    configurationGroup.add_argument ("--list-audio-objects")
	.help (
	    "List objects/properties whose script reacts to music (via engine.registerAudioBuffers), with their "
	    "current minvalue/maxvalue/frequency/smoothing"
	)
	.flag ()
	.store_into (this->settings.general.onlyListAudioObjects);
}

void ApplicationContext::addAudioObjectArguments (argparse::ArgumentParser& configurationGroup) {
    configurationGroup.add_argument ("--audio-sensitivity")
	.help (
	    "Scales how much an audio-reactive object's music-driven properties swing around their authored "
	    "midpoint, matched by id or name: 0 locks it (no pulse), 1 is the wallpaper's original behavior, "
	    ">1 exaggerates it. Use \"*\" as the id to set a default for every audio-reactive object with no "
	    "more specific match. Format: <id-or-name-or-*>=<multiplier>. Can be repeated"
	)
	.action ([this] (const std::string& value) -> void {
	    const std::string::size_type equals = value.find ('=');

	    if (equals == std::string::npos) {
		sLog.exception ("--audio-sensitivity expects <id-or-name>=<multiplier>, got '" + value + "'");
	    }

	    const std::string target = value.substr (0, equals);
	    const std::string multiplierStr = value.substr (equals + 1);

	    try {
		this->settings.general.audioSensitivity[target] = parseFiniteFloat (multiplierStr);
	    } catch (const std::exception&) {
		sLog.exception ("--audio-sensitivity: '" + multiplierStr + "' is not a valid number");
	    }
	})
	.append ();

    configurationGroup.add_argument ("--sound-volume")
	.help (
	    "Sets a Sound object's own volume (0-1), independent of the global volume - lets a wallpaper with "
	    "several alternate music tracks play only one, matched by id or name. Use \"*\" as the id to set a "
	    "default for every Sound object with no more specific match. Format: <id-or-name-or-*>=<volume>. Can "
	    "be repeated"
	)
	.action ([this] (const std::string& value) -> void {
	    const std::string::size_type equals = value.find ('=');

	    if (equals == std::string::npos) {
		sLog.exception ("--sound-volume expects <id-or-name>=<volume>, got '" + value + "'");
	    }

	    const std::string target = value.substr (0, equals);
	    const std::string volumeStr = value.substr (equals + 1);

	    try {
		this->settings.general.soundVolume[target] = parseFiniteFloat (volumeStr);
	    } catch (const std::exception&) {
		sLog.exception ("--sound-volume: '" + volumeStr + "' is not a valid number");
	    }
	})
	.append ();
}

void ApplicationContext::addDebuggingArguments (argparse::ArgumentParser& program) {
    auto& debuggingGroup = program.add_group ("Debugging options");

    debuggingGroup.add_argument ("-z", "--dump-structure")
	.help ("Dumps the structure of the backgrounds")
	.flag ()
	.store_into (this->settings.general.dumpStructure);

    debuggingGroup.add_argument ("--no-shader-cache")
	.help (
	    "Translates and links every shader from scratch instead of reusing the ones cached in "
	    "~/.cache/linux-wallpaperengine/shaders (nothing is written there either)"
	)
	.flag ()
	.store_into (this->settings.general.noShaderCache);

    debuggingGroup.add_argument ("--render-debug")
	.help (
	    "Scene render debug mode: base-only, no-solid-final, pass-log, brightness-log, no-puppet-animation, "
	    "object=<id>, "
	    "skip-object=<id>, or skip-effect=<id>. Can be repeated."
	)
	.action ([this] (const std::string& value) -> void {
	    const auto parseDebugId = [&value] (const std::string& prefix) -> std::optional<int> {
		try {
		    return std::stoi (value.substr (prefix.length ()));
		} catch (const std::invalid_argument&) {
		    sLog.exception ("Invalid numeric value for --render-debug ", value);
		} catch (const std::out_of_range&) {
		    sLog.exception ("Out-of-range numeric value for --render-debug ", value);
		}
		return std::nullopt;
	    };

	    if (value == "base-only") {
		this->settings.render.debug.baseOnly = true;
	    } else if (value == "no-solid-final") {
		this->settings.render.debug.noSolidFinal = true;
	    } else if (value == "pass-log") {
		this->settings.render.debug.passLog = true;
	    } else if (value == "brightness-log") {
		this->settings.render.debug.brightnessLog = true;
	    } else if (value == "no-puppet-animation") {
		this->settings.render.debug.noPuppetAnimation = true;
	    } else if (value.starts_with ("object=")) {
		this->settings.render.debug.objectFilter = parseDebugId ("object=");
	    } else if (value.starts_with ("skip-object=")) {
		if (const auto id = parseDebugId ("skip-object="); id.has_value ()) {
		    this->settings.render.debug.skipObjects.emplace_back (*id);
		}
	    } else if (value.starts_with ("skip-effect=")) {
		if (const auto id = parseDebugId ("skip-effect="); id.has_value ()) {
		    this->settings.render.debug.skipEffects.emplace_back (*id);
		}
	    } else {
		sLog.exception ("Invalid render debug mode: ", value);
	    }
	})
	.append ();
}

void ApplicationContext::addBackgroundArguments (argparse::ArgumentParser& backgroundGroup, std::string& lastScreen) {
    this->addDefaultBackgroundArguments (backgroundGroup);
    this->addScreenModeArguments (backgroundGroup, lastScreen);
    this->addScreenGroupArguments (backgroundGroup, lastScreen);
    this->addBackgroundSelectionArguments (backgroundGroup, lastScreen);
    this->addPlacementArguments (backgroundGroup, lastScreen);
    this->addAlignmentArguments (backgroundGroup, lastScreen);
    this->addImageArguments (backgroundGroup, lastScreen);
    this->addDisplayArguments (backgroundGroup);
}

void ApplicationContext::addPerformanceArguments (
    argparse::ArgumentParser& performanceGroup, argparse::ArgumentParser& backgroundGroup
) {
    this->addPowerArguments (performanceGroup);
    this->addPlaybackArguments (performanceGroup);
    this->addTransitionArguments (performanceGroup);
    this->addPauseArguments (performanceGroup, backgroundGroup);
}

void ApplicationContext::addConfigurationArguments (argparse::ArgumentParser& program) {
    auto& configurationGroup = program.add_group ("Wallpaper configuration options");

    this->addVideoArguments (configurationGroup);
    this->addSceneArguments (configurationGroup);
    this->addQualityArguments (configurationGroup);
    this->addInteractionArguments (configurationGroup);
    this->addObjectArguments (configurationGroup);
    this->addAudioObjectArguments (configurationGroup);
}

void ApplicationContext::addUsageExamples (argparse::ArgumentParser& program) {
    program.add_epilog (
	"Usage examples:\n"
	"  linux-wallpaperengine --screen-root HDMI-1 --bg 2317494988 --scaling fill --clamp border\n"
	"    Runs the background 2317494988 on screen HDMI-1, scaling it to fill the screen and clamping the UVs to "
	"the border\n\n"
	"  linux-wallpaperengine 2317494988\n"
	"    Previews the background 2317494988 on a window\n\n"
	"  linux-wallpaperengine --screen-root HDMI-1 --bg 2317494988 --screen-root HDMI-2 --bg 1108150151\n"
	"    Runs two backgrounds on two screens, one on HDMI-1 and the other on HDMI-2\n\n"
	"  linux-wallpaperengine --screen-root HDMI-1 --screen-root HDMI-2 2317494988\n"
	"    Runs the background 2317494988 on two screens, one on HDMI-1 and the other on HDMI-2\n\n"
	"  linux-wallpaperengine --screen-span HDMI-1,HDMI-2 --bg 2317494988 --scaling fill\n"
	"    Spans the background 2317494988 across HDMI-1 and HDMI-2 as a single stretched wallpaper\n\n"
    );
}
