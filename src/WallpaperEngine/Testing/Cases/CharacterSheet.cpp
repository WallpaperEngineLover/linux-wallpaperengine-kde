#include <catch2/catch_test_macros.hpp>

#include <algorithm>

#include "WallpaperEngine/Editor/CharacterSheet.h"

using namespace WallpaperEngine::Editor;

namespace {
TextureImage block (int width, int height, uint8_t red, uint8_t green) {
    TextureImage image { width, height, std::vector<uint8_t> (static_cast<size_t> (width) * height * 4, 0) };

    for (size_t i = 0; i < static_cast<size_t> (width) * height; i++) {
	image.rgba[i * 4] = red;
	image.rgba[i * 4 + 1] = green;
	image.rgba[i * 4 + 3] = 255;
    }

    return image;
}

TextureImage ell (int size, int thickness) {
    TextureImage image = block (size, size, 200, 10);

    for (int y = 0; y < size; y++) {
	for (int x = 0; x < size; x++) {
	    if (x >= thickness && y < size - thickness) {
		image.rgba[(static_cast<size_t> (y) * size + x) * 4 + 3] = 0;
	    }
	}
    }

    return image;
}
}

TEST_CASE ("the sheet border is an eighth of the largest limb within 30 and 200") {
    CHECK (sheetBorder ({ block (40, 40, 0, 0) }) == 30);
    CHECK (sheetBorder ({ block (400, 240, 0, 0), block (100, 100, 0, 0) }) == 40);
    CHECK (sheetBorder ({ block (4000, 4000, 0, 0) }) == 200);
}

TEST_CASE ("a padded limb has a halo around the picture and nothing but zeros in it") {
    const int border = 32;
    const auto padded = padLimb (block (20, 20, 90, 30), border, false);

    CHECK (padded.colour.width == 84);
    CHECK (padded.colour.height == 84);
    CHECK (padded.mask[42 * 84 + 42] == 255);
    // in the halo straight above the picture: masked, and as transparent black as the border made it
    CHECK (padded.mask[24 * 84 + 42] == 255);
    CHECK (padded.colour.rgba[(24 * 84 + 42) * 4] == 0);
    CHECK (padded.colour.rgba[(24 * 84 + 42) * 4 + 3] == 0);
    // the halo is grown from the picture, not a rectangle: it takes up more than the picture and less than everything
    size_t masked = 0;

    for (const uint8_t value : padded.mask) {
	masked += value != 0 ? 1 : 0;
    }

    CHECK (masked > 20 * 20);
    CHECK (masked < 84 * 84);
}

TEST_CASE ("a faint alpha of 1 is not part of the silhouette") {
    TextureImage faint = block (20, 20, 1, 1);

    for (size_t i = 0; i < 400; i++) {
	faint.rgba[i * 4 + 3] = 1;
    }

    const auto padded = padLimb (faint, 32, false);

    CHECK (std::count (padded.mask.begin (), padded.mask.end (), uint8_t { 255 }) == 0);
}

TEST_CASE ("the hull closes the notch of a limb") {
    const auto notch = padLimb (ell (300, 40), 30, false);
    const auto hulled = padLimb (ell (300, 40), 30, true);
    const size_t inNotch = static_cast<size_t> (30 + 150) * hulled.colour.width + 30 + 150;

    CHECK (notch.mask[inNotch] == 0);
    CHECK (hulled.mask[inNotch] == 255);
}

TEST_CASE ("packed limbs never share a masked pixel and all of them are on the sheet") {
    std::vector<PaddedLimb> limbs;

    for (const int size : { 60, 40, 40, 25, 70, 10 }) {
	limbs.push_back (padLimb (block (size, size + 7, static_cast<uint8_t> (size), 0), 32));
    }

    const auto sheet = packSheet (limbs);

    REQUIRE (sheet.placements.size () == limbs.size ());

    std::vector<int> used (static_cast<size_t> (sheet.image.width) * sheet.image.height, 0);

    for (const auto& place : sheet.placements) {
	const auto& limb = limbs[place.limb];

	REQUIRE (place.x >= 0);
	REQUIRE (place.y >= 0);
	REQUIRE (place.x + place.width <= sheet.image.width);
	REQUIRE (place.y + place.height <= sheet.image.height);

	for (int y = 0; y < place.height; y++) {
	    for (int x = 0; x < place.width; x++) {
		if (limb.mask[static_cast<size_t> (y) * place.width + x] != 0) {
		    used[static_cast<size_t> (place.y + y) * sheet.image.width + place.x + x]++;
		}
	    }
	}
    }

    for (const int count : used) {
	REQUIRE (count <= 1);
    }

    // the biggest limb starts the sheet, then they follow column by column: the second one is placed in the first
    // column that has room, as far up as it goes
    CHECK (sheet.placements.front ().x == 0);
    CHECK (sheet.placements.front ().y == 0);
    CHECK (sheet.placements.front ().limb == 4);
    CHECK (sheet.image.rgba[((32 + 10) * sheet.image.width + 32 + 10) * 4] == 70);
}

TEST_CASE ("a limb never sits flush against the right or bottom edge of the sheet") {
    // the original scans x below `sheet width - limb width` and y below `sheet height - limb height`, both exclusive
    std::vector<PaddedLimb> limbs;

    for (const int size : { 50, 40, 40, 30 }) {
	limbs.push_back (padLimb (block (size, size + 10, static_cast<uint8_t> (size), 1), 32));
    }

    const auto sheet = packSheet (limbs);

    REQUIRE (sheet.placements.size () == limbs.size ());

    for (size_t i = 1; i < sheet.placements.size (); i++) {
	const auto& place = sheet.placements[i];

	CHECK (place.x + place.width < sheet.image.width);
	CHECK (place.y + place.height < sheet.image.height);
    }
}

TEST_CASE ("limbs without a hull interlock") {
    std::vector<PaddedLimb> limbs;

    limbs.push_back (padLimb (ell (300, 40), 30, false));
    limbs.push_back (padLimb (block (20, 20, 5, 5), 30, false));

    const auto sheet = packSheet (limbs);

    REQUIRE (sheet.placements.size () == 2);
    CHECK (sheet.image.width == limbs[0].colour.width);
    CHECK (sheet.image.height == limbs[0].colour.height);
}

TEST_CASE ("a sheet is made from plain pictures") {
    const auto sheet = makeCharacterSheet ({ block (120, 80, 1, 2), block (60, 90, 3, 4), block (30, 30, 5, 6) });

    REQUIRE (sheet.has_value ());
    CHECK (sheet->placements.size () == 3);
    CHECK (sheet->image.width >= 120 + 2 * 30);
    CHECK (sheet->image.height >= 80 + 2 * 30);
    CHECK (!makeCharacterSheet ({}).has_value ());
    CHECK (!makeCharacterSheet ({ TextureImage {} }).has_value ());
}
