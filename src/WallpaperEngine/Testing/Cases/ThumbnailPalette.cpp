#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <sys/resource.h>
#include <unistd.h>
#include <vector>

#include <stb_image_write.h>

#include "WallpaperEngine/Media/ThumbnailPalette.h"

using WallpaperEngine::Media::computeThumbnailPalette;
using WallpaperEngine::Media::loadThumbnailPalette;

namespace {
void fill (
    std::vector<uint8_t>& image, size_t width, size_t x0, size_t x1, size_t height, uint8_t r, uint8_t g, uint8_t b
) {
    for (size_t y = 0; y < height; y++) {
	for (size_t x = x0; x < x1; x++) {
	    uint8_t* pixel = &image[(y * width + x) * 4];
	    pixel[0] = r;
	    pixel[1] = g;
	    pixel[2] = b;
	    pixel[3] = 255;
	}
    }
}

void fillRows (
    std::vector<uint8_t>& image, size_t width, size_t y0, size_t y1, uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255
) {
    for (size_t y = y0; y < y1; y++) {
	for (size_t x = 0; x < width; x++) {
	    uint8_t* pixel = &image[(y * width + x) * 4];
	    pixel[0] = r;
	    pixel[1] = g;
	    pixel[2] = b;
	    pixel[3] = a;
	}
    }
}

void checkColor (const glm::vec3& color, int r, int g, int b) {
    CHECK_THAT (color.r, Catch::Matchers::WithinAbs (static_cast<float> (r) / 255.0f, 1.5 / 255.0));
    CHECK_THAT (color.g, Catch::Matchers::WithinAbs (static_cast<float> (g) / 255.0f, 1.5 / 255.0));
    CHECK_THAT (color.b, Catch::Matchers::WithinAbs (static_cast<float> (b) / 255.0f, 1.5 / 255.0));
}
}

TEST_CASE ("Thumbnail palette takes the best scoring hue, then the best one away from it") {
    constexpr size_t width = 100;
    constexpr size_t height = 50;
    std::vector<uint8_t> image (width * height * 4, 0);

    fill (image, width, 0, 60, height, 200, 30, 30);
    fill (image, width, 60, 90, height, 30, 30, 200);
    fill (image, width, 90, 100, height, 30, 200, 30);

    const auto palette = computeThumbnailPalette (image.data (), width, height);

    checkColor (palette.primary, 200, 30, 30);
    checkColor (palette.secondary, 30, 30, 200);
    checkColor (palette.tertiary, 30, 200, 30);
}

TEST_CASE ("Thumbnail palette scores saturation and value, not only area") {
    constexpr size_t width = 40;
    constexpr size_t height = 30;
    std::vector<uint8_t> image (width * height * 4, 0);

    fillRows (image, width, 0, 25, 100, 100, 120);
    fillRows (image, width, 25, 28, 255, 0, 0);
    fillRows (image, width, 28, 30, 100, 100, 120);

    const auto palette = computeThumbnailPalette (image.data (), width, height);

    checkColor (palette.primary, 255, 0, 0);
    checkColor (palette.secondary, 100, 100, 120);
}

TEST_CASE ("Thumbnail palette has no second color on a flat cover and picks text by contrast against black") {
    constexpr size_t width = 32;
    constexpr size_t height = 32;
    std::vector<uint8_t> dark (width * height * 4, 0);
    std::vector<uint8_t> light (width * height * 4, 0);

    fill (dark, width, 0, width, height, 10, 10, 30);
    fill (light, width, 0, width, height, 240, 240, 220);

    const auto onDark = computeThumbnailPalette (dark.data (), width, height);
    const auto onLight = computeThumbnailPalette (light.data (), width, height);

    CHECK (onDark.secondary == glm::vec3 (0.0f));
    CHECK (onDark.tertiary == glm::vec3 (0.0f));
    CHECK (onDark.text == glm::vec3 (1.0f));
    CHECK (onDark.highContrast == glm::vec3 (1.0f));
    CHECK (onLight.text == glm::vec3 (0.0f));
    CHECK (onLight.highContrast == glm::vec3 (0.0f));
}

TEST_CASE ("Thumbnail palette counts pixels from 16 of 255 opacity up and is black without any") {
    constexpr size_t width = 20;
    constexpr size_t height = 20;
    std::vector<uint8_t> image (width * height * 4, 0);

    fillRows (image, width, 0, 6, 220, 20, 40, 16);
    fillRows (image, width, 6, 20, 20, 220, 40, 15);

    const auto palette = computeThumbnailPalette (image.data (), width, height);

    checkColor (palette.primary, 220, 20, 40);
    CHECK (palette.secondary == glm::vec3 (0.0f));

    std::vector<uint8_t> faint (width * height * 4, 0);

    fillRows (faint, width, 0, 20, 220, 20, 40, 15);

    const auto none = computeThumbnailPalette (faint.data (), width, height);

    CHECK (none.primary == glm::vec3 (0.0f));
    CHECK (none.text == glm::vec3 (1.0f));
    CHECK (computeThumbnailPalette (nullptr, 0, 0).text == glm::vec3 (1.0f));
}

