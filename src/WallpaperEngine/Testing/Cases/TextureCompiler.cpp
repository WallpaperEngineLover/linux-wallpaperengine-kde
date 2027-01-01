#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <sstream>

#include <sys/resource.h>
#include <zlib.h>

#include "TestSupport.h"
#include "WallpaperEngine/Data/Parsers/TextureParser.h"
#include "WallpaperEngine/Editor/TextureCompiler.h"
#include "WallpaperEngine/Editor/TexturePreview.h"

using namespace WallpaperEngine;
using namespace WallpaperEngine::Editor;
using Data::Utils::BinaryReader;

namespace {
// the images the real compiler was fed in tools/wecompare/probes/compile_matrix.py and the npot probe
TextureImage opaqueGradient () {
    TextureImage image { 64, 64, {} };

    for (int y = 0; y < 64; y++) {
	for (int x = 0; x < 64; x++) {
	    image.rgba.insert (
		image.rgba.end (),
		{ static_cast<uint8_t> (x * 4), static_cast<uint8_t> (y * 4), static_cast<uint8_t> ((x + y) * 2), 255 }
	    );
	}
    }

    return image;
}

TextureImage oddGradient () {
    TextureImage image { 100, 60, {} };

    for (int y = 0; y < 60; y++) {
	for (int x = 0; x < 100; x++) {
	    image.rgba.insert (
		image.rgba.end (),
		{ static_cast<uint8_t> (x * 2), static_cast<uint8_t> (y * 4), static_cast<uint8_t> (x + y), 255 }
	    );
	}
    }

    return image;
}

Data::Assets::TextureUniquePtr read (const std::vector<uint8_t>& bytes) {
    auto stream = std::make_shared<std::stringstream> (std::string (bytes.begin (), bytes.end ()));

    return Data::Parsers::TextureParser::parse (BinaryReader (stream));
}

uint32_t crc (const char* data, size_t size) {
    return static_cast<uint32_t> (crc32 (0, reinterpret_cast<const Bytef*> (data), static_cast<uInt> (size)));
}

uint32_t headerColor (const std::vector<uint8_t>& bytes) {
    const size_t at = 9 + 9 + 6 * 4;

    return bytes[at] | bytes[at + 1] << 8 | bytes[at + 2] << 16 | static_cast<uint32_t> (bytes[at + 3]) << 24;
}

struct Decoded {
    int width;
    int height;
    std::vector<uint8_t> rgba;
};

Decoded decodeDxt5 (const char* data, int width, int height) {
    Decoded out { width, height, std::vector<uint8_t> (static_cast<size_t> (width) * height * 4) };
    const auto* p = reinterpret_cast<const uint8_t*> (data);

    for (int by = 0; by < height / 4; by++) {
	for (int bx = 0; bx < width / 4; bx++) {
	    int alpha[8] = { p[0], p[1] };

	    if (p[0] > p[1]) {
		for (int i = 1; i <= 6; i++) {
		    alpha[i + 1] = ((7 - i) * p[0] + i * p[1]) / 7;
		}
	    } else {
		for (int i = 1; i <= 4; i++) {
		    alpha[i + 1] = ((5 - i) * p[0] + i * p[1]) / 5;
		}

		alpha[6] = 0;
		alpha[7] = 255;
	    }

	    uint64_t alphaBits = 0;

	    for (int i = 0; i < 6; i++) {
		alphaBits |= static_cast<uint64_t> (p[2 + i]) << (8 * i);
	    }

	    const auto expand = [] (uint16_t c) {
		const int r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31;

		return std::array<int, 3> { (r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2) };
	    };
	    const auto c0 = expand (static_cast<uint16_t> (p[8] | p[9] << 8));
	    const auto c1 = expand (static_cast<uint16_t> (p[10] | p[11] << 8));
	    std::array<int, 3> palette[4] = { c0, c1, {}, {} };

	    for (int c = 0; c < 3; c++) {
		palette[2][c] = (2 * c0[c] + c1[c]) / 3;
		palette[3][c] = (c0[c] + 2 * c1[c]) / 3;
	    }

	    const uint32_t indices = p[12] | p[13] << 8 | p[14] << 16 | static_cast<uint32_t> (p[15]) << 24;

	    for (int i = 0; i < 16; i++) {
		uint8_t* to = &out.rgba[((static_cast<size_t> (by) * 4 + i / 4) * width + bx * 4 + i % 4) * 4];
		const auto& color = palette[(indices >> (2 * i)) & 3];

		to[0] = static_cast<uint8_t> (color[0]);
		to[1] = static_cast<uint8_t> (color[1]);
		to[2] = static_cast<uint8_t> (color[2]);
		to[3] = static_cast<uint8_t> (alpha[(alphaBits >> (3 * i)) & 7]);
	    }

	    p += 16;
	}
    }

    return out;
}
}

