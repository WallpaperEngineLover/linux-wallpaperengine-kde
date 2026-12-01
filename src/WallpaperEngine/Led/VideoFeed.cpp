#include "VideoFeed.h"

#include <algorithm>
#include <cmath>

namespace WallpaperEngine::Led {
using namespace std::chrono_literals;

namespace {
    // the texel (index counted from the frame's bottom row) the exe reads for a grid cell, the arithmetic in floats as
    // the exe has it
    size_t texelOf (const int x, const int y, const int width, const float columnStep, const float rowStep) {
	const float columnOffset = static_cast<float> (x) * columnStep;
	const int row = static_cast<int> (static_cast<float> (y) * rowStep);

	return static_cast<size_t> (static_cast<float> (width * row) + columnOffset);
    }
}

std::vector<int> VideoFeed::sampledRows (const int width, const int height) {
    std::vector<int> rows;

    if (width < 2 || height < 2) {
	return rows;
    }

    const float columnStep = static_cast<float> (width) / static_cast<float> (kFrameWidth);
    const float rowStep = static_cast<float> (height) / static_cast<float> (kFrameHeight);

    for (int x = 0; x < kFrameWidth; x++) {
	for (int y = 0; y < kFrameHeight; y++) {
	    rows.push_back (
		static_cast<int> (texelOf (x, y, width, columnStep, rowStep) / static_cast<size_t> (width))
	    );
	}
    }

    std::ranges::sort (rows);
    rows.erase (std::unique (rows.begin (), rows.end ()), rows.end ());

    return rows;
}

const std::vector<int>& VideoFeed::rows (const int width, const int height) {
    if (width != this->m_rowsWidth || height != this->m_rowsHeight) {
	this->m_rows = sampledRows (width, height);
	this->m_rowsWidth = width;
	this->m_rowsHeight = height;
    }

    return this->m_rows;
}

void VideoFeed::sample (
    const std::span<const uint8_t> rgba, const int width, const int height, const std::span<uint8_t> out
) {
    if (width < 2 || height < 2 || rgba.size () < static_cast<size_t> (width) * height * 4
	|| out.size () < kFrameBytes) {
	return;
    }

    const float columnStep = static_cast<float> (width) / static_cast<float> (kFrameWidth);
    const float rowStep = static_cast<float> (height) / static_cast<float> (kFrameHeight);

    for (int x = 0; x < kFrameWidth; x++) {
	for (int y = 0; y < kFrameHeight; y++) {
	    const size_t read = 4 * texelOf (x, y, width, columnStep, rowStep);
	    const size_t write = 3 * static_cast<size_t> (x + kFrameWidth * (kFrameHeight - y - 1));

	    out[write] = rgba[read];
	    out[write + 1] = rgba[read + 1];
	    out[write + 2] = rgba[read + 2];
	}
    }
}

void VideoFeed::tick (const Clock::time_point now, const FrameSource& source, const Sink& sink) {
    if (!this->m_started) {
	this->m_started = true;
	this->m_nextCapture = now + 750ms;
	this->m_nextBlend = now + 100ms;
	return;
    }

    if (now - this->m_nextCapture > 750ms) {
	this->m_nextCapture = now;
    }

    if (now - this->m_nextBlend > 100ms) {
	this->m_nextBlend = now;
    }

    while (now >= this->m_nextCapture || now >= this->m_nextBlend) {
	if (this->m_nextCapture <= this->m_nextBlend) {
	    this->m_nextCapture += 750ms;
	    int width = 0;
	    int height = 0;

	    if (!source (this->m_frame, width, height)) {
		continue;
	    }

	    sink (this->m_newest);
	    this->m_previous = this->m_newest;
	    this->m_fade = 0.0f;
	    sample (this->m_frame, width, height, this->m_newest);
	} else {
	    this->m_nextBlend += 100ms;
	    this->m_fade = std::fmin (this->m_fade + 0.13333334f, 1.0f);

	    for (size_t i = 0; i < kFrameBytes; i++) {
		const float from = this->m_previous[i];
		const float to = this->m_newest[i];

		this->m_blended[i] = static_cast<uint8_t> (static_cast<int> ((to - from) * this->m_fade + from));
	    }

	    sink (this->m_blended);
	}
    }
}
}
