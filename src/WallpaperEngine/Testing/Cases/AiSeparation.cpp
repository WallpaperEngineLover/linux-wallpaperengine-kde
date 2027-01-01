#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <array>
#include <cmath>
#include <cstdlib>

#include "WallpaperEngine/Editor/AiSeparation.h"
#include "WallpaperEngine/Editor/ImageOps.h"

using namespace WallpaperEngine::Editor;
using Catch::Matchers::WithinAbs;

namespace {
// the numbers below are OpenCV 4.4's answers for the same input (WE's version; its 8 bit linear scaling truncates the
// way of the SSE row on every value and reads the edge rows twice with both weights)
ImageOps::Gray ramp (int width, int height) {
    ImageOps::Gray made (width, height);

    for (int i = 0; i < width * height; i++) {
	made.at[static_cast<size_t> (i)] = static_cast<uint8_t> (i * 7 % 256);
    }

    return made;
}

ImageOps::Plane<uint8_t> pattern (int width, int height) {
    ImageOps::Plane<uint8_t> made (width, height, 3);

    for (int y = 0; y < height; y++) {
	for (int x = 0; x < width; x++) {
	    for (int c = 0; c < 3; c++) {
		made (x, y, c) = static_cast<uint8_t> ((x * 37 + y * 91 + c * 53 + x * y * 13) % 256);
	    }
	}
    }

    return made;
}

std::vector<int> rows (const ImageOps::Gray& image) { return { image.at.begin (), image.at.end () }; }

std::vector<int> row (const ImageOps::Plane<uint8_t>& image, int y) {
    return { image.row (y), image.row (y) + image.width * image.channels };
}

TextureImage disc (int width, int height, int radius, uint8_t alphaOutside = 255) {
    TextureImage made { width, height, std::vector<uint8_t> (static_cast<size_t> (width) * height * 4) };

    for (int y = 0; y < height; y++) {
	for (int x = 0; x < width; x++) {
	    uint8_t* pixel = &made.rgba[(static_cast<size_t> (y) * width + x) * 4];
	    const bool inside = std::hypot (x - width / 2.0, y - height / 2.0) <= radius;

	    pixel[0] = inside ? 230 : 20;
	    pixel[1] = inside ? 200 : 60;
	    pixel[2] = inside ? 40 : 150;
	    pixel[3] = inside ? 255 : alphaOutside;
	}
    }

    return made;
}
}