TEST_CASE ("an uncompressed texture has the real compiler's mipmaps byte for byte", "[editor]") {
    // CRC32 of every level the original resourcecompiler64 wrote for the same pixels
    TextureOptions options;

    options.encoding = TextureEncoding::Rgba8888;

    const auto bytes = compileTexture (opaqueGradient (), options);
    const auto texture = read (bytes);

    REQUIRE (texture != nullptr);
    CHECK (texture->format == Data::Assets::TextureFormat_ARGB8888);
    CHECK (texture->textureWidth == 64);
    CHECK (texture->width == 64);
    CHECK (headerColor (bytes) == 0xff7d51a9);

    const auto& mipmaps = texture->images.at (0);
    const uint32_t expected[] = { 0x26890a81, 0x5f8f79ec, 0x4d72fa23, 0xb48552ad, 0x7d042f20 };

    REQUIRE (mipmaps.size () == 5);

    for (size_t i = 0; i < 5; i++) {
	CHECK (mipmaps[i]->width == 64 >> i);
	CHECK (crc (mipmaps[i]->uncompressedData.get (), mipmaps[i]->uncompressedSize) == expected[i]);
    }
}

TEST_CASE ("a texture of an odd size keeps it and halves down to 12 x 7 like the original", "[editor]") {
    TextureOptions options;

    options.encoding = TextureEncoding::Rgba8888;

    const auto bytes = compileTexture (oddGradient (), options);
    const auto texture = read (bytes);

    REQUIRE (texture != nullptr);
    CHECK (texture->textureWidth == 100);
    CHECK (texture->textureHeight == 60);
    CHECK (headerColor (bytes) == 0xff2aa305);

    const auto& mipmaps = texture->images.at (0);
    const uint32_t expected[] = { 0xa33ebbd3, 0x02b1c05b, 0x20c36be8, 0xa5c95275 };
    const int widths[] = { 100, 50, 25, 12 };
    const int heights[] = { 60, 30, 15, 7 };

    REQUIRE (mipmaps.size () == 4);

    for (size_t i = 0; i < 4; i++) {
	CHECK (mipmaps[i]->width == widths[i]);
	CHECK (mipmaps[i]->height == heights[i]);
	CHECK (crc (mipmaps[i]->uncompressedData.get (), mipmaps[i]->uncompressedSize) == expected[i]);
    }
}

TEST_CASE ("the colour word ignores alpha like the original's", "[editor]") {
    // compile_puppet.py's disc: 128 x 128, radius 50 of (200, 60, 60), the rest transparent black; the real compiler
    // wrote 0xff3f3f5f for it
    TextureImage disc { 128, 128, std::vector<uint8_t> (128 * 128 * 4, 0) };

    for (int y = 0; y < 128; y++) {
	for (int x = 0; x < 128; x++) {
	    if ((x - 64) * (x - 64) + (y - 64) * (y - 64) < 50 * 50) {
		const size_t at = (static_cast<size_t> (y) * 128 + x) * 4;

		disc.rgba[at] = 200;
		disc.rgba[at + 1] = 60;
		disc.rgba[at + 2] = 60;
		disc.rgba[at + 3] = 255;
	    }
	}
    }

    TextureOptions options;

    options.encoding = TextureEncoding::Rgba8888;
    const auto bytes = compileTexture (disc, options);

    CHECK (headerColor (bytes) == 0xff3f3f5f);
    CHECK (bytes.size () == 7529);
    CHECK (crc (reinterpret_cast<const char*> (bytes.data ()), bytes.size ()) == 0xb5774c55);
}

TEST_CASE ("a block compressed texture is padded to powers of two like the original", "[editor]") {
    const auto texture = read (compileTexture (oddGradient ()));

    REQUIRE (texture != nullptr);
    CHECK (texture->format == Data::Assets::TextureFormat_DXT5);
    CHECK (texture->textureWidth == 128);
    CHECK (texture->textureHeight == 64);
    CHECK (texture->width == 100);
    CHECK (texture->height == 60);

    const auto& mipmaps = texture->images.at (0);

    REQUIRE (mipmaps.size () == 4);
    CHECK (mipmaps[0]->uncompressedSize == 8192);
    CHECK (mipmaps[1]->uncompressedSize == 2048);
    CHECK (mipmaps[3]->uncompressedSize == 128);

    const auto decoded = decodeDxt5 (mipmaps[0]->uncompressedData.get (), 128, 64);
    double error = 0;

    for (int y = 0; y < 60; y++) {
	for (int x = 0; x < 100; x++) {
	    const auto* got = &decoded.rgba[(static_cast<size_t> (y) * 128 + x) * 4];

	    error += std::abs (got[0] - x * 2) + std::abs (got[1] - y * 4) + std::abs (got[2] - (x + y));
	}
    }

    CHECK (error / (60 * 100 * 3) < 4.0);
    CHECK (decoded.rgba[(10 * 128 + 110) * 4 + 3] == 0);
    CHECK (decoded.rgba[(62 * 128 + 10) * 4 + 3] == 255);
    CHECK (decoded.rgba[(62 * 128 + 110) * 4 + 3] == 0);
}

TEST_CASE ("a block compressed texture is the same when no encoder thread can be started", "[editor]") {
    const auto normal = compileTexture (oddGradient ());

    rlimit before {};

    REQUIRE (getrlimit (RLIMIT_NPROC, &before) == 0);

    rlimit none = before;

    none.rlim_cur = 1;
    setrlimit (RLIMIT_NPROC, &none);

    const auto starved = compileTexture (oddGradient ());

    setrlimit (RLIMIT_NPROC, &before);

    CHECK (starved == normal);
}

