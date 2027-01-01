#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "WallpaperEngine/Editor/CharacterSheet.h"
#include "WallpaperEngine/Editor/ObjectTemplates.h"
#include "WallpaperEngine/Editor/SheetPuppet.h"

using namespace WallpaperEngine::Editor;

namespace {
TextureImage rect (int width, int height, int x0, int y0, int x1, int y1, uint8_t red = 120, uint8_t alpha = 255) {
    TextureImage image { width, height, std::vector<uint8_t> (static_cast<size_t> (width) * height * 4, 0) };

    for (int y = y0; y <= y1; y++) {
	for (int x = x0; x <= x1; x++) {
	    uint8_t* pixel = &image.rgba[(static_cast<size_t> (y) * width + x) * 4];

	    pixel[0] = red;
	    pixel[1] = 80;
	    pixel[2] = 40;
	    pixel[3] = alpha;
	}
    }

    return image;
}

SheetSource source (std::string id, TextureImage image) {
    SheetSource made;

    made.id = std::move (id);
    made.image = std::move (image);
    made.anchor = true;

    return made;
}

bool rectIs (const SheetRect& r, int x, int y, int width, int height) {
    return r.x == x && r.y == y && r.width == width && r.height == height;
}
}

TEST_CASE ("the 2.9 sheet border is a sixteenth of the largest picture within 16 and 100") {
    CHECK (sheetBorder ({ rect (40, 40, 0, 0, 1, 1) }) == 16);
    CHECK (sheetBorder ({ rect (400, 240, 0, 0, 1, 1), rect (100, 100, 0, 0, 1, 1) }) == 20);
    CHECK (sheetBorder ({ rect (4000, 4000, 0, 0, 1, 1) }) == 100);
}

TEST_CASE ("the sheet cut is max - min wide and high, alpha 1 counts") {
    // WE 2.9.74 (probes/sheet_pack.py): the visible rectangle 10..59 x 20..79 is cut to 49 x 59
    const auto cut = SheetDetail::cutVisible (rect (100, 100, 10, 20, 59, 79));

    CHECK (cut.x == 10);
    CHECK (cut.y == 20);
    CHECK (cut.image.width == 49);
    CHECK (cut.image.height == 59);

    auto faint = rect (100, 100, 10, 20, 59, 79);

    faint.rgba[(50 * 100 + 70) * 4 + 3] = 1;
    CHECK (SheetDetail::cutVisible (faint).image.width == 60);
}

TEST_CASE ("a picture with a single visible pixel is refused") {
    std::string error;

    CHECK (!packSheet ({ source ("one", rect (100, 100, 30, 30, 30, 30)) }, &error));
    CHECK (error == "A character sheet component does not contain any visible pixels.");
}

TEST_CASE ("three pictures pack like WE 2.9's packer") {
    // pinned against wallpaperui 2.9.74 under Wine (sheet_driver.c)
    auto body = source ("sheet_body", rect (100, 100, 10, 20, 59, 79));
    auto arm = source ("limb_1", rect (60, 40, 0, 0, 59, 39, 200));
    auto leg = source ("limb_2", rect (30, 90, 5, 5, 24, 84, 0));

    body.pivot = std::array<float, 2> { 0.5f, 0.5f };
    leg.pivot = std::array<float, 2> { 0.25f, 0.75f };

    const auto sheet = packSheet ({ body, arm, leg });

    REQUIRE (sheet);
    CHECK (sheet->border == 16);
    CHECK (sheet->image.width == 123);
    CHECK (sheet->image.height == 143);
    REQUIRE (sheet->placements.size () == 3);

    const auto& first = sheet->placements[0];
    const auto& second = sheet->placements[1];
    const auto& third = sheet->placements[2];

    CHECK (first.id == "sheet_body");
    CHECK (rectIs (first.source, -6, 4, 81, 91));
    CHECK (rectIs (first.destination, 0, 0, 81, 91));
    REQUIRE (first.pivot);
    CHECK ((*first.pivot)[0] == Catch::Approx (0.455284566).epsilon (1e-7));
    CHECK ((*first.pivot)[1] == Catch::Approx (0.321678311).epsilon (1e-7));
    REQUIRE (first.anchor);
    CHECK ((*first.anchor)[0] == Catch::Approx (0.344999999).epsilon (1e-7));
    CHECK ((*first.anchor)[3] == Catch::Approx (0.318181813).epsilon (1e-7));

    CHECK (second.id == "limb_1");
    CHECK (rectIs (second.source, -16, -16, 91, 69));
    CHECK (rectIs (second.destination, 0, 74, 91, 69));
    CHECK (!second.pivot);

    CHECK (third.id == "limb_2");
    CHECK (rectIs (third.source, -11, -11, 50, 111));
    CHECK (rectIs (third.destination, 73, 0, 50, 111));
    REQUIRE (third.pivot);
    CHECK ((*third.pivot)[0] == Catch::Approx (0.743902445).epsilon (1e-7));
    CHECK ((*third.pivot)[1] == Catch::Approx (0.54895103).epsilon (1e-7));
}

