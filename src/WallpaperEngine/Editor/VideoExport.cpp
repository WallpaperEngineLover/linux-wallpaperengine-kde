#include "VideoExport.h"

#include <algorithm>
#include <cmath>
#include <sstream>

namespace WallpaperEngine::Editor::VideoExport {
const std::vector<Format>& formats () {
    static const std::vector<Format> list = {
	{ "mp4_h264", "MP4 (h.264)", "mp4", false, { "libx264", "libopenh264", "h264_nvenc", "h264_qsv", "mpeg4" } },
	{ "wmv_3", "WMV", "wmv", false, { "wmv2", "wmv1" } },
	{ "avi", "AVI", "avi", false, { "mpeg4", "msmpeg4v3", "mjpeg" } },
	{ "png", "PNG Sequence", "png", false },
	{ "ffmpeg_mp4_h264",
	  "FFmpeg MP4 h.264 (external)",
	  "mp4",
	  true,
	  { "libx264", "libopenh264", "h264_nvenc", "h264_qsv", "mpeg4" } },
	{ "ffmpeg_mp4_h265", "FFmpeg MP4 h.265 (external)", "mp4", true, { "libx265", "hevc_nvenc", "hevc_qsv" } },
	{ "ffmpeg_mp4_vp8", "FFmpeg WEBM VP8 (external)", "webm", true, { "libvpx" } },
	{ "ffmpeg_mp4_vp9", "FFmpeg WEBM VP9 (external)", "webm", true, { "libvpx-vp9" } },
	{ "ffmpeg_gif", "FFmpeg GIF (external)", "gif", true, { "gif" } },
	{ "ffmpeg_avi_raw", "FFmpeg AVI RGB24 (external)", "avi", true, { "rawvideo" }, "bgr24" },
	{ "ffmpeg_avi_yuv422", "FFmpeg AVI YUV 4:2:2 (external)", "avi", true, { "rawvideo" }, "yuv422p" },
	{ "ffmpeg_avi_yuv420", "FFmpeg AVI YUV 4:2:0 (external)", "avi", true, { "rawvideo" }, "yuv420p" },
    };

    return list;
}

const Format* findFormat (const std::string& value) {
    for (const Format& format : formats ()) {
	if (format.value == value) {
	    return &format;
	}
    }

    return nullptr;
}

int frameCount (const Settings& settings) {
    return std::max (1, static_cast<int> (std::lround (settings.duration * settings.fps)));
}

int blendFrameCount (const Settings& settings) {
    if (settings.blend <= 0.0) {
	return 0;
    }

    // a blend longer than the video itself has nothing to fade into
    return std::min (frameCount (settings), static_cast<int> (std::lround (settings.blend * settings.fps)));
}

std::string problem (const Settings& settings) {
    if (findFormat (settings.format) == nullptr) {
	return "Unable to encode video format.";
    }

    if (settings.width < 16 || settings.height < 16 || settings.width > 16384 || settings.height > 16384) {
	return "The picture size has to be between 16 and 16384 pixels.";
    }

    if (settings.fps < 1 || settings.fps > 240) {
	return "The frame rate has to be between 1 and 240.";
    }

    if (!(settings.duration >= 0.05) || settings.duration > 3600.0) {
	return "The duration has to be between 0.05 seconds and an hour.";
    }

    if (settings.blend < 0.0 || settings.blend > settings.duration) {
	return "The blend time cannot be longer than the video.";
    }

    if (settings.bitrate < 1000) {
	return "The bitrate is too low.";
    }

    // the frames wait on disk as 24 bit bitmaps until they are encoded
    const double bytes = static_cast<double> (settings.width) * settings.height * 3.0
	* (frameCount (settings) + blendFrameCount (settings));

    if (bytes > 64.0e9) {
	return "The frames would need more than 64 GB of disk space.";
    }

    return {};
}

std::vector<std::string> encoderCandidates (const std::string& format) {
    const Format* known = findFormat (format);

    return known != nullptr ? known->encoders : std::vector<std::string> {};
}

std::string pickEncoder (const std::string& format, const std::set<std::string>& available) {
    for (const std::string& name : encoderCandidates (format)) {
	if (available.count (name) > 0) {
	    return name;
	}
    }

    return {};
}

std::set<std::string> parseEncoderList (const std::string& text) {
    std::set<std::string> names;
    std::istringstream lines (text);
    std::string line;

    while (std::getline (lines, line)) {
	// " V....D libx264              libx264 H.264 ..." : flags, then the name
	if (line.size () < 9 || line[0] != ' ' || line[1] != 'V') {
	    continue;
	}

	std::istringstream words (line);
	std::string flags;
	std::string name;

	words >> flags >> name;

	if (!name.empty () && name != "=") {
	    names.insert (name);
	}
    }

    return names;
}

std::vector<std::string> ffmpegArguments (
    const Settings& settings, const std::string& encoder, const std::string& frames, int count,
    const std::string& output
) {
    const Format* format = findFormat (settings.format);

    if (format == nullptr || format->value == "png" || encoder.empty ()) {
	return {};
    }

    std::vector<std::string> args { "-y",
				    "-hide_banner",
				    "-loglevel",
				    "error",
				    "-framerate",
				    std::to_string (settings.fps),
				    "-start_number",
				    "0",
				    "-i",
				    frames,
				    "-frames:v",
				    std::to_string (count) };
    const std::string bitrate = std::to_string (settings.bitrate);

    if (format->value == "ffmpeg_gif") {
	args.insert (
	    args.end (),
	    { "-vf", "split[a][b];[a]palettegen=stats_mode=diff[p];[b][p]paletteuse=dither=bayer:bayer_scale=5",
	      "-loop", "0" }
	);
    } else if (!format->rawPixelFormat.empty ()) {
	args.insert (args.end (), { "-c:v", "rawvideo", "-pix_fmt", format->rawPixelFormat });
    } else {
	args.insert (args.end (), { "-c:v", encoder, "-b:v", bitrate });

	// encoders that take a pixel format only in a few of them: players want 4:2:0
	if (encoder != "mjpeg") {
	    args.insert (args.end (), { "-pix_fmt", "yuv420p" });
	} else {
	    args.insert (args.end (), { "-pix_fmt", "yuvj420p" });
	}

	if (format->extension == "mp4") {
	    args.insert (args.end (), { "-movflags", "+faststart" });

	    // h.264 and h.265 refuse 4:2:0 pictures with an odd side
	    if (settings.width % 2 != 0 || settings.height % 2 != 0) {
		args.insert (args.end (), { "-vf", "crop=trunc(iw/2)*2:trunc(ih/2)*2" });
	    }
	}

	if (encoder == "libvpx" || encoder == "libvpx-vp9") {
	    args.insert (args.end (), { "-deadline", "good", "-cpu-used", "2" });
	}
    }

    args.push_back (output);

    return args;
}

double blendWeight (int i, int total) {
    if (total <= 0) {
	return 1.0;
    }

    return std::clamp (static_cast<double> (i) / total, 0.0, 1.0);
}

void mixSamples (const uint8_t* a, const uint8_t* b, uint8_t* out, size_t count, double t) {
    const double early = std::clamp (t, 0.0, 1.0);

    for (size_t i = 0; i < count; i++) {
	out[i] = static_cast<uint8_t> (std::lround (a[i] * (1.0 - early) + b[i] * early));
    }
}
}