TEST_CASE ("WE's mask operations give OpenCV's numbers", "[editor][separation][imageops]") {
    SECTION ("ellipse kernels") {
	CHECK (rows (ImageOps::ellipse (5)) == std::vector<int> { 0, 0, 1, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1,
								  1, 1, 1, 1, 1, 1, 1, 0, 0, 1, 0, 0 });
	CHECK (rows (ImageOps::ellipse (9)).front () == 0);
	CHECK (ImageOps::ellipse (9) (1, 1) == 1);
	CHECK (ImageOps::ellipse (9) (0, 2) == 0);
    }

    // OpenCV 4 (WE's 4.4) adds the 1, 1.4 and 2.1969 steps in 16 bit fixed point
    SECTION ("the 5x5 chamfer distance") {
	ImageOps::Gray mask (7, 5, 1, 255);

	mask (3, 2) = 0;

	const auto distance = ImageOps::distance (mask);

	CHECK (distance (3, 2) == 0.0f);
	CHECK_THAT (distance (2, 2), WithinAbs (1.0, 1e-4));
	CHECK_THAT (distance (2, 1), WithinAbs (1.4, 1e-4));
	CHECK_THAT (distance (1, 1), WithinAbs (2.1969, 1e-4));
	CHECK_THAT (distance (0, 0), WithinAbs (3.5969, 1e-4));
	CHECK_THAT (distance (0, 2), WithinAbs (3.0, 1e-4));
    }

    SECTION ("area scaling down, by two and up") {
	const auto source = ramp (13, 10);

	CHECK (
	    rows (ImageOps::resizeArea (source, 4, 3))
	    == std::vector<int> { 92, 114, 137, 112, 110, 133, 138, 101, 129, 140, 98, 120 }
	);

	ImageOps::Gray even = ImageOps::cut (source, { 0, 0, 12, 10 });

	CHECK (rows (ImageOps::resizeArea (even, 6, 5)).front () == 49);
	CHECK (rows (ImageOps::resizeArea (even, 6, 5))[11] == 109);

	const auto small = ImageOps::cut (source, { 0, 0, 4, 3 });

	CHECK (rows (ImageOps::resizeArea (small, 7, 5)) == std::vector<int> { 0,   2,   7,   11,  14,  19,  21,
									       30,  32,  37,  41,  44,  50,  51,
									       91,  93,  98,  102, 105, 110, 112,
									       152, 153, 158, 162, 166, 171, 173,
									       182, 184, 189, 193, 196, 201, 203 });
    }

    SECTION ("linear scaling") {
	const auto source = ramp (13, 10);

	CHECK (row (ImageOps::resizeLinear (source, 20, 17), 3) == std::vector<int> { 142, 145, 150, 154, 159, 163, 168,
										      172, 177, 181, 186, 190, 195, 200,
										      204, 209, 181, 93,  79,  83 });
	CHECK (row (ImageOps::resizeLinear (source, 7, 6), 1) == std::vector<int> { 185, 198, 211, 224, 237, 250, 7 });
	CHECK (row (ImageOps::resizeLinear (source, 20, 17), 0) == std::vector<int> { 0,  3,  8,  12, 17, 21, 26,
										      31, 35, 40, 44, 49, 53, 58,
										      62, 67, 71, 76, 81, 84 });
	CHECK (row (ImageOps::resizeLinear (source, 20, 17), 16) == std::vector<int> { 51,  54,  59,  63,  68,
										       72,  77,  82,  86,  91,
										       95,  100, 104, 109, 113,
										       118, 123, 127, 132, 135 });

	const auto colours = pattern (11, 9);
	const auto grown = ImageOps::resizeLinear (colours, 17, 23);

	CHECK (row (grown, 0) == std::vector<int> { 0,   53,  106, 17,  70,  123, 41,  94,  147, 65,  118, 171, 89,
						    142, 195, 113, 166, 219, 137, 190, 243, 161, 214, 176, 185, 238,
						    35,  209, 96,  59,  157, 30,  83,  16,  54,  107, 25,  78,  131,
						    49,  102, 155, 73,  125, 179, 96,  150, 202, 114, 167, 220 });
	CHECK (row (grown, 22) == std::vector<int> { 216, 13,  66,  162, 79,  132, 118, 140, 193, 209, 66,  119, 194,
						     97,  150, 120, 173, 226, 46,  99,  152, 62,  115, 77,  153, 206,
						     3,   78,  132, 94,  79,  132, 110, 171, 224, 36,  111, 164, 112,
						     97,  90,  143, 188, 15,  68,  144, 77,  129, 90,  143, 196 });
    }

    SECTION ("Telea inpainting") {
	const auto colours = pattern (11, 9);
	ImageOps::Gray holes (11, 9);

	for (int y = 3; y < 6; y++) {
	    for (int x = 4; x < 8; x++) {
		holes (x, y) = 255;
	    }
	}

	holes (0, 0) = 255;
	holes (10, 8) = 255;

	const auto painted = ImageOps::inpaintTelea (colours, holes, 3.0);
	std::vector<int> inside;

	for (int y = 0; y < 9; y++) {
	    for (int x = 0; x < 11; x++) {
		for (int c = 0; c < 3 && holes (x, y) != 0; c++) {
		    inside.push_back (painted (x, y, c));
		}
	    }
	}

	CHECK (inside == std::vector<int> { 155, 178, 208, 172, 134, 101, 169, 116, 116, 124, 118, 141, 137, 146,
					    147, 154, 126, 145, 150, 120, 140, 150, 126, 140, 130, 126, 145, 176,
					    103, 134, 159, 113, 142, 151, 105, 134, 156, 120, 132, 167, 108, 129 });

	ImageOps::Gray green (11, 9);

	for (int i = 0; i < 99; i++) {
	    green.at[static_cast<size_t> (i)] = colours.at[static_cast<size_t> (i) * 3 + 1];
	}

	const auto single = ImageOps::inpaintTelea (green, holes, 3.0);
	std::vector<int> one;

	for (size_t i = 0; i < holes.at.size (); i++) {
	    if (holes.at[i] != 0) {
		one.push_back (single.at[i]);
	    }
	}

	CHECK (one == std::vector<int> { 178, 134, 116, 118, 146, 126, 120, 126, 126, 103, 113, 105, 120, 108 });
	CHECK (ImageOps::inpaintTelea (colours, ImageOps::Gray (11, 9), 3.0).at == colours.at);
    }

    SECTION ("median, dilation, blur and the filled circle") {
	const auto source = ramp (13, 10);

	CHECK (
	    row (ImageOps::median (source, 5), 4)
	    == std::vector<int> { 108, 115, 122, 129, 136, 143, 150, 150, 150, 104, 101, 101, 101 }
	);
	CHECK (
	    row (ImageOps::gaussian (source, 11), 5)
	    == std::vector<int> { 125, 127, 130, 134, 138, 140, 140, 137, 131, 124, 117, 113, 111 }
	);
	CHECK (
	    row (ImageOps::gaussian (source, 3), 5)
	    == std::vector<int> { 139, 142, 149, 156, 163, 170, 177, 184, 159, 102, 77, 84, 88 }
	);

	ImageOps::Gray dots (9, 9);

	dots (4, 4) = 255;
	dots (0, 0) = 255;

	const auto grown = ImageOps::dilate (dots, ImageOps::ellipse (5));

	CHECK (row (grown, 2) == std::vector<int> { 255, 0, 0, 0, 255, 0, 0, 0, 0 });
	CHECK (row (grown, 4) == std::vector<int> { 0, 0, 255, 255, 255, 255, 255, 0, 0 });

	ImageOps::Field field (12, 12, 1, 5.0f);

	ImageOps::fillCircle (field, 3, 4, 3, 0.0f);

	const auto zeros = [&field] (int y) {
	    std::vector<int> out;

	    out.reserve (8);
	    for (int x = 0; x < 8; x++) {
		out.push_back (field (x, y) == 0.0f ? 1 : 0);
	    }

	    return out;
	};

	CHECK (zeros (1) == std::vector<int> { 0, 0, 0, 1, 0, 0, 0, 0 });
	CHECK (zeros (4) == std::vector<int> { 1, 1, 1, 1, 1, 1, 1, 0 });
	CHECK (zeros (8) == std::vector<int> { 0, 0, 0, 0, 0, 0, 0, 0 });
    }

    SECTION ("components count from the top left") {
	ImageOps::Gray mask (6, 4);
	ImageOps::Plane<int32_t> labels;

	mask (4, 0) = mask (5, 1) = 255;
	mask (0, 2) = mask (1, 3) = 255;

	CHECK (ImageOps::components (mask, labels) == 3);
	CHECK (labels (5, 1) == 1);
	CHECK (labels (1, 3) == 2);
    }

    SECTION ("8 bit Lab with OpenCV's tables, blue first") {
	const std::vector<std::array<uint8_t, 3>> colours { { 0, 0, 0 },     { 255, 255, 255 }, { 254, 98, 0 },
							    { 12, 200, 77 }, { 30, 30, 31 },    { 128, 0, 255 },
							    { 5, 6, 7 } };
	const std::vector<std::vector<int>> expected { { 0, 128, 128 },  { 255, 128, 128 }, { 119, 165, 45 },
						       { 182, 66, 197 }, { 28, 129, 128 },  { 140, 212, 132 },
						       { 5, 128, 129 } };
	ImageOps::Plane<uint8_t> picture (static_cast<int> (colours.size ()), 1, 3);

	for (size_t i = 0; i < colours.size (); i++) {
	    std::copy (colours[i].begin (), colours[i].end (), &picture (static_cast<int> (i), 0));
	}

	const auto made = ImageOps::lab (picture);

	for (size_t i = 0; i < colours.size (); i++) {
	    const auto x = static_cast<int> (i);

	    CHECK (std::vector<int> { made (x, 0, 0), made (x, 0, 1), made (x, 0, 2) } == expected[i]);
	}
    }

    SECTION ("contours redrawn filled and anti-aliased, holes and islands included") {
	ImageOps::Gray mask (9, 9);

	for (int y = 1; y < 8; y++) {
	    for (int x = 1; x < 8; x++) {
		mask (x, y) = 255;
	    }
	}
	for (int y = 3; y < 6; y++) {
	    for (int x = 3; x < 6; x++) {
		mask (x, y) = 0;
	    }
	}
	mask (4, 4) = 255;

	CHECK (
	    rows (ImageOps::redrawContoursAA (mask))
	    == std::vector<int> { 0,   25,  51,  53,  53,  53,  53,  27,  0,   25,  255, 255, 255, 255, 255, 255, 255,
				  31,  51,  255, 255, 255, 241, 255, 255, 255, 58,  53,  255, 255, 87,  58,  86,  255,
				  255, 58,  53,  255, 255, 58,  4,   51,  255, 255, 58,  53,  255, 255, 84,  54,  81,
				  255, 255, 58,  53,  255, 255, 255, 255, 255, 255, 255, 58,  27,  209, 233, 234, 237,
				  234, 234, 212, 33,  0,   31,  58,  58,  58,  58,  58,  33,  0 }
	);
	CHECK (ImageOps::redrawContoursAA (ImageOps::Gray (4, 4)).at == ImageOps::Gray (4, 4).at);
    }
}

