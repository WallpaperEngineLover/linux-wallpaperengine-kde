#include <catch2/catch_test_macros.hpp>

#include "WallpaperEngine/Render/WallpaperState.h"
#include "WallpaperEngine/Render/Wallpapers/StillImageFrame.h"

using namespace WallpaperEngine::Render;
using namespace WallpaperEngine::Render::Wallpapers::StillImageFrame;

namespace {
std::array<float, 4> alignment (float x, float y, float zoom, float position) {
    return { WallpaperState::alignmentFraction (x), WallpaperState::alignmentFraction (y),
	     WallpaperState::alignmentFraction (zoom), WallpaperState::alignmentFraction (position) };
}
}

// the rectangles of a 480x270 picture in live WE's 1920x1058 window (probes/still_image.py, 2026-12-06)
TEST_CASE ("A picture wallpaper lands where live WE puts it") {
    SECTION ("fit with position 20: one source pixel of background on the left, seven on the right") {
	const auto p = place (1920, 1058, 480, 270, 1, alignment (50, 50, 100, 20));
	CHECK (p.source == Rect { 0, 0, 480, 270 });
	CHECK (p.destination == Rect { 3, 0, 1892, 1058 });
    }

    SECTION ("center at x 20 y 70: 20 is a hair under 0.2, so 287 and not 288") {
	const auto p = place (1920, 1058, 480, 270, 3, alignment (20, 70, 100, 50));
	CHECK (p.source == Rect { 0, 0, 480, 270 });
	CHECK (p.destination == Rect { 287, 236, 767, 506 });
    }

    SECTION ("cover crops the taller picture from the bottom and the top by position") {
	const auto p = place (1920, 1058, 480, 270, 0, alignment (50, 50, 100, 0));
	CHECK (p.destination == Rect { 0, 0, 1920, 1058 });
	CHECK (p.source.x0 == 0);
	CHECK (p.source.x1 == 480);
	CHECK (p.source.y1 == 270);
	CHECK (p.source.y0 == 5);
    }

    SECTION ("stretch takes all of it") {
	const auto p = place (1920, 1058, 480, 270, 2, alignment (50, 50, 100, 50));
	CHECK (p.source == Rect { 0, 0, 480, 270 });
	CHECK (p.destination == Rect { 0, 0, 1920, 1058 });
    }
}

TEST_CASE ("The picture scaler reads corner aligned and cuts to bytes") {
    // two pixels, 0 and 255, to four: (2 - 1) * i / 4 = 0, 0.25, 0.5, 0.75
    const std::vector<uint8_t> source { 0, 0, 0, 255, 255, 255, 255, 255 };
    std::vector<uint8_t> out (4 * 4, 0);
    scale (source.data (), 2, { 0, 0, 2, 1 }, out.data (), 4, { 0, 0, 4, 1 });

    CHECK (out[0] == 0);
    CHECK (out[4] == 63);
    CHECK (out[8] == 127);
    CHECK (out[12] == 191);
    CHECK (out[15] == 255);
}

TEST_CASE ("A picture more than twice the window is halved with a 2x2 box first") {
    // a one pixel checker averages to 127.5, which the box cuts to 127; filtering it straight would alias
    const int size = 40;
    std::vector<uint8_t> source (4 * size * size);

    for (int y = 0; y < size; y++) {
	for (int x = 0; x < size; x++) {
	    const uint8_t v = (x + y) % 2 == 0 ? 255 : 0;
	    std::fill_n (source.begin () + 4 * (x + y * size), 3, v);
	}
    }

    std::vector<uint8_t> out (4 * 5 * 5, 0);
    scale (source.data (), size, { 0, 0, size, size }, out.data (), 5, { 0, 0, 5, 5 });

    for (size_t i = 0; i < out.size (); i += 4) {
	CHECK (out[i] == 127);
	CHECK (out[i + 3] == 255);
    }
}

TEST_CASE ("The window around a fit picture is the fill colour and nothing keeps the picture's alpha") {
    const std::vector<uint8_t> picture (4 * 4 * 4, 0);
    const auto window = paint (picture, 4, 4, 16, 8, 1, alignment (50, 50, 100, 50), { 10, 20, 30 });

    CHECK (window[0] == 10);
    CHECK (window[1] == 20);
    CHECK (window[2] == 30);
    CHECK (window[3] == 255);

    const size_t middle = 4 * (8 + 16 * 4);
    CHECK (window[middle] == 0);
    CHECK (window[middle + 3] == 255);
}

// FreeImage64.dll of WE run under Wine (probes/freeimage/freeimage_oracle.c, 2026-12-06)
TEST_CASE ("A PNG's gamma is applied like WE's loader does") {
    std::vector<uint8_t> pixels { 128, 0, 255, 7 };
    auto at = pixels;
    correctGamma (at, 100000);
    CHECK (at == std::vector<uint8_t> { 186, 0, 255, 7 });

    at = pixels;
    correctGamma (at, 22000);
    CHECK (at[0] == 61);

    at = pixels;
    correctGamma (at, 45455);
    CHECK (at == pixels);
}

TEST_CASE ("A PNG's gAMA chunk counts unless an sRGB chunk is there") {
    const std::string signature ("\x89PNG\r\n\x1a\n", 8);
    const std::string gama ("\0\0\0\4gAMA\0\1\x86\xa0....", 16);
    const std::string srgb ("\0\0\0\1sRGB\0....", 13);
    const std::string idat ("\0\0\0\0IDAT....", 12);

    CHECK (pngFileGamma (signature + gama + idat) == 100000);
    CHECK (pngFileGamma (signature + srgb + gama + idat) == 0);
    CHECK (pngFileGamma (signature + idat) == 0);
}