TEST_CASE ("texture options set the flags and the mipmap count", "[editor]") {
    TextureOptions options;

    options.clampUvs = true;
    options.pointFilter = true;
    CHECK (read (compileTexture (opaqueGradient (), options))->flags == 3);

    options = {};
    options.mipmaps = false;
    CHECK (read (compileTexture (oddGradient (), options))->images.at (0).size () == 1);

    const auto plain = read (compileTexture (oddGradient (), options));

    CHECK (plain->textureWidth == 100);
    CHECK (plain->images.at (0)[0]->uncompressedSize == 6000);

    options = {};
    options.halfMipmaps = true;
    CHECK (read (compileTexture (opaqueGradient (), options))->images.at (0).size () == 2);

    options = {};
    options.encoding = TextureEncoding::Dxt1;
    CHECK (read (compileTexture (opaqueGradient (), options))->images.at (0)[0]->uncompressedSize == 2048);
    options.encoding = TextureEncoding::Rg88;
    CHECK (read (compileTexture (opaqueGradient (), options))->images.at (0)[0]->uncompressedSize == 8192);
    options.encoding = TextureEncoding::R8;
    CHECK (read (compileTexture (opaqueGradient (), options))->images.at (0)[0]->uncompressedSize == 4096);
}

TEST_CASE ("big mipmaps are packed with LZ4 when that is smaller", "[editor]") {
    TextureImage image { 256, 256, std::vector<uint8_t> (256 * 256 * 4, 40) };

    const auto bytes = compileTexture (image);
    const auto texture = read (bytes);
    const auto& mipmaps = texture->images.at (0);

    REQUIRE (texture != nullptr);
    CHECK (mipmaps[0]->uncompressedSize == 65536);
    CHECK (mipmaps[0]->compression == 1);
    CHECK (mipmaps[0]->compressedSize < 65536);
    CHECK (mipmaps[2]->compression == 0);
    CHECK (bytes.size () < 65536);
}

TEST_CASE ("an image without pixels is refused", "[editor]") {
    CHECK_THROWS (compileTexture (TextureImage { 4, 4, {} }));
}

namespace {
// the frames of the sequence the real compiler packed: 30 x 20, red steps with the frame, green by column, blue by row
std::vector<TextureImage> sequence (int count) {
    std::vector<TextureImage> frames;

    for (int i = 0; i < count; i++) {
	TextureImage frame { 30, 20, {} };

	for (int y = 0; y < 20; y++) {
	    for (int x = 0; x < 30; x++) {
		frame.rgba.insert (
		    frame.rgba.end (),
		    { static_cast<uint8_t> (40 * i + 10), static_cast<uint8_t> (x * 8), static_cast<uint8_t> (y * 12),
		      255 }
		);
	    }
	}

	frames.push_back (std::move (frame));
    }

    return frames;
}
}

TEST_CASE ("an image sequence is packed like the real compiler packs it", "[editor]") {
    TextureOptions options;

    options.encoding = TextureEncoding::Rgba8888;

    const auto six = compileTexture (sequence (1)[0], options);

    CHECK_FALSE (six.empty ());

    const auto sheet6 = compileSpriteSheet (sequence (6), 0.1f, options);

    CHECK (sheet6.size () == 19460);
    CHECK (crc (reinterpret_cast<const char*> (sheet6.data ()), sheet6.size ()) == 0x1ba1c538);

    const auto sheet5 = compileSpriteSheet (sequence (5), 0.25f, options);

    CHECK (sheet5.size () == 16052);
    CHECK (crc (reinterpret_cast<const char*> (sheet5.data ()), sheet5.size ()) == 0x426a1d4a);

    options.clampUvs = true;
    options.pointFilter = true;

    const auto flagged = compileSpriteSheet (sequence (6), 0.25f, options);

    CHECK (crc (reinterpret_cast<const char*> (flagged.data ()), flagged.size ()) == 0xfd622cfe);

    const auto texture = read (flagged);

    REQUIRE (texture != nullptr);
    CHECK (texture->flags == 7);
    CHECK (texture->textureWidth == 60);
    CHECK (texture->frames.size () == 6);
    CHECK (texture->frames[3]->x == 30.0f);
    CHECK (texture->frames[3]->y == 20.0f);
    CHECK (texture->frames[3]->frametime == 0.25f);
}

TEST_CASE ("a block compressed sheet is padded to sixteen and one frame is a plain texture", "[editor]") {
    const auto texture = read (compileSpriteSheet (sequence (5), 0.25f));

    REQUIRE (texture != nullptr);
    CHECK (texture->format == Data::Assets::TextureFormat_DXT5);
    CHECK (texture->textureWidth == 160);
    CHECK (texture->textureHeight == 32);
    CHECK (texture->width == 160);
    CHECK (texture->images.at (0).size () == 3);
    CHECK (texture->images.at (0)[0]->uncompressedSize == 5120);

    TextureOptions options;

    options.mipmaps = false;

    const auto flat = read (compileSpriteSheet (sequence (3), 0.1f, options));

    CHECK (flat->textureWidth == 92);
    CHECK (flat->images.at (0)[0]->uncompressedSize == 1840);

    const auto single = read (compileSpriteSheet (sequence (1), 0.1f));

    CHECK (single->frames.empty ());
    CHECK ((single->flags & 4) == 0);
    CHECK_THROWS (compileSpriteSheet ({}, 0.1f));
}

