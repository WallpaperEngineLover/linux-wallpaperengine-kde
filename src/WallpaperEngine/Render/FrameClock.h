#pragma once

#include <algorithm>
#include <limits>

namespace WallpaperEngine::Render {
struct FrameClock {
    float last = 0.0f;
    float delta = 0.0f;

    void update (const float now, const float limit = std::numeric_limits<float>::max ()) {
	if (now == this->last) {
	    return;
	}

	if (this->last > 0.0f) {
	    this->delta = std::min (now - this->last, limit);
	}

	this->last = now;
    }
};
}
