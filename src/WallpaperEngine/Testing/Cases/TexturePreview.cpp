#include <catch2/catch_test_macros.hpp>

#include <cstdlib>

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
