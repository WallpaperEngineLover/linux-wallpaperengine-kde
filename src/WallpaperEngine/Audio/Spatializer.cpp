#include "Spatializer.h"

#include <algorithm>
#include <cfloat>
#include <cmath>

namespace WallpaperEngine::Audio {
namespace {
    // ma_clamp: a value that is no number (0 / 0 without a minimum distance) comes out as the upper end
    float clamped (float value, float low, float high) {
	const float below = value < high ? value : high;

	return low > below ? low : below;
    }
}

float layoutGain (int channels, bool sideStereo) { return channels == 2 && !sideStereo ? 0.5f : 1.0f; }

std::vector<double> downmixMatrix (const int channels, const bool wav) {
    std::vector<double> matrix (static_cast<size_t> (std::max (channels, 0)) * 2, 0.0);
    const auto pair = [&matrix, channels] (const int left, const double weight) {
	if (left + 1 < channels) {
	    matrix[left] = weight;
	    matrix[channels + left + 1] = weight;
	}
    };

    pair (0, 0.5);

    // miniaudio's map for a WAV of four channels is front, centre, back centre, and its six channel one has side
    // speakers
    switch (channels) {
	case 4:
	    pair (2, wav ? 0.0 : 0.5);
	    break;
	case 5:
	    pair (3, 0.5);
	    break;
	case 6:
	    pair (4, wav ? 1.0 : 0.5);
	    break;
	case 7:
	    pair (5, 1.0);
	    break;
	default:
	    if (channels >= 8) {
		pair (4, 0.5);
		pair (6, 1.0);
	    }
	    break;
    }

    return matrix;
}

glm::vec2 spatialGains (const glm::vec3& position, float minDistance, float rolloff) {
    float distance = std::sqrt (position.x * position.x + position.y * position.y + position.z * position.z);
    // SFML never sets a maximum distance, so it stays FLT_MAX
    constexpr float maxDistance = FLT_MAX;
    float gain = 1.0f;

    if (minDistance < maxDistance) {
	gain = minDistance / (minDistance + rolloff * (clamped (distance, minDistance, maxDistance) - minDistance));
    }

    gain = clamped (gain, 0.0f, 1.0f);

    if (!(distance > 0.001f)) {
	return { gain, gain };
    }

    const float inverse = 1 / distance;
    const float x = position.x * inverse;
    // the side speakers point along -x and +x, so the dot product is the x part alone
    const float left = std::max ((-x + 1) * 0.5f, 0.2f);
    const float right = std::max ((x + 1) * 0.5f, 0.2f);

    return { gain * left, gain * right };
}

SpatialGainer::SpatialGainer (int sampleRate) :
    // ma_engine_init: gainSmoothTimeInMilliseconds 0 -> 8, times the rate over 1000 in integers
    m_smooth (static_cast<uint32_t> (8 * sampleRate / 1000)) { }

void SpatialGainer::begin (glm::vec2 target, float master, int frames) {
    const float reached = static_cast<float> (this->m_time) / static_cast<float> (this->m_smooth);

    for (int channel = 0; channel < 2; channel++) {
	const float old = this->m_old[channel];

	this->m_old[channel] = old + (this->m_new[channel] - old) * reached;
	this->m_new[channel] = target[channel];
    }

    this->m_time = this->m_time == UINT32_MAX ? this->m_smooth : 0;
    this->m_interpolating = this->m_time < this->m_smooth;
    this->m_frames = frames;
    this->m_index = 0;

    if (!this->m_interpolating) {
	this->m_flat = glm::vec2 (this->m_new[0], this->m_new[1]) * master;
    } else {
	const float a = static_cast<float> (this->m_time) / static_cast<float> (this->m_smooth);
	const float d = 1.0f / static_cast<float> (this->m_smooth);

	for (int channel = 0; channel < 2; channel++) {
	    const float span = (this->m_new[channel] - this->m_old[channel]) * master;

	    this->m_delta[channel] = span * d;
	    this->m_first[channel] = this->m_old[channel] * master + span * a;
	}

	this->m_even = this->m_first;
	this->m_odd = this->m_first + this->m_delta;
    }

    this->m_time = std::min (this->m_time + static_cast<uint32_t> (frames), this->m_smooth);
}

glm::vec2 SpatialGainer::next () {
    if (!this->m_interpolating) {
	return this->m_flat;
    }

    const int index = this->m_index++;

    // an odd chunk's last frame comes from the scalar tail, whose running gain the SSE2 loop never moved
    if ((this->m_frames & 1) != 0 && index == this->m_frames - 1) {
	return this->m_first;
    }

    if ((index & 1) == 0) {
	return this->m_even;
    }

    const glm::vec2 gain = this->m_odd;

    this->m_even += this->m_delta;
    this->m_odd += this->m_delta;
    return gain;
}
}
