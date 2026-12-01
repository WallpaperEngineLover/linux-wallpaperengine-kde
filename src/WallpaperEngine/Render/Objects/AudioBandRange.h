#pragma once

#include <utility>

namespace WallpaperEngine::Render::Objects {
/**
 * The band range an audio response block samples, as wallpaper64's parser leaves it (sub_1401C1E20, end of the
 * function): start and end are compared as unsigned against 15, so a negative value becomes 15 like one above 15,
 * and an end below the start swaps the two. The sampler (sub_14022A8A0) then reads start..end inclusive.
 */
inline std::pair<int, int> audioBandRange (const int start, const int end) {
    const int first = static_cast<unsigned> (start) < 15u ? start : 15;
    const int last = static_cast<unsigned> (end) < 15u ? end : 15;

    if (last < first) {
	return { last, first };
    }

    return { first, last };
}
}