// a 16 x 16 noisy picture with a step edge (a linear congruential generator: state * 1103515245 + 12345, the noise
// (state >> 16) mod 61 - 30 added to each channel of (200, 60, 60) / (40, 90, 200)), filtered with kernel 5 and
// strength 40 by resourcecompiler64 2.8.42 under Wine: the pixels it wrote
TEST_CASE ("the bilateral filter stays close to the real compiler's pixels", "[editor][texture]") {
    static const uint8_t EXPECTED[768] = {
	226, 74,  64,  190, 61,  33,  205, 74,  83,  171, 59,  76,  228, 71,  41,  206, 32,  52,  204, 31,  47,  177,
	76,  40,  55,  78,  201, 37,  108, 195, 34,  68,  226, 69,  115, 215, 39,  65,  228, 65,  109, 221, 29,  91,
	208, 34,  89,  225, 227, 66,  42,  175, 43,  71,  198, 79,  86,  221, 59,  75,  214, 33,  75,  207, 31,  65,
	176, 70,  62,  213, 63,  81,  59,  84,  188, 53,  80,  221, 54,  89,  180, 60,  118, 190, 25,  64,  197, 30,
	68,  186, 36,  64,  212, 31,  109, 190, 215, 44,  72,  218, 58,  86,  222, 59,  77,  181, 65,  73,  183, 61,
	55,  206, 37,  48,  226, 46,  72,  213, 61,  78,  19,  85,  196, 52,  83,  227, 56,  63,  210, 21,  103, 180,
	23,  114, 185, 31,  65,  212, 54,  115, 170, 17,  107, 179, 186, 31,  38,  223, 76,  57,  210, 48,  41,  186,
	55,  78,  189, 46,  87,  207, 81,  39,  213, 65,  49,  205, 60,  39,  41,  75,  176, 22,  84,  213, 26,  90,
	206, 64,  112, 214, 19,  107, 177, 24,  109, 174, 63,  114, 221, 61,  114, 225, 208, 60,  31,  218, 82,  58,
	172, 49,  58,  196, 37,  39,  226, 75,  53,  187, 58,  81,  185, 54,  72,  223, 45,  87,  57,  117, 170, 52,
	68,  172, 32,  64,  217, 53,  90,  173, 42,  72,  213, 14,  107, 177, 29,  61,  224, 15,  68,  196, 200, 36,
	37,  223, 31,  82,  183, 80,  50,  198, 43,  55,  181, 53,  84,  212, 37,  53,  211, 39,  52,  223, 49,  86,
	59,  105, 219, 16,  98,  223, 68,  92,  202, 24,  86,  189, 32,  95,  187, 34,  73,  206, 10,  62,  171, 58,
	97,  179, 200, 71,  56,  192, 81,  39,  174, 35,  85,  218, 89,  46,  176, 49,  73,  206, 36,  48,  175, 51,
	40,  210, 46,  88,  19,  110, 180, 14,  72,  182, 64,  89,  190, 69,  94,  215, 23,  69,  220, 17,  106, 182,
	68,  107, 194, 33,  93,  178, 210, 33,  70,  220, 68,  64,  193, 36,  65,  174, 36,  86,  192, 54,  44,  220,
	77,  64,  178, 65,  37,  179, 79,  59,  51,  82,  211, 18,  65,  185, 32,  99,  199, 31,  117, 192, 41,  99,
	215, 63,  97,  223, 58,  109, 183, 67,  81,  177, 183, 32,  33,  211, 43,  66,  183, 65,  43,  187, 47,  39,
	222, 76,  51,  198, 69,  85,  171, 66,  64,  224, 77,  50,  59,  69,  171, 48,  95,  175, 52,  77,  201, 33,
	101, 228, 68,  85,  185, 30,  73,  187, 56,  85,  222, 63,  92,  174, 223, 57,  60,  209, 76,  52,  198, 55,
	41,  225, 40,  72,  227, 77,  51,  210, 66,  77,  184, 55,  88,  170, 68,  54,  58,  72,  209, 41,  117, 208,
	47,  82,  193, 64,  84,  181, 19,  88,  173, 14,  73,  201, 51,  82,  218, 38,  110, 201, 194, 67,  80,  192,
	87,  55,  202, 80,  60,  185, 48,  55,  202, 72,  76,  204, 64,  73,  192, 84,  60,  213, 39,  81,  12,  113,
	174, 45,  87,  178, 47,  113, 176, 57,  78,  196, 18,  118, 224, 17,  81,  188, 15,  70,  189, 45,  88,  204,
	225, 66,  33,  195, 72,  68,  186, 63,  36,  176, 71,  44,  179, 73,  41,  177, 47,  82,  226, 47,  45,  208,
	37,  74,  27,  103, 200, 65,  86,  186, 44,  80,  210, 15,  75,  173, 11,  75,  204, 45,  104, 220, 55,  75,
	207, 57,  67,  209, 188, 57,  40,  174, 56,  60,  177, 58,  55,  178, 53,  56,  174, 47,  57,  181, 37,  85,
	178, 38,  83,  175, 50,  45,  25,  91,  213, 32,  114, 221, 30,  95,  172, 12,  79,  208, 35,  90,  223, 49,
	69,  207, 30,  90,  185, 60,  71,  190, 184, 65,  50,  177, 60,  48,  227, 41,  64,  206, 43,  32,  203, 44,
	58,  219, 64,  51,  200, 66,  55,  210, 62,  85,  18,  61,  183, 52,  107, 177, 30,  94,  223, 59,  83,  213,
	68,  78,  173, 18,  116, 185, 48,  68,  180, 55,  96,  210, 208, 61,  49,  196, 87,  39,  216, 33,  63,  191,
	34,  68,  192, 57,  46,  202, 68,  76,  176, 48,  34,  229, 46,  43,  64,  86,  225, 37,  60,  210, 58,  98,
	217, 47,  77,  192, 56,  103, 222, 49,  107, 193, 58,  85,  203, 16,  104, 224, 188, 88,  32,  197, 77,  81,
	185, 68,  42,  219, 32,  62,  197, 60,  84,  186, 59,  56,  213, 31,  33,  196, 44,  66,  66,  109, 203, 57,
	108, 175, 69,  67,  174, 14,  90,  183, 36,  111, 173, 69,  79,  177, 52,  101, 192, 33,  88,  200
    };
    TextureImage image { 16, 16, {} };
    uint32_t state = 12345;

    for (int y = 0; y < 16; y++) {
	for (int x = 0; x < 16; x++) {
	    const int base[3] = { x < 8 ? 200 : 40, x < 8 ? 60 : 90, x < 8 ? 60 : 200 };

	    for (int c : base) {
		state = (state * 1103515245u + 12345u) & 0x7fffffffu;
		image.rgba.push_back (
		    static_cast<uint8_t> (std::clamp (c + static_cast<int> ((state >> 16) % 61) - 30, 0, 255))
		);
	    }

	    image.rgba.push_back (255);
	}
    }

    const TextureImage filtered = bilateralFiltered (image, 5, 40.0f);
    double total = 0;
    double unfiltered = 0;
    int worst = 0;

    for (size_t i = 0; i < 256; i++) {
	for (size_t c = 0; c < 3; c++) {
	    const int difference = std::abs (static_cast<int> (filtered.rgba[i * 4 + c]) - EXPECTED[i * 3 + c]);

	    total += difference;
	    worst = std::max (worst, difference);
	    unfiltered += std::abs (static_cast<int> (image.rgba[i * 4 + c]) - EXPECTED[i * 3 + c]);
	}

	CHECK (filtered.rgba[i * 4 + 3] == 255);
    }

    CHECK (total / 768.0 < 0.1);
    CHECK (worst <= 2);
    CHECK (unfiltered / 768.0 > 10.0 * (total / 768.0));
}

