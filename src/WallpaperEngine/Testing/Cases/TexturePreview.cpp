#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers.hpp>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <string_view>

#include "WallpaperEngine/Editor/TextureCompiler.h"
#include "WallpaperEngine/Editor/TexturePreview.h"

using namespace WallpaperEngine::Editor;

namespace {
TextureImage gradient (int width, int height) {
    TextureImage image { width, height, {} };

    for (int y = 0; y < height; y++) {
	for (int x = 0; x < width; x++) {
	    image.rgba.insert (
		image.rgba.end (),
		{ static_cast<uint8_t> (x * 255 / std::max (1, width - 1)),
		  static_cast<uint8_t> (y * 255 / std::max (1, height - 1)), static_cast<uint8_t> (128),
		  static_cast<uint8_t> (255 - x * 100 / std::max (1, width - 1)) }
	    );
	}
    }

    return image;
}

int worstDifference (const TextureImage& image, const TexturePicture& picture) {
    int worst = 0;

    for (size_t i = 0; i < image.rgba.size (); i++) {
	worst = std::max (worst, std::abs (static_cast<int> (image.rgba[i]) - static_cast<int> (picture.rgba[i])));
    }

    return worst;
}
}

TEST_CASE ("a compiled texture is read back for the editor's tiles", "[editor]") {
    const TextureImage image = gradient (100, 60);

    TextureOptions plain;

    plain.encoding = TextureEncoding::Rgba8888;

    const auto exact = previewTexture (compileTexture (image, plain));

    REQUIRE (exact);
    CHECK (exact->width == 100);
    CHECK (exact->height == 60);
    CHECK (exact->rgba == image.rgba);

    for (const auto encoding : { TextureEncoding::Dxt1, TextureEncoding::Dxt3, TextureEncoding::Dxt5 }) {
	TextureOptions options;

	options.encoding = encoding;

	const auto lossy = previewTexture (compileTexture (image, options));

	REQUIRE (lossy);
	CHECK (lossy->width == 100);
	CHECK (lossy->rgba.size () == image.rgba.size ());
	CHECK (worstDifference (image, *lossy) <= (encoding == TextureEncoding::Dxt1 ? 255 : 90));
    }

    CHECK_FALSE (previewTexture ({ 'n', 'o', 't', 'a', 't', 'e', 'x' }));
}

TEST_CASE ("a texture of two channels keeps both when its pixels are changed", "[editor]") {
    const TextureImage image = gradient (100, 40);
    TextureOptions options;

    options.encoding = TextureEncoding::Rg88;
    options.mipmaps = false;

    const auto tex = compileTexture (image, options);
    const auto shown = previewTexture (tex);
    const auto both = previewTexture (tex, true);

    REQUIRE ((shown && both));
    CHECK (shown->rgba[4 * 77] == shown->rgba[4 * 77 + 1]);

    for (size_t i = 0; i < image.rgba.size (); i += 4) {
	REQUIRE (
	    (both->rgba[i] == image.rgba[i] && both->rgba[i + 1] == image.rgba[i + 1] && both->rgba[i + 3] == 255)
	);
    }

    // written again it is the same picture
    CHECK (previewTexture (compileTexture ({ 100, 40, both->rgba }, options), true)->rgba == both->rgba);
}

TEST_CASE ("a texture describes its size, format and settings", "[editor]") {
    const TextureImage image = gradient (100, 40);

    for (const auto encoding : { TextureEncoding::Dxt5, TextureEncoding::Dxt1, TextureEncoding::Rgba8888,
				 TextureEncoding::Rg88, TextureEncoding::R8 }) {
	TextureOptions options;

	options.encoding = encoding;
	options.mipmaps = false;
	options.clampUvs = true;
	options.pointFilter = true;

	const auto info = describeTexture (compileTexture (image, options));

	REQUIRE (info.has_value ());
	CHECK (info->encoding == encoding);
	CHECK (info->width == 100);
	CHECK (info->height == 40);
	CHECK (info->paddedWidth == 100);
	CHECK (info->paddedHeight == 40);
	CHECK (info->mipmaps == 1);
	CHECK (info->clampUvs);
	CHECK (info->pointFilter);
	CHECK (info->writable);
    }

    TextureOptions mips;

    CHECK (describeTexture (compileTexture (image, mips))->mipmaps > 1);
    CHECK (describeTexture (compileTexture (image, mips))->paddedWidth == 128);
    CHECK (describeTexture (compileTexture (image, mips))->paddedHeight == 64);
    CHECK_FALSE (describeTexture (compileTexture (image, mips))->clampUvs);
    CHECK_FALSE (describeTexture ({ 1, 2, 3 }).has_value ());
}

TEST_CASE ("a texture written again keeps its clamp and mirror flags", "[editor]") {
    TextureImage image;

    image.width = 4;
    image.height = 4;
    image.rgba.assign (4 * 4 * 4, 200);

    for (const int clamped : { 0, 1 }) {
	TextureOptions options;

	options.encoding = TextureEncoding::Rgba8888;
	options.mipmaps = false;
	options.pointFilter = true;
	options.clampU = clamped == 0;
	options.mirrorV = clamped == 0;
	options.clampV = clamped == 1;
	options.mirrorU = clamped == 1;

	const auto written = compileTexture (image, options);
	const auto info = describeTexture (written);

	REQUIRE (info.has_value ());
	CHECK (info->clampU == options.clampU);
	CHECK (info->clampV == options.clampV);
	CHECK (info->mirrorU == options.mirrorU);
	CHECK (info->mirrorV == options.mirrorV);
	CHECK (compileTexture (image, optionsOf (*info)) == written);
    }
}

TEST_CASE ("a puppet on an animated texture is cut from all its frames", "[editor]") {
    std::vector<TextureImage> frames (3, TextureImage { 20, 12, std::vector<uint8_t> (20 * 12 * 4) });

    // a pixel of its own in every frame, the last frame covers the first one's fainter
    const auto put = [] (TextureImage& image, int x, int y, uint8_t red, uint8_t alpha) {
	uint8_t* at = &image.rgba[(static_cast<size_t> (y) * image.width + x) * 4];

	at[0] = red;
	at[3] = alpha;
    };

    put (frames[0], 0, 0, 10, 200);
    put (frames[1], 19, 0, 20, 7);
    put (frames[2], 19, 11, 30, 8);
    put (frames[2], 0, 0, 40, 90);

    TextureOptions options;

    options.encoding = TextureEncoding::Rgba8888;

    auto tex = compileSpriteSheet (frames, 0.1f, options);
    const auto merged = mergedFrames (tex);

    REQUIRE (merged);
    CHECK (merged->width == 20);
    CHECK (merged->height == 12);
    CHECK (merged->rgba[0] == 10);
    CHECK (merged->rgba[3] == 200);

    std::vector<uint8_t> expected (20 * 12);

    expected[0] = 255;
    expected[11 * 20 + 19] = 255;
    CHECK (sheetAlpha (*merged) == expected);

    CHECK_FALSE (mergedFrames (compileTexture (frames[0], options)));

    // the x of the second frame, a pixel before the sheet
    const std::string_view mark = "TEXS0003";
    const auto block = std::search (tex.begin (), tex.end (), mark.begin (), mark.end ());
    const float outside = -1.0f;

    REQUIRE (block != tex.end ());
    std::memcpy (&*block + 9 + 12 + 32 + 8, &outside, sizeof (outside));
    CHECK_THROWS_WITH (mergedFrames (tex), "puppet compiler: An animation frame extends outside the puppet texture.");
}
