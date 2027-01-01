#include <catch2/catch_test_macros.hpp>

#include <cmath>

#include "WallpaperEngine/Editor/ForegroundSeparation.h"

using namespace WallpaperEngine::Editor;

namespace {
constexpr int W = 160;
constexpr int H = 120;

bool insideDisc (int x, int y, double radius) { return std::hypot (x - W / 2.0, y - H / 2.0) <= radius; }

TextureImage scene () {
    TextureImage image { W, H, std::vector<uint8_t> (static_cast<size_t> (W) * H * 4, 255) };

    for (int y = 0; y < H; y++) {
	for (int x = 0; x < W; x++) {
	    const size_t at = (static_cast<size_t> (y) * W + x) * 4;
	    const int noise = (x * 7 + y * 13) % 9 - 4;

	    if (insideDisc (x, y, 30)) {
		image.rgba[at] = static_cast<uint8_t> (210 + noise);
		image.rgba[at + 1] = static_cast<uint8_t> (40 + noise);
		image.rgba[at + 2] = static_cast<uint8_t> (40 + noise);
	    } else {
		image.rgba[at] = static_cast<uint8_t> (20 + noise);
		image.rgba[at + 1] = static_cast<uint8_t> (60 + y / 3 + noise);
		image.rgba[at + 2] = static_cast<uint8_t> (170 + x / 8 + noise);
	    }
	}
    }

    return image;
}

std::vector<uint8_t> scribbles () {
    std::vector<uint8_t> marks (static_cast<size_t> (W) * H, 0);

    for (int y = 0; y < H; y++) {
	for (int x = 0; x < W; x++) {
	    if (insideDisc (x, y, 6)) {
		marks[static_cast<size_t> (y) * W + x] = static_cast<uint8_t> (SeparationMark::Foreground);
	    } else if ((x < 12 && y < 12) || (x > W - 13 && y > H - 13)) {
		marks[static_cast<size_t> (y) * W + x] = static_cast<uint8_t> (SeparationMark::Background);
	    }
	}
    }

    return marks;
}

double overlap (const SeparationMask& mask) {
    double both = 0;
    double either = 0;

    for (int y = 0; y < H; y++) {
	for (int x = 0; x < W; x++) {
	    const bool found = mask.alpha[static_cast<size_t> (y) * W + x] >= 128;
	    const bool real = insideDisc (x, y, 30);

	    both += found && real;
	    either += found || real;
	}
    }

    return both / either;
}
}

TEST_CASE ("a few marks separate a flat coloured disc from its background", "[editor][separation]") {
    const auto image = scene ();
    const auto mask = separateForeground (image, scribbles ());

    REQUIRE (mask.width == W);
    REQUIRE (mask.alpha.size () == static_cast<size_t> (W) * H);
    CHECK (overlap (mask) > 0.93);
    CHECK (mask.alpha[static_cast<size_t> (H / 2) * W + W / 2] == 255);
    CHECK (mask.alpha[0] == 0);
}

TEST_CASE ("the border stands for the background when only the foreground is marked", "[editor][separation]") {
    const auto image = scene ();
    auto marks = scribbles ();

    for (auto& mark : marks) {
	mark = mark == static_cast<uint8_t> (SeparationMark::Background) ? 0 : mark;
    }

    CHECK (overlap (separateForeground (image, marks)) > 0.9);
}

TEST_CASE ("without a foreground mark nothing is foreground", "[editor][separation]") {
    const auto image = scene ();
    const std::vector<uint8_t> none;
    const auto mask = separateForeground (image, none);

    CHECK (*std::max_element (mask.alpha.begin (), mask.alpha.end ()) == 0);
    CHECK_THROWS (separateForeground (image, std::vector<uint8_t> (5, 1)));
}

TEST_CASE ("the settings change the mask the way they are named", "[editor][separation]") {
    const auto image = scene ();
    const auto marks = scribbles ();
    SeparationSettings greedy;
    SeparationSettings strict;

    greedy.tolerance = 100;
    strict.tolerance = 0;

    const auto wide = separateForeground (image, marks, greedy);
    const auto narrow = separateForeground (image, marks, strict);
    long long wideSum = 0;
    long long narrowSum = 0;

    for (size_t i = 0; i < wide.alpha.size (); i++) {
	wideSum += wide.alpha[i];
	narrowSum += narrow.alpha[i];
    }

    CHECK (wideSum >= narrowSum);
    CHECK (overlap (separateForeground (image, marks, { 50, 5, 40, 30 })) > 0.9);
    CHECK (overlap (separateForeground (image, marks, { 50, 1, 0, 0 })) > 0.9);
}

TEST_CASE ("the foreground layer and the background picture come from the mask", "[editor][separation]") {
    const auto image = scene ();
    const auto mask = separateForeground (image, scribbles ());
    const auto front = foregroundOf (image, mask);
    const auto hole = backgroundWithout (image, mask, true);
    const auto filled = backgroundWithout (image, mask, false);
    const size_t middle = (static_cast<size_t> (H / 2) * W + W / 2) * 4;
    const size_t corner = 4 * (static_cast<size_t> (3) * W + 3);

    CHECK (front.rgba[middle + 3] == 255);
    CHECK (front.rgba[corner + 3] == 0);
    CHECK (front.rgba[middle] == image.rgba[middle]);
    CHECK (hole.rgba[middle + 3] == 0);
    CHECK (hole.rgba[corner + 3] == 255);

    CHECK (filled.rgba[middle + 3] == 255);
    CHECK (filled.rgba[middle] < 100);
    CHECK (filled.rgba[middle + 2] > 120);
    CHECK (filled.rgba[corner] == image.rgba[corner]);
    CHECK_THROWS (foregroundOf (image, SeparationMask { 2, 2, { 1, 2, 3, 4 } }));
}

TEST_CASE ("The marks of a limb come back from the picture they are kept in", "[editor]") {
    const std::vector<uint8_t> marks { 0, 1, 2, 1 };
    const auto picture = pictureOfMarks (marks, 2, 2);

    // as the original's canvas paints them: nothing, white, black
    CHECK (picture.rgba == std::vector<uint8_t> { 0, 0, 0, 0, 255, 255, 255, 255, 0, 0, 0, 255, 255, 255, 255, 255 });
    CHECK (marksOfPicture (picture) == marks);
    CHECK (marksOfPicture ({ 2, 1, { 255, 255, 255, 100, 10, 200, 10, 200 } }) == std::vector<uint8_t> { 0, 1 });
}