TEST_CASE ("the bilateral filter options are read and switch the filter on", "[editor][texture]") {
    const auto options = textureOptionsFromJson (
	nlohmann::json::parse (
	    R"({"format": "rgba8888", "nomip": true, "bilateralfilterkernel": 7, "bilateralfilterstrength": 25.5})"
	)
    );

    CHECK (options.bilateralKernel == 7);
    CHECK (options.bilateralStrength == 25.5f);

    TextureImage image { 8, 8, std::vector<uint8_t> (8 * 8 * 4, 90) };

    for (size_t i = 0; i < image.rgba.size (); i += 4) {
	image.rgba[i] = static_cast<uint8_t> (90 + (i / 4) % 7 * 5);
    }

    TextureOptions off = options;

    off.bilateralKernel = 1;

    const auto plain = textureOptionsFromJson (nlohmann::json::parse (R"({"format": "rgba8888", "nomip": true})"));

    CHECK (compileTexture (image, off) == compileTexture (image, plain));
    CHECK (compileTexture (image, options) != compileTexture (image, off));
    CHECK (bilateralFiltered (image, 0, 40.0f).rgba == image.rgba);
    CHECK (bilateralFiltered (image, 5, 0.0f).rgba == image.rgba);
}

namespace {
TextureImage variantBase () {
    return { 64, 64, [] {
		std::vector<uint8_t> pixels;

		for (int i = 0; i < 64 * 64; i++) {
		    pixels.insert (pixels.end (), { 200, 40, 40, 255 });
		}

		return pixels;
	    }() };
}

TextureImage variantWith (int x0, int y0, int x1, int y1) {
    TextureImage image = variantBase ();

    for (int y = y0; y < y1; y++) {
	for (int x = x0; x < x1; x++) {
	    uint8_t* at = &image.rgba[(static_cast<size_t> (y) * 64 + x) * 4];

	    at[0] = 30;
	    at[1] = 200;
	    at[2] = 50;
	}
    }

    return image;
}

uint32_t crcOf (const std::vector<uint8_t>& bytes) {
    return static_cast<uint32_t> (crc32 (0, bytes.data (), static_cast<uInt> (bytes.size ())));
}

TextureOptions variantOptions (std::vector<std::vector<TextureVariant>> variants) {
    TextureOptions options;

    options.encoding = TextureEncoding::Rgba8888;
    options.clampUvs = true;
    options.variants = std::move (variants);

    return options;
}
}

