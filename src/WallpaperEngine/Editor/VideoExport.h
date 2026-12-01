#pragma once

#include <cstddef>
#include <cstdint>
#include <set>
#include <string>
#include <vector>

namespace WallpaperEngine::Editor::VideoExport {
// What the original's Export window asks for (editorexportmodal): a format, the picture size, frames per second,
// bitrate, the length in seconds and a blend time that makes the end run into the start.
struct Settings {
    std::string format = "mp4_h264";
    int width = 1920;
    int height = 1080;
    int fps = 30;
    int bitrate = 8000000;
    double duration = 5.0;
    double blend = 1.0;
};

struct Format {
    std::string value;
    std::string label;
    std::string extension;
    bool external = false;
    std::vector<std::string> encoders;
    std::string rawPixelFormat;
};

const std::vector<Format>& formats ();
const Format* findFormat (const std::string& value);

int frameCount (const Settings& settings);
int blendFrameCount (const Settings& settings);
std::string problem (const Settings& settings);

std::vector<std::string> encoderCandidates (const std::string& format);
std::string pickEncoder (const std::string& format, const std::set<std::string>& available);
std::set<std::string> parseEncoderList (const std::string& text);

// The ffmpeg command line (without the program name) that turns the numbered pictures (`frames` is a printf pattern
// such as .../frame_%06d.bmp, `count` of them, starting at 0) into the file. Empty for a PNG sequence, which has no
// encoder to run.
std::vector<std::string> ffmpegArguments (
    const Settings& settings, const std::string& encoder, const std::string& frames, int count,
    const std::string& output
);

// One pixel row mixture of the blend: out = a * (1 - t) + b * t for 8 bit samples. The frame i of the finished video (i
// below the blend frame count) is the frame N + i (the picture the video would have shown after its end) fading into
// the frame i, so the last frame runs into the first without a jump.
void mixSamples (const uint8_t* a, const uint8_t* b, uint8_t* out, size_t count, double t);
double blendWeight (int i, int total);
}