TEST_CASE ("a reserved picture keeps its whole reservation and the sheet is not cut again") {
    auto layer = source ("layer", rect (40, 40, 0, 0, 39, 39));

    layer.offsetX = 100;
    layer.offsetY = 50;
    layer.reservation = { 80, 40, 90, 70 };

    const auto sheet = packSheet ({ layer });

    REQUIRE (sheet);

    // the padded picture (100 - 16 .. 100 + 39 + 16) joined with the reservation grown by the border
    CHECK (rectIs (sheet->placements[0].source, 64, 24, 122, 102));
    CHECK (sheet->image.width == 122);
    CHECK (sheet->image.height == 102);
}

TEST_CASE ("a locked layout keeps known placements and stacks new pictures at its right") {
    const auto first = packSheet ({ source ("a", rect (100, 100, 10, 20, 59, 79)) });

    REQUIRE (first);

    LockedSheet locked { first->image.width, first->image.height, first->placements };
    std::string error;
    const auto again = packSheet (
	{ source ("a", rect (100, 100, 10, 20, 59, 79)), source ("b", rect (30, 30, 0, 0, 29, 29)) }, &error, &locked
    );

    REQUIRE (again);
    CHECK (rectIs (again->placements[0].destination, 0, 0, 81, 91));
    CHECK (again->placements[1].destination.x == 81);
    CHECK (again->placements[1].destination.y == 0);

    locked.placements[0].destination.x = -40;
    CHECK (!packSheet ({ source ("a", rect (100, 100, 10, 20, 59, 79)) }, &error, &locked));
    CHECK (error == "The locked character sheet cannot grow left or upward.");
}

TEST_CASE ("the halo of a small picture is the hull dilated by the border") {
    TextureImage padded = rect (60, 60, 20, 20, 39, 39);

    for (int y = 20; y < 30; y++) {
	for (int x = 30; x < 40; x++) {
	    padded.rgba[(static_cast<size_t> (y) * 60 + x) * 4 + 3] = 0;
	}
    }

    const auto open = SheetDetail::halo (padded, 3, false);
    const auto filled = SheetDetail::halo (padded, 3, true);

    CHECK (open[static_cast<size_t> (26) * 60 + 34] == 0);
    CHECK (filled[static_cast<size_t> (26) * 60 + 34] != 0);
    CHECK (filled[static_cast<size_t> (22) * 60 + 36] == 0);
    CHECK (filled[static_cast<size_t> (20) * 60 + 19] != 0);
    CHECK (filled[static_cast<size_t> (20) * 60 + 18] == 0);
}

TEST_CASE ("a puppet sheet puts a bone at every limb pivot and moves it back to the source") {
    auto body = source ("sheet_body", rect (100, 100, 10, 20, 59, 79));
    auto arm = source ("limb_1", rect (100, 100, 60, 30, 89, 49, 200));

    arm.pivot = std::array<float, 2> { 0.6f, 0.4f };

    const auto sheet = packSheet ({ body, arm });

    REQUIRE (sheet);

    const std::vector<SheetLimb> limbs { { "sheet_body", "", "Body", std::nullopt, false },
					 { "limb_1", "sheet_body", "Arm", std::array<float, 2> { 0.6f, 0.4f },
					   false } };
    std::string error;
    const auto puppet = sheetPuppet (limbs, *sheet, 100, 100, &error);

    REQUIRE (puppet);
    REQUIRE (puppet->bones.size () == 2);

    const auto w = static_cast<float> (sheet->image.width), h = static_cast<float> (sheet->image.height);
    const SheetPlacement* placed = nullptr;

    for (const auto& p : sheet->placements) {
	if (p.id == "limb_1") {
	    placed = &p;
	}
    }

    REQUIRE (placed);
    REQUIRE (placed->pivot);

    const auto& bone = puppet->bones[1];

    CHECK (bone.parent == 0);
    CHECK (bone.x == Catch::Approx (w * (*placed->pivot)[0] - w * 0.5f));
    CHECK (bone.y == Catch::Approx (h * 0.5f - h * (*placed->pivot)[1]));
    // back to (0.6, 0.4) of the 100 x 100 source: (10, 10) from its middle
    CHECK (bone.x + bone.shift[0] == Catch::Approx (10.0f));
    CHECK (bone.y + bone.shift[1] == Catch::Approx (10.0f));

    for (size_t i = 0; i < puppet->owner.size (); i++) {
	if (puppet->sheet.rgba[i * 4 + 3] != 0) {
	    CHECK (puppet->owner[i] != 0);
	}
    }

    auto loop = limbs;

    loop[1].parent = "limb_1";
    CHECK (!sheetPuppet (loop, *sheet, 100, 100, &error));
    CHECK (error == "The character sheet limb hierarchy contains a cycle.");
}

