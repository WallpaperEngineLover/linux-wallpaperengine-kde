#include <catch2/catch_test_macros.hpp>

#include <sstream>
#include <string>

#include "WallpaperEngine/Application/HotswapRequest.h"

using namespace WallpaperEngine::Application;

namespace {
HotswapRequest parse (const std::string& text) {
    std::istringstream file (text);

    return parseHotswapRequest (file);
}
}

TEST_CASE ("A control file with nothing in it asks for nothing", "[hotswap]") {
    CHECK (parse ("").empty ());
    CHECK (parse ("\n  \n\t\n").empty ());
    CHECK (parse ("screen=DP-1\n").empty ());
    CHECK (parse ("screen=DP-1\n").screen == "DP-1");
    CHECK (parse ("screen=\n").screen == std::nullopt);
}

TEST_CASE ("The first line without a key is the path, path= overrides it", "[hotswap]") {
    CHECK (parse ("/a/b\n/c/d\n").path == "/a/b");
    CHECK (parse ("/a/b\npath=/c/d\n").path == "/c/d");
    CHECK (parse ("  path =  /x y  \n").path == "/x y");
    CHECK_FALSE (parse ("/a/b\n").empty ());
}

TEST_CASE ("Layer and effect lines replace the lists", "[hotswap]") {
    auto request = parse ("layers=1\n");

    CHECK (request.layersProvided);
    CHECK (request.disabledObjects.empty ());
    CHECK_FALSE (request.empty ());

    request = parse ("disable-object=12\ndisable-object=Sun\nenable-object=7\n");
    CHECK (request.layersProvided);
    CHECK (request.disabledObjects == std::vector<std::string> { "12", "Sun" });
    CHECK (request.enabledObjects == std::vector<std::string> { "7" });

    request = parse ("effects=1\n");
    CHECK (request.effectsProvided);
    CHECK_FALSE (request.empty ());

    request = parse ("disable-effect=3\nenable-effect=4\nenable-effect=5\n");
    CHECK (request.effectsProvided);
    CHECK (request.disabledEffects == std::vector<std::string> { "3" });
    CHECK (request.enabledEffects == std::vector<std::string> { "4", "5" });
}

TEST_CASE ("Switch keys take on, off, 1, 0, true and false", "[hotswap]") {
    CHECK (parse ("disable-animations=on\n").disableAnimations == true);
    CHECK (parse ("disable-animations=0\n").disableAnimations == false);
    CHECK (parse ("lock-pause=true\n").lockPause == true);
    CHECK (parse ("lock-pause=false\n").lockPause == false);
    CHECK (parse ("expand-canvas=1\n").expandCanvas == true);
    CHECK (parse ("expand-canvas=off\n").expandCanvas == false);
    CHECK (parse ("repair-assets=on\n").repairAssets == true);
    CHECK (parse ("repair-assets=off\n").repairAssets == false);

    CHECK_FALSE (parse ("lock-pause=toggle\n").lockPause.has_value ());
    CHECK (parse ("lock-pause=on\nlock-pause=maybe\n").lockPause == true);
    CHECK (parse ("expand-canvas=bogus\n").empty ());
}

TEST_CASE ("Pause, play, mute, unmute and next", "[hotswap]") {
    CHECK (parse ("pause=on\n").pause == Switch::On);
    CHECK (parse ("pause=off\n").pause == Switch::Off);
    CHECK (parse ("pause=toggle\n").pause == Switch::Toggle);
    CHECK_FALSE (parse ("pause=sideways\n").pause.has_value ());
    CHECK (parse ("pause=on\nplay=1\n").pause == Switch::Off);
    CHECK (parse ("play=anything\n").pause == Switch::Off);

    CHECK (parse ("mute=on\n").mute == Switch::On);
    CHECK (parse ("mute=toggle\n").mute == Switch::Toggle);
    CHECK (parse ("mute=on\nunmute=1\n").mute == Switch::Off);

    CHECK (parse ("next=1\n").next);
    CHECK (parse ("next=on\n").next);
    CHECK_FALSE (parse ("next=0\n").next);
    CHECK_FALSE (parse ("next=toggle\n").next);
    CHECK_FALSE (parse ("next=1\nnext=off\n").next);
    CHECK_FALSE (parse ("next=1\n").empty ());
}

