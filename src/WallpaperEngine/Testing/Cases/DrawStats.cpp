#include <catch2/catch_test_macros.hpp>

#include "WallpaperEngine/Render/DrawStats.h"

using namespace WallpaperEngine::Render::DrawStats;

namespace {
struct Collecting {
    bool before;

    Collecting () : before (g_collect.exchange (true)) { }

    ~Collecting () { g_collect.store (before); }
};
}

TEST_CASE ("primitives of a draw follow its mode") {
    CHECK (primitivesOf (GL_TRIANGLES, 6) == 2);
    CHECK (primitivesOf (GL_TRIANGLES, 7) == 2);
    CHECK (primitivesOf (GL_TRIANGLE_STRIP, 4) == 2);
    CHECK (primitivesOf (GL_TRIANGLE_STRIP, 2) == 0);
    CHECK (primitivesOf (GL_TRIANGLE_FAN, 5) == 3);
    CHECK (primitivesOf (GL_LINES, 5) == 2);
    CHECK (primitivesOf (GL_LINE_STRIP, 5) == 4);
    CHECK (primitivesOf (GL_POINTS, 9) == 9);
    CHECK (primitivesOf (GL_TRIANGLES, -3) == 0);
}

TEST_CASE ("take hands out the totals once") {
    take ();
    note (GL_TRIANGLES, 3, 1);
    note (GL_TRIANGLE_STRIP, 4, 28);

    const auto first = take ();

    CHECK (first.draws == 2);
    CHECK (first.primitives == 1 + 2 * 28);
    CHECK (take ().draws == 0);
}

TEST_CASE ("programs are counted once each and targets by change") {
    take ();
    g_drawTarget.store (0);
    g_programs.insert (3);
    g_programs.insert (3);
    g_programs.insert (7);
    g_copies.fetch_add (2);

    const auto switchTo = [] (GLuint framebuffer) {
	if (g_drawTarget.exchange (framebuffer) != framebuffer) {
	    g_targetChanges.fetch_add (1);
	}
    };

    switchTo (5);
    switchTo (5);
    switchTo (6);
    switchTo (0);

    const auto totals = take ();

    CHECK (totals.programs == 2);
    CHECK (totals.copies == 2);
    CHECK (totals.targetChanges == 3);
    CHECK (take ().programs == 0);
}

TEST_CASE ("particle systems report their last state, script time is summed per take") {
    const Collecting gathering;

    take ();

    int first = 0;
    int second = 0;

    particleSystem (&first, { 10, 300, 46800, 0.5 });
    particleSystem (&second, { 4, 100, 15600, 0.25 });
    particleSystem (&first, { 12, 300, 46800, 0.75 });
    scriptTime (1'500'000);
    scriptTime (500'000);

    auto totals = take ();

    CHECK (totals.particles == 16);
    CHECK (totals.particleCapacity == 400);
    CHECK (totals.particleBytes == 62400);
    CHECK (totals.particleMilliseconds == 1.0);
    CHECK (totals.scriptMilliseconds == 2.0);

    totals = take ();

    CHECK (totals.particles == 16);
    CHECK (totals.scriptMilliseconds == 0.0);

    forgetParticleSystem (&first);
    forgetParticleSystem (&second);

    CHECK (take ().particles == 0);
}

TEST_CASE ("clipping mask passes are counted until take") {
    take ();
    clippingPass ();
    clippingPass ();
    clippingPass ();

    CHECK (take ().clippingPasses == 3);
    CHECK (take ().clippingPasses == 0);
}