TEST_CASE ("cubic scaling gives OpenCV 4.4's numbers", "[editor][imageops]") {
    using namespace WallpaperEngine::Editor;

    ImageOps::Plane<uint8_t> bytes (7, 5);
    ImageOps::Field field (7, 5);

    for (int y = 0; y < 5; y++) {
	for (int x = 0; x < 7; x++) {
	    bytes (x, y) = static_cast<uint8_t> ((x * 37 + y * 59 + x * y * 11) % 256);
	    field (x, y) = static_cast<float> (bytes (x, y)) / 7.0f - 9.0f;
	}
    }

    CHECK (
	ImageOps::resizeCubic (bytes, 11, 3).at
	== std::vector<uint8_t> { 12, 30,  60,  81,  116, 149, 185, 178, 136, 151, 177, 113, 139, 186, 245, 170, 39,
				  59, 117, 150, 194, 221, 229, 178, 116, 97,  143, 199, 143, 84,  81,  127, 170 }
    );
    CHECK (
	ImageOps::resizeCubic (field, 5, 4).at
	== std::vector<float> { -0x1.d84e2p+2f, 0x1.451754p-2f, 0x1.0f1p+3f,    0x1.d29138p+3f, 0x1.3a626cp+4f,
				0x1.f5674p+1f,  0x1.1cda82p+4f, 0x1.84524ap+3f, 0x1.a3568cp+3f, 0x1.f7e8eep+2f,
				0x1.f553f8p+3f, 0x1.0da2b6p+4f, 0x1.fd6dbp+0f,  0x1.42771cp+3f, 0x1.c504b8p+2f,
				0x1.3fe392p+4f, 0x1.0d36a8p+2f, 0x1.59e5b6p+4f, -0x1.e82fap-6f, 0x1.11ae8ap+4f }
    );
}

