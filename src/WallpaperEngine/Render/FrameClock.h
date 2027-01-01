#pragma once

#include <algorithm>
#include <limits>

namespace WallpaperEngine::Render {
struct FrameClock {
    double last = 0.0;
    float delta = 0.0f;

    void update (const double now, const float limit = std::numeric_limits<float>::max ()) {
	if (now == this->last) {
	    return;
	}

	if (this->last > 0.0) {
	    this->delta = std::min (static_cast<float> (now - this->last), limit);
	}

	this->last = now;
    }
};
}