// files resourcecompiler64 2.8.42 wrote under Wine for a 64 x 64 red picture and variants that differ from it in the
// rectangles below, rgba8888 with mipmaps (a variant's patch is the block aligned box of the pixels that differ, per
// mipmap, end taken as the last pixel's index; tools/wecompare probes with WE_COMPILE_SIBLINGS=1)
TEST_CASE ("texture variants are written byte for byte like the real compiler", "[editor][texture]") {
    const auto one = [] (int x0, int y0, int x1, int y1, bool blend = false) {
	return std::vector<std::vector<TextureVariant>> { { TextureVariant { variantWith (x0, y0, x1, y1),
									     R"({"condition":"c"})", blend } } };
    };
    const auto compile = [&] (std::vector<std::vector<TextureVariant>> variants) {
	return compileTexture (variantBase (), variantOptions (std::move (variants)));
    };

    CHECK (crcOf (compile (one (10, 30, 30, 40))) == 0x9a18221bu);
    CHECK (crcOf (compile (one (0, 0, 3, 3))) == 0xe235a237u);
    CHECK (crcOf (compile (one (33, 33, 35, 34))) == 0x4b4983fbu);
    CHECK (crcOf (compile (one (5, 50, 63, 60))) == 0x347199dau);
    CHECK (crcOf (compile (one (20, 20, 21, 21))) == 0x8aac24b6u);

    std::vector<std::vector<TextureVariant>> groups;

    groups.push_back (
	{ TextureVariant { variantWith (10, 30, 30, 40), R"({"condition":"mode"})", true },
	  TextureVariant { variantWith (5, 50, 63, 60), R"({"condition":"other"})", false } }
    );
    groups.push_back ({ TextureVariant { variantWith (20, 20, 21, 21), R"({"condition":"third"})", false } });
    CHECK (crcOf (compile (groups)) == 0xe6849d2au);

    CHECK_THROWS (compileTexture (
	variantBase (),
	variantOptions ({ { TextureVariant { TextureImage { 8, 8, std::vector<uint8_t> (256, 0) }, "{}", false } } })
    ));
}

TEST_CASE ("a block compressed texture with variants reads back through the engine's parser", "[editor][texture]") {
    TextureOptions options = variantOptions (
	{ { TextureVariant { variantWith (10, 30, 30, 40), R"({"condition":"mode"})", false },
	    TextureVariant { variantWith (5, 50, 63, 60), R"({"condition":"other"})", true } } }
    );

    options.encoding = TextureEncoding::Dxt5;

    const auto texture = read (compileTexture (variantBase (), options));

    REQUIRE (texture->conditions.size () == 2);
    CHECK (texture->conditions[0].group == 1);
    CHECK (texture->conditions[1].key == 2);
    CHECK (texture->conditions[0].json == R"({"condition":"mode"})");
    CHECK (texture->conditions[0].flags == 0);
    CHECK (texture->conditions[1].flags == 0);

    const auto& mipmaps = texture->images.at (0);

    REQUIRE (mipmaps.size () >= 3);
    REQUIRE (mipmaps[0]->patches.size () == 2);
    CHECK (mipmaps[0]->patches[0].x == 8);
    CHECK (mipmaps[0]->patches[0].y == 28);
    CHECK (mipmaps[0]->patches[0].width == 24);
    CHECK (mipmaps[0]->patches[0].height == 12);
    CHECK (mipmaps[0]->patches[0].data.size () == 6 * 3 * 16);
    CHECK (mipmaps[1]->patches[0].width == 12);
    CHECK (mipmaps[1]->patches[0].data.size () == 3 * 2 * 16);
}

namespace {
bool decodeBc7Mode6 (const uint8_t* block, uint8_t (&rgba)[16][4]) {
    int position = 0;
    const auto take = [&] (int count) {
	uint32_t value = 0;

	for (int i = 0; i < count; i++, position++) {
	    value |= static_cast<uint32_t> ((block[position >> 3] >> (position & 7)) & 1) << i;
	}

	return value;
    };

    int mode = 0;

    while (take (1) == 0 && mode < 8) {
	mode++;
    }

    if (mode != 6) {
	return false;
    }

    uint32_t endpoint[2][4];

    for (int c = 0; c < 4; c++) {
	endpoint[0][c] = take (7);
	endpoint[1][c] = take (7);
    }

    const uint32_t pbit[2] = { take (1), take (1) };

    for (int e = 0; e < 2; e++) {
	for (int c = 0; c < 4; c++) {
	    endpoint[e][c] = (endpoint[e][c] << 1) | pbit[e];
	}
    }

    static const int weights[16] = { 0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64 };

    for (int i = 0; i < 16; i++) {
	const uint32_t index = take (i == 0 ? 3 : 4);

	for (int c = 0; c < 4; c++) {
	    rgba[i][c] = static_cast<uint8_t> (
		((64 - weights[index]) * static_cast<int> (endpoint[0][c])
		 + weights[index] * static_cast<int> (endpoint[1][c]) + 32)
		>> 6
	    );
	}
    }

    return position == 128;
}
}