TEST_CASE ("WE's separation steps that need no model", "[editor][separation]") {
    const TextureImage picture = disc (64, 48, 12, 0);

    SECTION ("nothing to go by gives an empty mask") {
	AiSeparation separation ("/nonexistent", picture);
	const auto mask = separation.separate ({}, {}, std::nullopt, {});

	CHECK (mask.width == 64);
	CHECK (std::all_of (mask.alpha.begin (), mask.alpha.end (), [] (uint8_t value) { return value == 0; }));
    }

    SECTION ("without segmentation the foreground marks are the mask, cut to the opaque part") {
	AiSeparation separation ("/nonexistent", picture);
	std::vector<uint8_t> marks (64 * 48, 0);
	AiSeparationSettings settings;

	settings.segment = false;
	marks[24 * 64 + 32] = static_cast<uint8_t> (SeparationMark::Foreground);
	marks[0] = static_cast<uint8_t> (SeparationMark::Foreground);
	marks[1] = static_cast<uint8_t> (SeparationMark::Background);

	const auto mask = separation.separate (marks, {}, std::nullopt, settings);

	CHECK (mask.alpha[24 * 64 + 32] == 255);
	// a transparent pixel (alpha 8 or less) never joins
	CHECK (mask.alpha[0] == 0);
	CHECK (std::count (mask.alpha.begin (), mask.alpha.end (), 255) == 1);
    }

    SECTION ("an empty mask leaves the picture as it was") {
	AiSeparation separation ("/nonexistent", picture);

	CHECK (separation.background ({ 64, 48, std::vector<uint8_t> (64 * 48, 0) }).rgba == separation.image ().rgba);
	CHECK_THROWS (separation.background ({ 2, 2, { 0, 0, 0, 0 } }));
    }

    SECTION ("transparent pixels take colours from their surroundings, the rest stays") {
	AiSeparation separation ("/nonexistent", picture);
	const auto& seen = separation.image ().rgba;
	bool changed = false;

	for (size_t i = 0; i < seen.size (); i += 4) {
	    if (picture.rgba[i + 3] > 1) {
		REQUIRE (std::equal (seen.begin () + i, seen.begin () + i + 4, picture.rgba.begin () + i));
	    } else {
		CHECK (seen[i + 3] == 0);
		changed = changed || seen[i] != picture.rgba[i];
	    }
	}

	CHECK (changed);
	CHECK (AiSeparation ("/nonexistent", disc (64, 48, 12)).image ().rgba == disc (64, 48, 12).rgba);
    }

    CHECK_THROWS (AiSeparation ("/nonexistent", TextureImage {}));
}

