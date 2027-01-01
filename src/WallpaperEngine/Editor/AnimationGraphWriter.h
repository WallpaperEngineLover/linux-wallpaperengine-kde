#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace WallpaperEngine::Editor {
// a clip as far as state machines are checked against it: `length` in frames, the events' times in seconds with their
// json as the clip carries it
struct GraphClip {
    uint64_t id = 0;
    float fps = 30.0f;
    int length = 0;
    std::vector<std::pair<float, std::string>> events;
};

std::set<std::string> markerNames (const GraphClip& clip);

enum class NameStyle { Trimmed, AsWritten };

/**
 * The tail of an MDLA0007 section that resourcecompiler64 2.9 writes after the clips: the model json's
 * `editor.animationstatemachines`, `blendanimationparameters` and `blendanimations` (`editorJson` is that `editor`
 * object as text), with animation ids turned into indices of `clips`. A machine, parameter or blend animation the
 * compiler refuses is left out, as it does. The names of an .osmodel are kept `AsWritten`.
 */
std::vector<uint8_t> writeAnimationGraph (
    const std::string& editorJson, const std::vector<GraphClip>& clips, NameStyle style = NameStyle::Trimmed
);

struct BlendTriangulation {
    std::vector<std::array<uint32_t, 3>> triangles;
    std::vector<std::array<uint32_t, 2>> outline;
};

/**
 * A 2D blend animation's triangles and outline as the compiler builds them (Bowyer-Watson, then edge flips towards the
 * sample nearest the parameters' defaults, then the convex hull with the samples on it): `points` are the sorted
 * samples normalised to the parameters' ranges, `seed` the sample nearest the defaults. Empty for points it refuses
 * (collinear, a sample in no triangle).
 */
std::optional<BlendTriangulation> triangulateBlend (std::vector<std::array<double, 2>> points, uint32_t seed);
}
