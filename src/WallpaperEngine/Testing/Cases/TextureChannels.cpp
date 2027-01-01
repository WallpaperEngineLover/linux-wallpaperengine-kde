#include <catch2/catch_test_macros.hpp>

#include "WallpaperEngine/Editor/TextureChannels.h"

using namespace WallpaperEngine::Editor;

namespace {
TextureImage basePicture (int width, int height) {
    TextureImage image { width, height, std::vector<uint8_t> (static_cast<size_t> (width) * height * 4, 255) };

    for (int y = 0; y < height; y++) {
	for (int x = 0; x < width; x++) {
	    const size_t at = (static_cast<size_t> (y) * width + x) * 4;

	    image.rgba[at] = static_cast<uint8_t> (x * 3);
	    image.rgba[at + 1] = static_cast<uint8_t> (y * 4);
	    image.rgba[at + 2] = 90;
	}
    }

    return image;
}

void paint (TextureImage& image, int x0, int y0, int x1, int y1, uint8_t red) {
    for (int y = y0; y < y1; y++) {
	for (int x = x0; x < x1; x++) {
	    image.rgba[(static_cast<size_t> (y) * image.width + x) * 4] = red;
	}
    }
}
}

TEST_CASE ("the crops of a channel are the rectangles where it differs from the base") {
    const TextureImage base = basePicture (64, 48);
    TextureImage channel = base;

    paint (channel, 5, 5, 11, 10, 7);
    paint (channel, 40, 30, 50, 38, 9);

    const auto crops = channelCrops (base, channel);

    REQUIRE (crops.size () == 2);
    CHECK (crops[0].x0 == 5);
    CHECK (crops[0].y0 == 5);
    CHECK (crops[0].x1 == 11);
    CHECK (crops[0].y1 == 10);
    CHECK (crops[1].x0 == 40);
    CHECK (crops[1].y1 == 38);

    TextureImage faint = base;

    faint.rgba[(10 * 64 + 10) * 4] = static_cast<uint8_t> (faint.rgba[(10 * 64 + 10) * 4] + 1);
    CHECK (channelCrops (base, faint).empty ());

    CHECK (channelCrops (base, basePicture (32, 48)).empty ());
}

TEST_CASE ("an L shaped and a diagonal difference each make one rectangle") {
    const TextureImage base = basePicture (40, 40);
    TextureImage channel = base;

    paint (channel, 5, 5, 6, 15, 7);
    paint (channel, 5, 14, 15, 15, 7);
    paint (channel, 20, 20, 24, 24, 9);
    paint (channel, 24, 24, 28, 28, 9);

    const auto crops = channelCrops (base, channel);

    REQUIRE (crops.size () == 2);
    CHECK (crops[0].x0 == 5);
    CHECK (crops[0].x1 == 15);
    CHECK (crops[0].y1 == 15);
    CHECK (crops[1].x0 == 20);
    CHECK (crops[1].x1 == 28);
    CHECK (crops[1].y1 == 28);
}

TEST_CASE ("the atlas holds the pieces and the elements say where they come from and go") {
    const TextureImage base = basePicture (64, 48);
    TextureImage first = base;
    TextureImage second = base;

    paint (first, 5, 5, 11, 10, 7);
    paint (second, 40, 30, 50, 38, 9);

    const auto atlas = buildChannelAtlas (base, { first, second }, true);

    REQUIRE (atlas.has_value ());
    REQUIRE (atlas->elements.size () == 2);
    REQUIRE (atlas->elements[0].size () == 1);
    REQUIRE (atlas->elements[1].size () == 1);

    const ChannelElement& a = atlas->elements[0][0];
    const ChannelElement& b = atlas->elements[1][0];

    CHECK (a.posX0 == 5.0f);
    CHECK (a.posY0 == 43.0f);
    CHECK (a.posX1 == 11.0f);
    CHECK (a.posY1 == 38.0f);
    CHECK (b.posX0 == 40.0f);
    CHECK (b.posY0 == 18.0f);

    for (const auto& [element, source, rect] :
	 { std::tuple<const ChannelElement&, const TextureImage&, ChannelRect> { a, first, { 5, 5, 11, 10 } },
	   std::tuple<const ChannelElement&, const TextureImage&, ChannelRect> { b, second, { 40, 30, 50, 38 } } }) {
	const int x0 = static_cast<int> (std::lround (element.uvX0 * atlas->image.width));
	const int top = static_cast<int> (std::lround ((1.0f - element.uvY0) * atlas->image.height));

	for (int y = 0; y < rect.y1 - rect.y0; y++) {
	    for (int x = 0; x < rect.x1 - rect.x0; x++) {
		const size_t from = (static_cast<size_t> (rect.y0 + y) * base.width + rect.x0 + x) * 4;
		const size_t to = ((static_cast<size_t> (top) + y) * atlas->image.width + x0 + x) * 4;

		REQUIRE (atlas->image.rgba[to] == source.rgba[from]);
		REQUIRE (atlas->image.rgba[to + 3] == source.rgba[from + 3]);
	    }
	}

	CHECK (element.uvX1 > element.uvX0);
	CHECK (element.uvY1 < element.uvY0);
    }

    std::string error;

    CHECK (!buildChannelAtlas (base, { basePicture (32, 48) }, true, &error).has_value ());
    CHECK (!error.empty ());
}