TEST_CASE ("smooth joint weights give a limb's vertices near its joint some of the parent bone") {
    // the arm overlaps the body (an underlap): the seam is where the arm ends inside the body
    auto body = source ("sheet_body", rect (200, 120, 20, 20, 119, 99));
    auto arm = source ("limb_1", rect (200, 120, 90, 50, 179, 69, 200));

    arm.pivot = std::array<float, 2> { 0.5f, 0.5f };

    const auto sheet = packSheet ({ body, arm });

    REQUIRE (sheet);

    std::vector<SheetLimb> limbs { { "sheet_body", "", "Body", std::nullopt, false, true },
				   { "limb_1", "sheet_body", "Arm", std::array<float, 2> { 0.5f, 0.5f }, false,
				     true } };
    std::string error;
    const auto puppet = sheetPuppet (limbs, *sheet, 200, 120, &error);

    REQUIRE (puppet);
    REQUIRE (puppet->joints.size () == 1);
    CHECK (puppet->joints[0].parent == 0);
    CHECK (puppet->joints[0].child == 1);
    CHECK (!puppet->joints[0].segments.empty ());
    CHECK (!puppet->joints[0].outside);

    {
	std::vector<std::pair<float, float>> joints;
	std::vector<int> parents;

	for (const auto& bone : puppet->bones) {
	    joints.emplace_back (bone.x, bone.y);
	    parents.push_back (bone.parent);
	}

	const auto samples = PsdPuppet::weights (ObjectTemplates::skeletonPuppet (joints, parents, 2, 0.0, 0), *puppet);
	int shared = 0, armOnly = 0;

	for (const auto& sample : samples) {
	    const std::string ids = sample["indices"], amounts = sample["weights"];

	    if (ids.rfind ("0 1", 0) == 0 && amounts.rfind ("0.00000", 0) != 0) {
		shared++;
	    } else if (ids.rfind ("1 0 0 0", 0) == 0) {
		armOnly++;
	    }
	}

	CHECK (shared > 0);
	CHECK (armOnly > 0);
    }

    limbs[1].smoothJointWeights = false;

    const auto rigid = sheetPuppet (limbs, *sheet, 200, 120, &error);

    REQUIRE (rigid);
    CHECK (rigid->joints.empty ());

    // a background limb sits 100 under its parent in the draw order
    limbs[1].background = true;

    const auto behind = sheetPuppet (limbs, *sheet, 200, 120, &error);

    REQUIRE (behind);
    CHECK (behind->bones[1].priorityOffset == -200);
    CHECK (behind->hints.size () == 2);
}

TEST_CASE ("a sheet update moves old weight samples from the limb's old picture to its new one", "[editor][sheet]") {
    SheetMove move;

    move.oldCorner = { -100.0f, 50.0f };
    move.newCorner = { -150.0f, 60.0f };
    move.limbs["limb_1"] = { SheetRect { 10, 20, 40, 30 }, SheetRect { 100, 50, 80, 15 } };

    // the old picture's corners land on the new one's
    const auto topLeft = move.moved ("limb_1", -90.0f, 30.0f);

    REQUIRE (topLeft);
    CHECK ((*topLeft)[0] == -50.0f);
    CHECK ((*topLeft)[1] == 10.0f);

    const auto bottomRight = move.moved ("limb_1", -50.0f, 0.0f);

    REQUIRE (bottomRight);
    CHECK ((*bottomRight)[0] == 30.0f);
    CHECK ((*bottomRight)[1] == -5.0f);

    // within the margin (2) a point still moves, farther away it is left out
    CHECK (move.moved ("limb_1", -92.0f, 30.0f));
    CHECK (!move.moved ("limb_1", -92.5f, 30.0f));
    CHECK (!move.moved ("limb_1", -70.0f, 32.5f));

    const auto kept = move.moved ("limb_2", 3.0f, 4.0f);

    REQUIRE (kept);
    CHECK ((*kept)[0] == 3.0f);
    CHECK ((*kept)[1] == 4.0f);
}
