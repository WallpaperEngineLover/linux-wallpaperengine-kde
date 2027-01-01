#include <catch2/catch_test_macros.hpp>

#include <algorithm>

#include "WallpaperEngine/Editor/VideoExport.h"

using namespace WallpaperEngine::Editor::VideoExport;

TEST_CASE ("the export formats are the original's twelve", "[editor]") {
    CHECK (formats ().size () == 12);
    REQUIRE (findFormat ("mp4_h264") != nullptr);
    CHECK (findFormat ("mp4_h264")->extension == "mp4");
    CHECK (findFormat ("ffmpeg_gif")->extension == "gif");
    CHECK (findFormat ("png")->extension == "png");
    CHECK (findFormat ("avi")->external == false);
    CHECK (findFormat ("ffmpeg_avi_yuv420")->external);
    CHECK (findFormat ("flv") == nullptr);
}

TEST_CASE ("frame counts follow duration, frame rate and blend time", "[editor]") {
    Settings settings;

    settings.fps = 30;
    settings.duration = 5.0;
    settings.blend = 1.0;
    CHECK (frameCount (settings) == 150);
    CHECK (blendFrameCount (settings) == 30);

    settings.blend = 0.0;
    CHECK (blendFrameCount (settings) == 0);

    settings.duration = 0.04;
    settings.fps = 25;
    CHECK (frameCount (settings) == 1);

    // a blend can never be longer than the video
    settings.duration = 2.0;
    settings.blend = 2.0;
    settings.fps = 10;
    CHECK (blendFrameCount (settings) == 20);
}

TEST_CASE ("export settings that cannot work are told why", "[editor]") {
    Settings settings;

    CHECK (problem (settings).empty ());

    settings.format = "flv";
    CHECK (problem (settings) == "Unable to encode video format.");

    settings = {};
    settings.width = 4;
    CHECK_FALSE (problem (settings).empty ());

    settings = {};
    settings.fps = 0;
    CHECK_FALSE (problem (settings).empty ());

    settings = {};
    settings.duration = 4.0;
    settings.blend = 5.0;
    CHECK_FALSE (problem (settings).empty ());

    settings = {};
    settings.width = 16384;
    settings.height = 16384;
    settings.duration = 600.0;
    CHECK (problem (settings).find ("disk space") != std::string::npos);
}

TEST_CASE ("an encoder is picked from the ones ffmpeg lists", "[editor]") {
    const auto available = parseEncoderList (
	"Encoders:\n V..... = Video\n ------\n"
	" V....D libx264              libx264 H.264 / AVC (codec h264)\n"
	" V....D mpeg4                MPEG-4 part 2\n"
	" A....D aac                  AAC\n"
	" V.S... gif                  GIF (Graphics Interchange Format)\n"
    );

    CHECK (available.count ("libx264") == 1);
    CHECK (available.count ("mpeg4") == 1);
    CHECK (available.count ("aac") == 0);
    CHECK (pickEncoder ("mp4_h264", available) == "libx264");
    CHECK (pickEncoder ("avi", available) == "mpeg4");
    CHECK (pickEncoder ("ffmpeg_mp4_h265", available).empty ());
    CHECK (pickEncoder ("ffmpeg_gif", available) == "gif");
    CHECK (pickEncoder ("mp4_h264", { "mpeg4" }) == "mpeg4");
}

TEST_CASE ("the ffmpeg command line of a format", "[editor]") {
    Settings settings;

    settings.fps = 24;
    settings.bitrate = 5000000;

    const auto args = ffmpegArguments (settings, "libx264", "/t/frame_%06d.bmp", 120, "/o/out.mp4");

    REQUIRE_FALSE (args.empty ());
    CHECK (args.back () == "/o/out.mp4");

    const auto has
	= [&] (const std::string& text) { return std::find (args.begin (), args.end (), text) != args.end (); };

    CHECK (has ("/t/frame_%06d.bmp"));
    CHECK (has ("libx264"));
    CHECK (has ("5000000"));
    CHECK (has ("24"));
    CHECK (has ("120"));
    CHECK (has ("+faststart"));
    CHECK (has ("yuv420p"));

    settings.format = "ffmpeg_avi_raw";
    const auto raw = ffmpegArguments (settings, "rawvideo", "/t/f_%06d.bmp", 10, "/o/out.avi");

    CHECK (std::find (raw.begin (), raw.end (), "bgr24") != raw.end ());
    CHECK (std::find (raw.begin (), raw.end (), "-b:v") == raw.end ());

    settings.format = "ffmpeg_gif";
    const auto gif = ffmpegArguments (settings, "gif", "/t/f_%06d.bmp", 10, "/o/out.gif");

    CHECK (std::find (gif.begin (), gif.end (), "-loop") != gif.end ());

    settings.format = "png";
    CHECK (ffmpegArguments (settings, "png", "/t/f_%06d.bmp", 10, "/o/").empty ());
    settings.format = "mp4_h264";
    CHECK (ffmpegArguments (settings, "", "/t/f_%06d.bmp", 10, "/o/out.mp4").empty ());
}

TEST_CASE ("the blend fades the frame after the end into the first frames", "[editor]") {
    CHECK (blendWeight (0, 30) == 0.0);
    CHECK (blendWeight (15, 30) == 0.5);
    CHECK (blendWeight (30, 30) == 1.0);
    CHECK (blendWeight (3, 0) == 1.0);

    const uint8_t after[4] = { 0, 100, 200, 255 };
    const uint8_t early[4] = { 100, 100, 0, 255 };
    uint8_t out[4];

    // at weight 0 the picture is the one after the end, so the video continues from its last frame
    mixSamples (after, early, out, 4, 0.0);
    CHECK (out[0] == 0);
    CHECK (out[2] == 200);

    mixSamples (after, early, out, 4, 1.0);
    CHECK (out[0] == 100);
    CHECK (out[2] == 0);

    mixSamples (after, early, out, 4, 0.5);
    CHECK (out[0] == 50);
    CHECK (out[1] == 100);
    CHECK (out[2] == 100);
    CHECK (out[3] == 255);
}

TEST_CASE ("a picture with an odd side is cut for 4:2:0", "[editor]") {
    Settings settings;
    const auto cut = [&settings] {
	const auto args = ffmpegArguments (settings, "libx264", "/t/f_%06d.bmp", 10, "/o/out.mp4");

	return std::find (args.begin (), args.end (), "-vf") != args.end ();
    };

    CHECK_FALSE (cut ());
    settings.height = 1079;
    CHECK (cut ());
}