TEST_CASE (
    "a bc7 texture is padded like the other block formats and its blocks decode close to the picture", "[editor]"
) {
    CHECK (textureEncodingFromName ("bc7") == TextureEncoding::Bc7);
    CHECK (textureEncodingFromName ("BC7") == TextureEncoding::Bc7);

    TextureOptions options;

    options.encoding = TextureEncoding::Bc7;

    TextureImage ramp { 64, 64, {} };

    for (int y = 0; y < 64; y++) {
	for (int x = 0; x < 64; x++) {
	    ramp.rgba.insert (
		ramp.rgba.end (),
		{ static_cast<uint8_t> (x * 2), static_cast<uint8_t> (y * 2), static_cast<uint8_t> (x + y), 255 }
	    );
	}
    }

    const auto texture = read (compileTexture (ramp, options));

    REQUIRE (texture != nullptr);
    CHECK (texture->format == Data::Assets::TextureFormat_BC7);
    CHECK (texture->textureWidth == 64);
    CHECK (texture->textureHeight == 64);

    const auto& mipmaps = texture->images.at (0);

    // 16 bytes a 4 x 4 block, like DXT5 (the real compiler's file for a 96 x 64 picture was padded to 128 x 64 the same
    // way)
    CHECK (mipmaps[0]->uncompressedSize == 64 * 64);

    double error = 0;
    int decoded = 0;

    for (int by = 0; by < 16; by++) {
	for (int bx = 0; bx < 16; bx++) {
	    uint8_t block[16][4];

	    if (!decodeBc7Mode6 (
		    reinterpret_cast<const uint8_t*> (mipmaps[0]->uncompressedData.get ())
			+ static_cast<size_t> (by * 16 + bx) * 16,
		    block
		)) {
		continue;
	    }

	    decoded++;

	    for (int i = 0; i < 16; i++) {
		const int x = bx * 4 + i % 4;
		const int y = by * 4 + i / 4;

		error += std::abs (block[i][0] - x * 2) + std::abs (block[i][1] - y * 2)
		    + std::abs (block[i][2] - (x + y)) + std::abs (block[i][3] - 255);
	    }
	}
    }

    CHECK (decoded == 256);
    CHECK (error / (decoded * 16 * 4) < 2.0);
}

TEST_CASE ("a bc7 block of one colour decodes to that colour and keeps its alpha", "[editor]") {
    TextureImage image { 16, 16, {} };

    for (int i = 0; i < 16 * 16; i++) {
	image.rgba.insert (image.rgba.end (), { 200, 40, 90, 128 });
    }

    TextureOptions options;

    options.encoding = TextureEncoding::Bc7;
    options.mipmaps = false;

    const auto texture = read (compileTexture (image, options));

    REQUIRE (texture != nullptr);

    uint8_t block[16][4];

    REQUIRE (
	decodeBc7Mode6 (reinterpret_cast<const uint8_t*> (texture->images.at (0)[0]->uncompressedData.get ()), block)
    );

    for (const auto& pixel : block) {
	CHECK (std::abs (pixel[0] - 200) <= 1);
	CHECK (std::abs (pixel[1] - 40) <= 1);
	CHECK (std::abs (pixel[2] - 90) <= 1);
	CHECK (std::abs (pixel[3] - 128) <= 1);
    }
}

TEST_CASE ("rg88n turns the colour into a normal vector like the real compiler", "[editor]") {
    // real compiler, a 64 x 64 gradient (r = 4 x, g = 4 y, b 128): the first pixels (0,0,128) (4,0,128) (8,0,128)
    // became (37,37) (39,36) (40,34), every level is normalised from the plain mipmap
    TextureImage image { 64, 64, {} };

    image.rgba.resize (64 * 64 * 4);

    for (int y = 0; y < 64; y++) {
	for (int x = 0; x < 64; x++) {
	    uint8_t* pixel = &image.rgba[(static_cast<size_t> (y) * 64 + x) * 4];

	    pixel[0] = static_cast<uint8_t> (x * 4);
	    pixel[1] = static_cast<uint8_t> (y * 4);
	    pixel[2] = 128;
	    pixel[3] = 255;
	}
    }

    const TextureOptions options
	= textureOptionsFromJson ({ { "format", "rg88n" }, { "halfmip", true }, { "clampuvs", true } });

    CHECK (options.normalizeVectors);
    CHECK (options.encoding == TextureEncoding::Rg88);
    CHECK_FALSE (textureOptionsFromJson ({ { "format", "rg88" } }).normalizeVectors);

    const auto bytes = compileTexture (image, options);
    const std::vector<uint8_t> head { 37, 37, 39, 36, 40, 34 };
    const auto at = std::search (bytes.begin (), bytes.end (), head.begin (), head.end ());

    CHECK (at != bytes.end ());
    CHECK (bytes.size () == 111 + 8192 + 2048 + 0);
}