TEST_CASE ("a channel's picture comes back from the atlas") {
    const TextureImage base = basePicture (64, 48);
    TextureImage channel = base;

    paint (channel, 10, 10, 12, 20, 7);
    paint (channel, 40, 5, 50, 9, 90);

    for (const bool alphaWriting : { true, false }) {
	const auto atlas = buildChannelAtlas (base, { base, channel }, alphaWriting);

	REQUIRE (atlas.has_value ());
	CHECK (channelPicture (base, atlas->image, atlas->elements[1], alphaWriting).rgba == channel.rgba);
	CHECK (channelPicture (base, atlas->image, atlas->elements[0], alphaWriting).rgba == base.rgba);
    }

    // a transposed piece, 2 wide and 3 high in the picture
    TextureImage turned { 3, 2, {} };

    for (uint8_t i = 0; i < 6; i++) {
	turned.rgba.insert (turned.rgba.end (), { i, i, i, 255 });
    }

    const ChannelElement element { true, 4, 40, 6, 37, 0, 1, 1, 0 };
    const TextureImage picture = channelPicture (base, turned, { element }, true);
    const auto red = [&picture] (int x, int y) { return picture.rgba[(static_cast<size_t> (y) * 64 + x) * 4]; };

    CHECK (red (4, 8) == 0);
    CHECK (red (4, 9) == 1);
    CHECK (red (5, 8) == 3);
    CHECK (red (5, 10) == 5);

    // a damaged file: what lies on the picture is drawn, and walking through the rest would take years
    const ChannelElement endless { false, 0, 48, 2e9f, -2e9f, 0, 1, 1, 0 };
    const ChannelElement away { false, -2e9f, 2e9f, -1e30f, 1e30f, 0, 1, 1, 0 };

    CHECK (channelPicture (base, turned, { endless }, true).rgba[4] == 1);
    CHECK (channelPicture (base, turned, { away }, true).rgba == base.rgba);
}

TEST_CASE ("without alpha writing the pixels a channel shares with the base are transparent in the atlas") {
    const TextureImage base = basePicture (64, 48);
    TextureImage channel = base;

    paint (channel, 10, 10, 12, 20, 7);
    paint (channel, 10, 18, 20, 20, 7);

    const auto kept = buildChannelAtlas (base, { channel }, true);
    const auto cleared = buildChannelAtlas (base, { channel }, false);

    REQUIRE (kept.has_value ());
    REQUIRE (cleared.has_value ());

    size_t opaqueKept = 0;
    size_t opaqueCleared = 0;

    for (size_t i = 3; i < kept->image.rgba.size (); i += 4) {
	opaqueKept += kept->image.rgba[i] != 0 ? 1 : 0;
    }

    for (size_t i = 3; i < cleared->image.rgba.size (); i += 4) {
	opaqueCleared += cleared->image.rgba[i] != 0 ? 1 : 0;
    }

    CHECK (opaqueKept == static_cast<size_t> (kept->image.width) * kept->image.height);
    CHECK (opaqueCleared < opaqueKept);
}
