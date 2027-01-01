#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <string>

#include "WallpaperEngine/Editor/ExrFile.h"
#include "WallpaperEngine/Editor/ImageOps.h"
#include "WallpaperEngine/Editor/SheetDepth.h"

using namespace WallpaperEngine::Editor;
using ImageOps::Field;
using ImageOps::Gray;

namespace {
TextureImage disc (int width, int height, int cx, int cy, int radius) {
    TextureImage image { width, height, std::vector<uint8_t> (static_cast<size_t> (width) * height * 4, 0) };

    for (int y = 0; y < height; y++) {
	for (int x = 0; x < width; x++) {
	    if ((x - cx) * (x - cx) + (y - cy) * (y - cy) <= radius * radius) {
		uint8_t* pixel = &image.rgba[(static_cast<size_t> (y) * width + x) * 4];

		pixel[0] = 90;
		pixel[3] = 255;
	    }
	}
    }

    return image;
}

Field ramp (int width, int height) {
    Field made (width, height);

    for (int y = 0; y < height; y++) {
	for (int x = 0; x < width; x++) {
	    made (x, y) = static_cast<float> (x + y) / static_cast<float> (width + height);
	}
    }

    return made;
}
}

TEST_CASE ("an EXR depth map reads back as written", "[editor]") {
    for (const int height : { 16, 37 }) {
	const Field plane = ramp (29, height);
	const auto back = ExrFile::decode (ExrFile::encode (plane));

	REQUIRE (back);
	CHECK (back->width == 29);
	CHECK (back->height == height);
	CHECK (back->at == plane.at);
    }

    CHECK (!ExrFile::decode ({ 1, 2, 3 }));
}

TEST_CASE ("an EXR that points outside itself is refused", "[editor]") {
    const auto file = ExrFile::encode (ramp (4, 4));
    // the header ends with an empty name, the offset of the only block follows
    const std::string last = "screenWindowWidth";
    const auto name = std::search (file.begin (), file.end (), last.begin (), last.end ()) - file.begin ();
    const size_t table = static_cast<size_t> (name) + last.size () + 1 + sizeof ("float") + 4 + 4 + 1;

    for (const uint64_t offset :
	 { ~uint64_t { 0 } - 3, ~uint64_t { 0 }, uint64_t { file.size () }, uint64_t { 1 } << 40 }) {
	auto changed = file;

	for (size_t i = 0; i < 8; i++) {
	    changed[table + i] = static_cast<uint8_t> (offset >> (8 * i));
	}

	CAPTURE (offset);
	CHECK (!ExrFile::decode (changed));
    }

    const std::string window = "dataWindow";
    const auto place = std::search (file.begin (), file.end (), window.begin (), window.end ()) - file.begin ();
    auto wide = file;

    for (size_t i = 0; i < 16; i++) {
	wide[static_cast<size_t> (place) + window.size () + 1 + sizeof ("box2i") + 4 + i]
	    = i % 4 == 3 ? (i < 8 ? 0x80 : 0x7f) : (i < 8 ? 0 : 0xff);
    }

    CHECK (!ExrFile::decode (wide));
}

TEST_CASE ("the labelled distance names the nearest zero pixel", "[editor]") {
    Gray mask (5, 3, 1, 255);

    mask (0, 0) = 0;
    mask (4, 2) = 0;

    ImageOps::Plane<int32_t> labels;
    const Field distance = ImageOps::distanceLabelled (mask, labels);

    CHECK (labels (0, 0) == 1);
    CHECK (labels (4, 2) == 2);
    CHECK (labels (1, 0) == 1);
    CHECK (labels (3, 2) == 2);
    CHECK (distance (2, 0) == Catch::Approx (2.0f));
    CHECK (distance (1, 1) == Catch::Approx (1.4f));
}

TEST_CASE ("pyrDown halves rounding up and keeps a flat plane", "[editor]") {
    const Field flat (7, 5, 1, 0.25f);
    const Field half = ImageOps::pyrDown (flat);

    CHECK (half.width == 4);
    CHECK (half.height == 3);

    for (const float v : half.at) {
	CHECK (v == Catch::Approx (0.25f));
    }
}

TEST_CASE ("a sheet's depth keeps the source depth inside and fills the rest", "[editor]") {
    SheetDepthInput input;

    input.width = 64;
    input.height = 48;
    input.sourceDepth = ramp (64, 48);
    input.images.push_back ({ "sheet_body", disc (64, 48, 30, 24, 15), {} });

    // the packer's placement of the disc: its cut and border, put at the sheet's corner
    const auto packed = packSheet ({ [&] {
	SheetSource source;

	source.id = "sheet_body";
	source.image = input.images[0].image;

	return source;
    }() });

    REQUIRE (packed);
    input.sheet = packed->image;
    input.placements = packed->placements;

    std::string error;
    const auto depth = sheetDepth (input, &error);

    REQUIRE (depth);
    CHECK (depth->width == packed->image.width);

    const auto& p = packed->placements[0];
    const int sx = 30, sy = 24;
    const int dx = sx - p.source.x + p.destination.x, dy = sy - p.source.y + p.destination.y;

    // the middle of the disc is far from its rim: the source depth survives the rim smoothing
    CHECK ((*depth) (dx, dy) == Catch::Approx (input.sourceDepth (sx, sy)).margin (1e-6));

    for (const float v : depth->at) {
	CHECK (v >= 0.0f);
	CHECK (v <= 1.0f);
    }

    input.placements.clear ();
    CHECK (!sheetDepth (input, &error));
    CHECK (error == "The character sheet depth data does not match the packed sheet.");
}