TEST_CASE ("a cropped texture keeps the levels and the native limit of the whole picture", "[editor]") {
    TextureImage image { 1200, 1100, {} };

    for (int y = 0; y < image.height; y++) {
	for (int x = 0; x < image.width; x++) {
	    const uint8_t alpha = x >= 50 && x < 150 && y >= 30 && y < 90 ? 255 : 0;

	    image.rgba.insert (image.rgba.end (), { static_cast<uint8_t> (x), static_cast<uint8_t> (y), 7, alpha });
	}
    }

    const auto options = withSource (
	textureOptionsFromJson (
	    { { "format", "rgba8888" },
	      { "halfmip", true },
	      { "croptransparent", true },
	      { "croppadding", 3 },
	      { "cropx0", 50 },
	      { "cropx1", 150 },
	      { "cropy0", 30 },
	      { "cropy1", 90 } }
	),
	{ 0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n' }
    );
    const auto info = describeTexture (compileTexture (image, options));

    REQUIRE (info.has_value ());
    CHECK (texturePictureSize (image, options) == std::pair { 106, 66 });
    CHECK (info->width == 106);
    CHECK (info->height == 66);

    auto whole = options;

    whole.crop.reset ();
    CHECK (info->mipmaps == describeTexture (compileTexture (image, whole))->mipmaps);
    CHECK (
	info->mipmaps
	> describeTexture (compileTexture ({ 106, 66, std::vector<uint8_t> (106 * 66 * 4) }, whole))->mipmaps
    );

    const auto picture = previewTexture (compileTexture (image, options));

    REQUIRE (picture.has_value ());
    CHECK (picture->encoded.empty ());
    CHECK (picture->width == 106);
    CHECK (textureOptionsFromJson (textureSettingsOf (options)).crop->x1 == 150);
    CHECK_FALSE (textureOptionsFromJson ({ { "croptransparent", false }, { "cropx0", 1 } }).crop.has_value ());
}

TEST_CASE ("every frame of a GIF keeps its own delay", "[editor]") {
    const auto frame = [] (std::vector<uint8_t> control) {
	control.insert (control.end (), { 0x2c, 0, 0, 0, 0, 1, 0, 1, 0, 0, 2, 2, 0x44, 1, 0 });

	return control;
    };
    std::vector<uint8_t> gif { 'G', 'I', 'F', '8', '9', 'a', 1, 0, 1, 0, 0x80, 0, 0, 0, 0, 0, 255, 255, 255 };

    for (const auto& part : { frame ({}), frame ({ 0x21, 0xf9, 4, 0, 25, 0, 0, 0 }), frame ({ 0x21, 0xfe, 1, 'x', 0 }),
			      frame ({ 0x21, 0xf9, 4, 0, 0, 1, 0, 0 }), frame ({ 0x21, 0xf9, 4, 0, 0, 0, 0, 0 }) }) {
	gif.insert (gif.end (), part.begin (), part.end ());
    }

    gif.push_back (0x3b);

    CHECK (gifDelays (gif) == std::vector<float> { 0.0f, 0.25f, 0.25f, 2.56f, 0.0f });

    for (size_t cut = 0; cut < gif.size (); cut++) {
	CHECK (gifDelays (std::span (gif).first (cut)).size () <= 5);
    }
}

TEST_CASE ("a sprite sheet is padded to the block of its mipmaps", "[editor]") {
    const auto sizeOf = [] (int count, int width, int height) {
	TextureImage image { width, height, std::vector<uint8_t> (static_cast<size_t> (width) * height * 4, 255) };
	TextureOptions options;

	options.encoding = TextureEncoding::Dxt5;

	const auto file = compileSpriteSheet (std::vector (static_cast<size_t> (count), image), 0.1f, options);
	std::array<uint32_t, 2> size {};

	std::memcpy (size.data (), file.data () + 26, sizeof (size));

	return size;
    };

    CHECK (sizeOf (9, 64, 32) == std::array<uint32_t, 2> { 192, 128 });
    CHECK (sizeOf (12, 64, 32) == std::array<uint32_t, 2> { 256, 128 });
    CHECK (sizeOf (12, 30, 20) == std::array<uint32_t, 2> { 128, 128 });
    CHECK (sizeOf (2, 30, 20) == std::array<uint32_t, 2> { 32, 48 });
}

TEST_CASE ("a puppet's sheet is cut to a mask and the texture channels lie over it as they are", "[editor]") {
    const auto row = [] (const std::vector<uint8_t>& alpha) {
	TextureImage image { static_cast<int> (alpha.size ()), 1, {} };

	for (const uint8_t value : alpha) {
	    image.rgba.insert (image.rgba.end (), { 0, 0, 0, value });
	}

	return image;
    };

    CHECK (sheetAlpha (row ({ 0, 7, 8, 200 })) == std::vector<uint8_t> { 0, 0, 255, 255 });
    CHECK (sheetAlpha (row ({ 0, 7, 8, 200 }), { row ({ 5, 90, 90, 0 }) }) == std::vector<uint8_t> { 5, 90, 255, 255 });

    const TextureCrop crop { 1, 0, 3, 1, 0 };

    CHECK (sheetAlpha (row ({ 0, 255 }), { row ({ 9, 40, 50, 60 }) }, crop) == std::vector<uint8_t> { 40, 255 });
    CHECK_THROWS (sheetAlpha (row ({ 0, 255 }), { row ({ 9, 40 }) }, crop));
}

TEST_CASE ("a PNG level of one column leaves out the filters libpng does", "[editor]") {
    TextureOptions options;

    options.encoding = TextureEncoding::Rgba8888;
    options.mipmaps = false;
    options.nativeAnySize = true;
    options.sourceFile = TextureOptions::SourceFile::Png;

    // resourcecompiler64's files of the same two pictures
    for (const auto& [seeThrough, hash] : { std::pair { false, 0x5c2dc670f254dcd8u }, { true, 0x2693da2af30d035u } }) {
	TextureImage image { 1, 60, {} };

	for (int y = 0; y < image.height; y++) {
	    image.rgba.insert (
		image.rgba.end (),
		{ static_cast<uint8_t> (y * 5 + 3), static_cast<uint8_t> (y * y), static_cast<uint8_t> (y * 11 + 5),
		  static_cast<uint8_t> (seeThrough && y % 3 == 0 ? 128 : 255) }
	    );
	}

	CAPTURE (seeThrough);
	CHECK (WallpaperEngine::Testing::fnv (compileTexture (image, options)) == hash);
    }
}