TEST_CASE ("Puppet sheet separation without a model", "[editor][separation][sheet]") {
    const TextureImage picture = disc (40, 30, 100);
    std::vector<uint8_t> left (40 * 30, 0);

    for (int y = 0; y < 30; y++) {
	for (int x = 0; x < 20; x++) {
	    left[static_cast<size_t> (y) * 40 + x] = 255;
	}
    }

    const SeparationMask cut { 40, 30, left };
    AiSeparation separation ("/nonexistent", picture);
    const auto at = [] (const TextureImage& image, int x, int y) {
	return image.rgba[(static_cast<size_t> (y) * image.width + x) * 4 + 3];
    };

    SECTION ("small closed holes of a sheet's cut are filled, larger or open ones stay") {
	std::vector<uint8_t> marks (40 * 30, static_cast<uint8_t> (SeparationMark::Foreground));
	const auto hole = [&marks] (int x0, int y0, int size) {
	    for (int y = y0; y < y0 + size; y++) {
		for (int x = x0; x < x0 + size; x++) {
		    marks[static_cast<size_t> (y) * 40 + x] = 0;
		}
	    }
	};

	hole (5, 5, 2);
	hole (20, 10, 3);
	hole (0, 20, 2);

	AiSeparationSettings settings;

	settings.segment = false;
	settings.sheet = true;

	const auto filled = separation.separate (marks, {}, std::nullopt, settings).alpha;

	CHECK (filled[5 * 40 + 5] == 255);
	CHECK (filled[10 * 40 + 20] == 0);
	CHECK (filled[20 * 40 + 0] == 0);

	settings.sheet = false;
	CHECK (separation.separate (marks, {}, std::nullopt, settings).alpha[5 * 40 + 5] == 0);
    }

    SECTION ("the full underlap rebuilds the whole layer behind") {
	SheetSettings settings;

	settings.underlapAmount = 100;
	settings.inpaint = false;

	const auto layers = separation.sheetLayers (cut, {}, settings);

	CHECK (at (layers.foreground, 5, 5) == 255);
	CHECK (at (layers.foreground, 30, 5) == 0);

	for (int y = 0; y < 30; y++) {
	    for (int x = 0; x < 40; x++) {
		REQUIRE (at (layers.background, x, y) == 255);
	    }
	}

	CHECK (std::all_of (layers.fill.begin (), layers.fill.end (), [] (uint8_t value) { return value == 0; }));
    }

    SECTION ("without underlap only the seam is covered, a painted underlap adds to it") {
	SheetSettings settings;

	settings.underlapAmount = 0;
	settings.inpaint = false;

	const auto layers = separation.sheetLayers (cut, {}, settings);

	CHECK (at (layers.background, 19, 15) > 0);
	CHECK (at (layers.background, 5, 15) == 0);
	CHECK (at (layers.background, 30, 15) == 255);

	std::vector<uint8_t> painted (40 * 30, 0);

	painted[15 * 40 + 5] = 200;

	const auto withPaint = separation.sheetLayers (cut, painted, settings);

	CHECK (at (withPaint.background, 5, 15) == 200);
	CHECK_THROWS (separation.sheetLayers (cut, { 1, 2, 3 }, settings));
    }

    SECTION ("a background limb rebuilds the cut behind the background instead") {
	SheetSettings settings;

	settings.underlapAmount = 100;
	settings.backgroundLimb = true;
	settings.inpaint = false;

	const auto layers = separation.sheetLayers (cut, {}, settings);

	CHECK (at (layers.foreground, 20, 15) > 0);
	CHECK (at (layers.foreground, 39, 15) == 0);
	CHECK (at (layers.background, 5, 15) == 0);
	CHECK (at (layers.background, 30, 15) == 255);
    }
}