TEST_CASE ("Numbers: volume and fps", "[hotswap]") {
    CHECK (parse ("volume=64\n").volume == 64);
    CHECK (parse ("volume=-5\n").volume == -5);
    CHECK_FALSE (parse ("volume=loud\n").volume.has_value ());
    CHECK (parse ("volume=10\nvolume=oops\n").volume == 10);
    CHECK (parse ("fps=30\n").fps == 30);
    CHECK_FALSE (parse ("fps=\n").fps.has_value ());
    CHECK (parse ("fps=x\n").empty ());
}

TEST_CASE ("Plain text keys are kept as written", "[hotswap]") {
    const auto request = parse (
	"fps-battery=15\nidle-pause=300\nxray=on\nscaling=fill\nzoom=1.5\noffset=0.1,0.2\nalignment=top\n"
	"corner-color=#102030\nspeed=2\nvideo-start=0:10\nvideo-end=1:00\nvideo-segments=0:10-0:20\nvideo-seek=0:15\n"
	"hwdec=vaapi\nhrtf=on\naudio-input=alsa_input\naudio-input-volume=75\naudio-input-threshold=3\n"
	"transition=fade\ntransition-duration=700\naudio-screen=DP-2\nambient-volume=40\n"
    );

    CHECK (request.batteryFps == "15");
    CHECK (request.idlePause == "300");
    CHECK (request.xray == "on");
    CHECK (request.scaling == "fill");
    CHECK (request.zoom == "1.5");
    CHECK (request.offset == "0.1,0.2");
    CHECK (request.alignment == "top");
    CHECK (request.cornerColor == "#102030");
    CHECK (request.speed == "2");
    CHECK (request.videoStart == "0:10");
    CHECK (request.videoEnd == "1:00");
    CHECK (request.videoSegments == "0:10-0:20");
    CHECK (request.videoSeek == "0:15");
    CHECK (request.hwdec == "vaapi");
    CHECK (request.hrtf == "on");
    CHECK (request.audioInput == "alsa_input");
    CHECK (request.audioInputVolume == "75");
    CHECK (request.audioInputThreshold == "3");
    CHECK (request.transition == "fade");
    CHECK (request.transitionDuration == "700");
    CHECK (request.audioScreen == "DP-2");
    CHECK (request.ambientVolume == "40");
    CHECK_FALSE (request.empty ());
}

TEST_CASE ("Every plain key alone makes a request", "[hotswap]") {
    for (const char* key : { "fps-battery",
			     "idle-pause",
			     "xray",
			     "scaling",
			     "zoom",
			     "offset",
			     "alignment",
			     "corner-color",
			     "speed",
			     "video-start",
			     "video-end",
			     "video-segments",
			     "video-seek",
			     "hwdec",
			     "hrtf",
			     "audio-input",
			     "audio-input-volume",
			     "audio-input-threshold",
			     "transition",
			     "transition-duration",
			     "audio-screen",
			     "ambient-volume" }) {
	INFO (key);
	CHECK_FALSE (parse (std::string (key) + "=1\n").empty ());
    }
}

TEST_CASE ("Disable parallax allows toggle", "[hotswap]") {
    CHECK (parse ("disable-parallax=on\n").disableParallax == Switch::On);
    CHECK (parse ("disable-parallax=off\n").disableParallax == Switch::Off);
    CHECK (parse ("disable-parallax=toggle\n").disableParallax == Switch::Toggle);
    CHECK_FALSE (parse ("disable-parallax=x\n").disableParallax.has_value ());
}

