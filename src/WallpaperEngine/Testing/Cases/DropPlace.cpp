#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "WallpaperEngine/Editor/DropPlace.h"

using namespace WallpaperEngine::Editor;
using Catch::Approx;

TEST_CASE ("a dropped asset lands on the nearest model", "[editor]") {
    const std::vector<glm::dvec3> walls = { { -1, -1, -10 }, { 1, -1, -10 }, { 0, 2, -10 }, { 0, 2, -5 }, { 1, -1, -5 },
					    { -1, -1, -5 },  { 9, 9, -2 },   { 9, 9, -2 },  { 9, 9, -2 } };

    // the nearer wall is seen from behind
    CHECK (dropPlace ({ 0, 0, 0 }, { 0, 0, -3 }, walls).z == Approx (-5.0));
    CHECK (dropPlace ({ 0, 0, -6 }, { 0, 0, -1 }, walls).z == Approx (-10.0));
    CHECK (dropPlace ({ 5, 0, 0 }, { 0, 0, -1 }, walls).z == Approx (-50.0));
    CHECK (dropPlace ({ 0, 0, 0 }, { 0, 0, 1 }, walls).z == Approx (50.0));
    CHECK (dropPlace ({ 0, 0, 60 }, { 0, 0, -1 }, walls).z == Approx (10.0));

    CHECK (modelCorners ({}).empty ());
    CHECK (modelCorners ({ 'M', 'D', 'L', 'V', '0', '0', '2', '3', '\0' }).empty ());
}
