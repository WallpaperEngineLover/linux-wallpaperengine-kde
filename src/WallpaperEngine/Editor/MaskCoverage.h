#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "PuppetCompiler.h"

namespace WallpaperEngine::Editor {
// Whether any pixel of a mask picture counts as set (red above 5) in a rectangle: a summed area table of the picture
// answers it in four reads. The table takes 4 bytes a pixel, so a picture of more than `maxPixels` is scanned directly
// (what the table replaces), pixel after pixel in the rectangle
class MaskCoverage {
public:
    static constexpr size_t MAX_PIXELS = 32'000'000;

    explicit MaskCoverage (const MaskPicture& picture, size_t maxPixels = MAX_PIXELS) :
	m_picture (picture), m_width (picture.width), m_height (picture.height) {
	if (m_width <= 0 || m_height <= 0
	    || static_cast<size_t> (m_width) * static_cast<size_t> (m_height) > maxPixels) {
	    return;
	}

	const size_t stride = static_cast<size_t> (m_width) + 1;

	m_sums.assign (stride * (static_cast<size_t> (m_height) + 1), 0);

	for (int y = 0; y < m_height; y++) {
	    for (int x = 0; x < m_width; x++) {
		const uint32_t set = isSet (x, y) ? 1 : 0;

		m_sums[(y + 1) * stride + x + 1]
		    = set + m_sums[y * stride + x + 1] + m_sums[(y + 1) * stride + x] - m_sums[y * stride + x];
	    }
	}
    }

    [[nodiscard]] bool anySet (int x0, int x1, int y0, int y1) const {
	x0 = std::max (0, x0);
	y0 = std::max (0, y0);
	x1 = std::min (m_width, x1);
	y1 = std::min (m_height, y1);

	if (x0 >= x1 || y0 >= y1) {
	    return false;
	}

	if (m_sums.empty ()) {
	    for (int x = x0; x < x1; x++) {
		for (int y = y0; y < y1; y++) {
		    if (isSet (x, y)) {
			return true;
		    }
		}
	    }

	    return false;
	}

	const size_t stride = static_cast<size_t> (m_width) + 1;

	return m_sums[y1 * stride + x1] + m_sums[y0 * stride + x0]
	    > m_sums[y0 * stride + x1] + m_sums[y1 * stride + x0];
    }

private:
    // a picture whose pixel data is shorter than its size counts the missing ones as not set
    [[nodiscard]] bool isSet (int x, int y) const {
	const size_t at = (static_cast<size_t> (y) * m_width + x) * 4;

	return at < m_picture.rgba.size () && m_picture.rgba[at] > 5;
    }

    const MaskPicture& m_picture;
    int m_width = 0;
    int m_height = 0;
    std::vector<uint32_t> m_sums;
};
}
