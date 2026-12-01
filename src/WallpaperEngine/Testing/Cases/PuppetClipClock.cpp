#include <catch2/catch_test_macros.hpp>

#include "WallpaperEngine/Render/Objects/PuppetRig.h"

using WallpaperEngine::Render::Objects::PuppetAnimationClip;
using WallpaperEngine::Render::Objects::puppetDuration;
using WallpaperEngine::Render::Objects::puppetFrameTime;

// sub_1401A8C10 stores frameCount / fps and 1 / fps; live WE reports 11 for a 330 frame clip at 30 fps, the frame count
// times the frame time is 11.000000953674316
TEST_CASE ("A clip's duration is its frame count over its fps") {
    PuppetAnimationClip clip;
    clip.fps = 30.0f;
    clip.frameCount = 330;

    CHECK (puppetDuration (clip) == 11.0f);
    CHECK (puppetFrameTime (clip) == static_cast<float> (1.0 / 30.0));
    CHECK (
	static_cast<double> (static_cast<float> (1.0 / static_cast<double> (puppetFrameTime (clip))))
	== 29.999998092651367
    );
}