TEST_CASE ("Thumbnail palette reads a grey cover as black") {
    std::vector<uint8_t> image (8 * 8 * 4, 0);

    fillRows (image, 8, 0, 8, 128, 128, 128);

    CHECK (computeThumbnailPalette (image.data (), 8, 8).primary == glm::vec3 (0.0f));
}

TEST_CASE ("Thumbnail palette uses the secondary color as high contrast only when it reads against the primary") {
    constexpr size_t width = 20;
    constexpr size_t height = 20;
    std::vector<uint8_t> image (width * height * 4, 0);

    fillRows (image, width, 0, 12, 10, 10, 60);
    fillRows (image, width, 12, 14, 255, 255, 80);
    fillRows (image, width, 14, 15, 40, 200, 40);

    const auto palette = computeThumbnailPalette (image.data (), width, height);

    checkColor (palette.primary, 10, 10, 60);
    checkColor (palette.secondary, 255, 255, 80);
    CHECK (palette.text == glm::vec3 (1.0f));
    CHECK (palette.highContrast == palette.secondary);
}

TEST_CASE ("Thumbnail palette loads a cover file and falls back on a missing one") {
    const auto dir
	= std::filesystem::temp_directory_path () / ("lwe-thumbnail-palette-test-" + std::to_string (getpid ()));
    std::filesystem::create_directories (dir);

    std::vector<uint8_t> rgba (4 * 4 * 4, 255);

    for (int i = 0; i < 16; i++) {
	rgba[i * 4] = 220;
	rgba[i * 4 + 1] = 20;
	rgba[i * 4 + 2] = 40;
    }

    std::string png;
    stbi_write_png_to_func (
	[] (void* context, void* data, int size) {
	    static_cast<std::string*> (context)->append (static_cast<const char*> (data), size);
	},
	&png, 4, 4, 4, rgba.data (), 16
    );

    const auto file = dir / "cover.png";

    std::ofstream (file, std::ios::binary).write (png.data (), static_cast<std::streamsize> (png.size ()));

    checkColor (loadThumbnailPalette (file.string ()).primary, 220, 20, 40);
    CHECK (
	loadThumbnailPalette ((dir / "missing.png").string ()).primary
	== computeThumbnailPalette (nullptr, 0, 0).primary
    );

    std::filesystem::remove_all (dir);
}

TEST_CASE ("A big cover gives the same palette on several threads as on one") {
    constexpr size_t width = 1031;
    constexpr size_t height = 777;
    std::vector<uint8_t> image (width * height * 4);
    uint32_t state = 12345;

    for (auto& byte : image) {
	state = state * 1664525u + 1013904223u;
	byte = static_cast<uint8_t> (state >> 24);
    }

    const auto one = computeThumbnailPalette (image.data (), width, height, 1);
    const auto many = computeThumbnailPalette (image.data (), width, height, 8);

    CHECK (one.primary == many.primary);
    CHECK (one.secondary == many.secondary);
    CHECK (one.tertiary == many.tertiary);
    CHECK (one.text == many.text);
    CHECK (one.highContrast == many.highContrast);
}

TEST_CASE ("A cover still gets its palette when no worker thread can be started") {
    constexpr size_t width = 1031;
    constexpr size_t height = 777;
    std::vector<uint8_t> image (width * height * 4);
    uint32_t state = 777;

    for (auto& byte : image) {
	state = state * 1664525u + 1013904223u;
	byte = static_cast<uint8_t> (state >> 24);
    }

    const auto one = computeThumbnailPalette (image.data (), width, height, 1);

    rlimit before {};

    REQUIRE (getrlimit (RLIMIT_NPROC, &before) == 0);

    rlimit none = before;

    none.rlim_cur = 1;
    setrlimit (RLIMIT_NPROC, &none);

    const auto starved = computeThumbnailPalette (image.data (), width, height, 8);

    setrlimit (RLIMIT_NPROC, &before);

    CHECK (one.primary == starved.primary);
    CHECK (one.secondary == starved.secondary);
    CHECK (one.tertiary == starved.tertiary);
    CHECK (one.text == starved.text);
    CHECK (one.highContrast == starved.highContrast);
}