// runs when ONNX Runtime is found and LWE_ASSETS_DIR names WE's assets (assets/datasets has the models)
TEST_CASE ("SAM 2 cuts a disc out from one point and LaMa paints over it", "[editor][separation][onnx]") {
    const char* assets = std::getenv ("LWE_ASSETS_DIR");

    if (assets == nullptr || !AiSeparation::available (assets)) {
	SKIP ("no ONNX Runtime or no models");
    }

    const TextureImage picture = disc (256, 192, 50);
    AiSeparation separation (assets, picture);
    const auto mask = separation.separate ({}, { { 0.5f, 0.5f, true } }, std::nullopt, {});
    int inside = 0, outside = 0, inMask = 0, outMask = 0;

    for (int y = 0; y < 192; y++) {
	for (int x = 0; x < 256; x++) {
	    const bool in = std::hypot (x - 128.0, y - 96.0) <= 50;
	    const bool on = mask.alpha[static_cast<size_t> (y) * 256 + x] != 0;

	    (in ? inside : outside)++;
	    (in ? inMask : outMask) += on ? 1 : 0;
	}
    }

    CHECK (inMask > inside * 9 / 10);
    CHECK (outMask < outside / 50);

    AiSeparationSettings grow;

    grow.maskBias = 6;

    const auto grown = separation.separate ({}, { { 0.5f, 0.5f, true } }, std::nullopt, grow);

    CHECK (
	std::count (grown.alpha.begin (), grown.alpha.end (), 255)
	> std::count (mask.alpha.begin (), mask.alpha.end (), 255)
    );
    CHECK (separation.separate ({}, { { 0.5f, 0.5f, true } }, std::nullopt, {}).alpha == mask.alpha);

    const auto background = separation.background (mask);
    const uint8_t* centre = &background.rgba[(96 * 256 + 128) * 4];

    CHECK (centre[2] > centre[0]);
}