TEST_CASE ("Image adjustment keys", "[hotswap]") {
    auto request = parse ("image-filter=Sepia\n");

    CHECK (request.imageAdjustmentsProvided);
    CHECK (request.imageAdjustments.filter == "Sepia");
    CHECK (parse ("image-filter=none\n").imageAdjustments.filter == "");

    request = parse ("color-options=on\nflip=1\n");
    CHECK (request.imageAdjustmentsProvided);
    CHECK (request.imageAdjustments.colorEnabled == true);
    CHECK (request.imageAdjustments.flipHorizontal == true);
    CHECK (parse ("flip=off\n").imageAdjustments.flipHorizontal == false);
    CHECK_FALSE (parse ("flip=bogus\n").imageAdjustmentsProvided);
    CHECK_FALSE (parse ("color-options=toggle\n").imageAdjustmentsProvided);

    request = parse ("image-filter-strength=40\nbrightness=55\ncontrast=60\nsaturation=45\nhue=10\n");
    CHECK (request.imageAdjustmentsProvided);
    CHECK (request.imageAdjustments.filterStrength == 40.0f);
    CHECK (request.imageAdjustments.brightness == 55.0f);
    CHECK (request.imageAdjustments.contrast == 60.0f);
    CHECK (request.imageAdjustments.saturation == 45.0f);
    CHECK (request.imageAdjustments.hue == 10.0f);

    CHECK (parse ("brightness=500\n").imageAdjustments.brightness == 100.0f);
    CHECK (parse ("brightness=-5\n").imageAdjustments.brightness == 0.0f);
    CHECK_FALSE (parse ("brightness=nan\n").imageAdjustmentsProvided);
    CHECK_FALSE (parse ("hue=abc\n").imageAdjustmentsProvided);
}

TEST_CASE ("Maps: property, audio-sensitivity and sound-volume", "[hotswap]") {
    auto request = parse ("property=color=1 0 0\nproperty=speed=2\nproperty=color=0 1 0\n");

    CHECK (request.propertiesProvided);
    CHECK (request.properties.size () == 2);
    CHECK (request.properties["color"] == "0 1 0");
    CHECK (request.properties["speed"] == "2");
    CHECK_FALSE (request.empty ());

    request = parse ("property=novalue\n");
    CHECK_FALSE (request.propertiesProvided);
    CHECK (request.empty ());

    request = parse ("audio-sensitivity=12=1.5\naudio-sensitivity=*=0.5\n");
    CHECK (request.audioSensitivityProvided);
    CHECK (request.audioSensitivity["12"] == "1.5");
    CHECK (request.audioSensitivity["*"] == "0.5");
    CHECK_FALSE (parse ("audio-sensitivity=nothing\n").audioSensitivityProvided);

    request = parse ("sound-volume=Rain=70\n");
    CHECK (request.soundVolumeProvided);
    CHECK (request.soundVolume["Rain"] == "70");
    CHECK_FALSE (parse ("sound-volume=Rain\n").soundVolumeProvided);
}

TEST_CASE ("An unknown key is ignored and does not make a request", "[hotswap]") {
    CHECK (parse ("frobnicate=1\n").empty ());
    CHECK (parse ("frobnicate=1\nvolume=5\n").volume == 5);
}

TEST_CASE ("window-size is a request of its own", "[hotswap]") {
    CHECK (parse ("window-size=1920x1080\n").windowSize == "1920x1080");
    CHECK_FALSE (parse ("window-size=1920x1080\n").empty ());
    CHECK (parse ("window-size=\n").windowSize == "");
}

TEST_CASE ("the timeline key takes a second, a start to play from or off", "[hotswap]") {
    using WallpaperEngine::Application::applyTimelinePreview;

    CHECK (parse ("timeline=1.5\n").timeline == "1.5");

    for (const char* good : { "0", "1.5", "play:0.25", "off" }) {
	CAPTURE (good);
	CHECK (applyTimelinePreview (good));
    }

    for (const char* bad : { "", "play:", "-1", "1s", "nan", "inf", "stop" }) {
	CAPTURE (bad);
	CHECK_FALSE (applyTimelinePreview (bad));
    }

    applyTimelinePreview ("off");
}
