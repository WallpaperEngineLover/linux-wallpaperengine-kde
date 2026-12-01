#include "DxtEncoder.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>

namespace WallpaperEngine::Editor::Dxt {
namespace {
    constexpr int PADDED = 64;

    // the weighted squared distance of the distinct values to a line of `levels` points from `low` to `high`; the sum
    // stops as soon as it is past `stop` (the best so far), which is then the answer. The original's executable runs
    // this, not its SSE twin, on every machine tried (Wine and the Windows VM): the SSE code sums in four lanes and
    // snaps to the nearest even, which now and then picks other endpoints
    float lineError (
	const float* values, const float* weights, const int count, const float low, const float high, const int levels,
	const float stop
    ) {
	const float step = (high - low) / static_cast<float> (levels - 1);
	const float halfStep = step * 0.5f;
	const float reciprocal = 1.0f / step;
	float sum = 0.0f;

	for (int i = 0; i < count; i++) {
	    const float value = values[i];
	    const float delta = value - low;
	    float snapped;

	    if (delta > 0.0f) {
		snapped = value - high < 0.0f ? std::floor ((delta + halfStep) * reciprocal) * step + low : high;
	    } else {
		snapped = low;
	    }

	    const float difference = value - snapped;

	    sum += (difference * difference) * weights[i];

	    if (sum > stop) {
		return stop;
	    }
	}

	return sum;
    }

    float roundDown (const float value) { return std::floor (value); }

    struct DistinctValues {
	float unique[PADDED] = {};
	float weight[PADDED] = {};
	int count = 0;
    };

    struct EndSearch {
	float low = 0.0f;
	float high = 0.0f;
	float best = 128000.0f;
    };

    DistinctValues distinctValues (const float* data, const bool extremes) {
	float sorted[16];
	DistinctValues values;
	float previous = -2.0f;

	std::memcpy (sorted, data, sizeof (sorted));
	std::sort (sorted, sorted + 16);

	for (float value : sorted) {
	    if (previous == value) {
		if (!extremes || (values.count > 0 && values.unique[values.count - 1] == previous)) {
		    values.weight[values.count - 1] += 1.0f;
		}
	    } else {
		previous = value;

		// with the extra 0 and 255 the values next to them are those two, not part of the search
		if (!extremes
		    || (static_cast<double> (value) > 0.0058823529411764705
			&& static_cast<double> (value) < 0.9941176470588236)) {
		    values.unique[values.count] = value;
		    values.weight[values.count] = 1.0f;
		    values.count++;
		}
	    }
	}

	return values;
    }

    std::array<float, 2> fewValueEnds (const DistinctValues& values) {
	constexpr float SCALE = 256.0f;

	if (values.count == 2) {
	    return { roundDown ((SCALE - 1.0f) * values.unique[0] + 0.5f),
		     roundDown ((SCALE - 1.0f) * values.unique[1] + 0.5f) };
	}

	if (values.count == 1) {
	    const float first = roundDown ((SCALE - 1.0f) * values.unique[0] + 0.5f);

	    return { first, first + 1.0f };
	}

	return { 128.0f, 129.0f };
    }

    void coarseEndSearch (const DistinctValues& values, const int levels, EndSearch& search) {
	float bestLow = 0.0f;
	float bestHigh = 0.0f;
	const float low = search.low;
	const float high = search.high;
	const float top = std::min (1.0f, high + 0.1f);
	const float middle = (low + high) * 0.5f;
	const float highEnd = std::max (middle, high - 0.1f);
	const float lowEnd = std::min (middle, low + 0.1f);

	for (float a = std::max (0.0f, low - 0.1f); lowEnd > a; a += 0.017999999f) { //-V1034
	    for (float b = top; b >= highEnd; b += -0.017999999f) { //-V1034
		const float error = lineError (values.unique, values.weight, values.count, a, b, levels, search.best);

		if (!(search.best <= error)) {
		    bestLow = a;
		    bestHigh = b;
		    search.best = error;
		}
	    }
	}

	search.low = bestLow;
	search.high = bestHigh;
    }

    void fineEndSearch (const DistinctValues& values, const int levels, const float step, EndSearch& search) {
	static const float OFFSETS[3] = { 0.0f, -1.0f, 1.0f };

	for (;;) {
	    float keepLow = search.low;
	    float keepHigh = search.high;
	    int improved = -1;

	    for (int i = 0; i < 9; i++) {
		const float a = std::max (step * OFFSETS[i / 3] + search.low, 0.0f);
		const float b = std::min (step * OFFSETS[i % 3] + search.high, 1.0f);
		const float error = lineError (values.unique, values.weight, values.count, a, b, levels, search.best);
		const float before = search.best;

		if (!(search.best <= error)) {
		    keepLow = a;
		    keepHigh = b;
		    search.best = error;
		}

		if (!(before <= error)) {
		    improved = i;
		}
	    }

	    if (improved == -1) {
		break;
	    }

	    search.low = keepLow;
	    search.high = keepHigh;
	}
    }

    // sub_140133600: the two endpoints (bytes as floats) for the values in 0 .. 1
    std::array<float, 2> findEndpoints (const float* data, const int levels, const bool extremes) {
	constexpr float SCALE = 256.0f;
	const DistinctValues values = distinctValues (data, extremes);
	std::array<float, 2> ends {};

	if (values.count <= 2) {
	    ends = fewValueEnds (values);
	} else {
	    EndSearch search;

	    search.low = values.unique[0];
	    search.high = values.unique[values.count - 1];

	    // the original's condition is `!bits1 || bits2 || 48 / 256 < range`; the first holds for every call of the
	    // editor's import
	    if (48.0f / SCALE < search.high - search.low) {
		coarseEndSearch (values, levels, search);
	    }

	    fineEndSearch (values, levels, 0.60000002f / SCALE, search);

	    ends = { roundDown ((SCALE - 1.0f) * search.low + 0.5f), roundDown ((SCALE - 1.0f) * search.high + 0.5f) };
	}

	if (ends[0] == ends[1]) {
	    ends[1] = ends[1] >= 255.0f ? ends[1] - 1.0f : ends[1] + 1.0f;
	}

	return ends;
    }

    // sub_140137F50 and sub_1401323E0: the values the endpoints make, and the index of the nearest for each pixel
    float pickIndices (
	const float* data, std::array<float, 2>& endpoints, const int levels, const bool extremes,
	std::array<uint8_t, 16>& indices
    ) {
	indices.fill (0);

	if (endpoints[0] == endpoints[1]) {
	    return 0.0f;
	}

	// the larger first for eight values, the smaller first with 0 and 255
	if ((!extremes && endpoints[1] >= endpoints[0]) || (extremes && endpoints[0] > endpoints[1])) {
	    std::swap (endpoints[0], endpoints[1]);
	}

	float codes[16];

	for (float& code : codes) {
	    code = 100000.0f;
	}

	codes[0] = endpoints[0];
	codes[1] = endpoints[1];

	for (int i = 1; i < levels - 1; i++) {
	    codes[i + 1] = (static_cast<float> (levels - 1 - i) * codes[0] + static_cast<float> (i) * codes[1])
		/ static_cast<float> (levels - 1);
	}

	if (extremes) {
	    codes[levels] = 0.0f;
	    codes[levels + 1] = 255.0f;
	}

	for (int i = 0; i < levels; i++) {
	    codes[i] = std::floor (codes[i] + 0.5f);
	}

	const int total = extremes ? levels + 2 : levels;
	const float inverse = 1.0f / 255.0f;

	for (int i = 0; i < total; i++) {
	    codes[i] = inverse * codes[i];
	}

	float error = 0.0f;

	for (int pixel = 0; pixel < 16; pixel++) {
	    float nearest = 10000000.0f;

	    for (int i = 0; i < total; i++) {
		const float difference = data[pixel] - codes[i];
		const float distance = difference * difference;

		if (nearest > distance) {
		    nearest = distance;
		    indices[static_cast<size_t> (pixel)] = static_cast<uint8_t> (i);
		}
	    }

	    error += nearest;
	}

	return error;
    }
}

namespace {
    // The colour search of Compressonator's "X" codec (CompRGBBlock / CompressRGBBlockX of compressonatorxcodec.cpp,
    // MIT licence, (c) AMD and ATI Technologies) as the original's build runs it with the editor's settings: no channel
    // weights, 3D refinement off, one refinement step, the colours as 5:6:5.
    constexpr int MAX_BLOCK = 64;
    constexpr int MAX_POINTS = 16;
    constexpr int RED = 2;
    constexpr int GREEN = 1;
    constexpr int BLUE = 0;
    constexpr float MAX_ERROR = 128000.0f;

    int compareColours (const void* a, const void* b) {
	return *static_cast<const int*> (a) - *static_cast<const int*> (b);
    }

    void
    roundToGrid (float rounded[3][2], const float found[3][2], const float low, const float high, const int bits[3]) {
	for (int channel = 0; channel < 3; channel++) {
	    const auto fine = static_cast<float> (1 << bits[channel]);
	    const auto coarse = static_cast<float> (1 << (8 - bits[channel]));

	    for (int end = 0; end < 2; end++) {
		float value = std::floor (found[channel][end]);

		if (value <= low) {
		    value = low;
		} else {
		    value += std::floor (128.0f / fine) - std::floor (value / fine);
		    value = std::min (value, high);
		}

		rounded[channel][end] = std::floor (value / coarse) * coarse;
	    }
	}
    }

    void decodedEnds (bool& flat, float out[3][2], const float in[3][2], const int bits[3]) {
	flat = true;

	for (int channel = 0; channel < 3; channel++) {
	    flat = flat && in[channel][0] == in[channel][1];
	}

	for (int channel = 0; channel < 3; channel++) {
	    const auto factor = static_cast<float> (1 << bits[channel]);

	    for (int end = 0; end < 2; end++) {
		out[channel][end] = in[channel][end] + std::floor (in[channel][end] / factor);
		out[channel][end] = std::max (out[channel][end], 0.0f);
		out[channel][end] = std::min (out[channel][end], 255.0f);
	    }
	}
    }

    void buildRamp (float ramp[MAX_POINTS], const float ends[2], const int points) {
	static const unsigned ROUNDING[] = { 0, 0, 0, 0, 1, 1, 2, 2, 3 };

	ramp[0] = ends[0];
	ramp[points - 1] = ends[1];

	if (points % 2) {
	    ramp[points] = 1000000.0f;
	}

	for (int e = 1; e < points - 1; e++) {
	    ramp[e] = std::floor (
		(ramp[0] * static_cast<float> (points - 1 - e) + ramp[points - 1] * static_cast<float> (e)
		 + static_cast<float> (ROUNDING[points]))
		/ static_cast<float> (points - 1)
	    );
	}
    }

    float clusterError (
	const float colours[MAX_BLOCK][4], const float counts[MAX_BLOCK], const float ramp[3][MAX_POINTS],
	const int count, const int points, const bool flat
    ) {
	float error = 0.0f;
	const int used = flat ? 1 : points;

	for (int i = 0; i < count; i++) {
	    float shortest = 99999999999.0f;

	    for (int r = 0; r < used; r++) {
		const float distance = (colours[i][RED] - ramp[RED][r]) * (colours[i][RED] - ramp[RED][r])
		    + (colours[i][GREEN] - ramp[GREEN][r]) * (colours[i][GREEN] - ramp[GREEN][r])
		    + (colours[i][BLUE] - ramp[BLUE][r]) * (colours[i][BLUE] - ramp[BLUE][r]);

		if (distance < shortest) {
		    shortest = distance;
		}
	    }

	    error += shortest * counts[i];
	}

	return error;
    }

    void rebuildRamps (
	bool& flat, float decoded[3][2], float ramp[3][MAX_POINTS], const float current[3][2], const int points,
	const int bits[3]
    ) {
	decodedEnds (flat, decoded, current, bits);

	for (int c = 0; c < 3; c++) {
	    buildRamp (ramp[c], decoded[c], points);
	}
    }

    void errorsOfOtherChannels (
	float others[MAX_POINTS][MAX_BLOCK], const float ramp[3][MAX_POINTS], const float colours[MAX_BLOCK][4],
	const int channel, const int count, const int points
    ) {
	const int first = channel == RED ? GREEN : RED;
	const int second = channel == BLUE ? GREEN : BLUE;

	for (int i = 0; i < count; i++) {
	    for (int r = 0; r < points; r++) {
		const float distanceFirst = ramp[first][r] - colours[i][first];
		const float distanceSecond = ramp[second][r] - colours[i][second];

		others[r][i] = distanceFirst * distanceFirst + distanceSecond * distanceSecond;
	    }
	}
    }

    float channelError (
	const float ramp[MAX_POINTS], const float others[MAX_POINTS][MAX_BLOCK], const float colours[MAX_BLOCK][4],
	const float counts[MAX_BLOCK], const int channel, const int count, const int used
    ) {
	float mse = 0.0f;

	for (int k = 0; k < count; k++) {
	    float minimum = 10000000.0f;

	    for (int r = 0; r < used; r++) {
		const float distance = ramp[r] - colours[k][channel];
		const float error = others[r][k] + distance * distance;

		minimum = std::min (minimum, error);
	    }

	    mse += minimum * counts[k];
	}

	return mse;
    }

    float refine (
	float out[3][2], const float in[3][2], const float colours[MAX_BLOCK][4], const float counts[MAX_BLOCK],
	const int count, const int points, const int bits[3], int steps
    ) {
	float ramp[3][MAX_POINTS];

	float factor[3];

	for (int channel = 0; channel < 3; channel++) {
	    factor[channel] = static_cast<float> (1 << (8 - bits[channel]));
	}

	float start[3][2];
	float current[3][2];

	for (int end = 0; end < 2; end++) {
	    for (int channel = 0; channel < 3; channel++) {
		start[channel][end] = current[channel][end] = out[channel][end] = in[channel][end];
	    }
	}

	bool flat = false;
	float decoded[3][2];

	rebuildRamps (flat, decoded, ramp, current, points, bits);

	float best = clusterError (colours, counts, ramp, count, points, flat);

	if (best == 0.0f || steps == 0) {
	    return best;
	}

	float others[MAX_POINTS][MAX_BLOCK];
	const int from = 0 - std::min (steps, 8);
	const int to = std::min (steps, 8);
	static const int ORDER[3] = { RED, GREEN, BLUE };

	for (int turn = 0; turn < 3; turn++) {
	    const int channel = ORDER[turn];

	    if (turn > 0) {
		rebuildRamps (flat, decoded, ramp, current, points, bits);
	    }

	    errorsOfOtherChannels (others, ramp, colours, channel, count, points);

	    float best0 = start[channel][0];
	    float best1 = start[channel][1];

	    for (int i = from; i <= to; i++) {
		for (int j = from; j <= to; j++) {
		    current[channel][0] = std::min (
			std::max (start[channel][0] + static_cast<float> (i) * factor[channel], 0.0f), 255.0f
		    );
		    current[channel][1] = std::min (
			std::max (start[channel][1] + static_cast<float> (j) * factor[channel], 0.0f), 255.0f
		    );

		    decodedEnds (flat, decoded, current, bits);
		    buildRamp (ramp[channel], decoded[channel], points);

		    const float mse
			= channelError (ramp[channel], others, colours, counts, channel, count, flat ? 1 : points);

		    if (mse < best) {
			best0 = current[channel][0];
			best1 = current[channel][1];
			best = mse;
		    }
		}
	    }

	    current[channel][0] = best0;
	    current[channel][1] = best1;
	}

	for (int channel = 0; channel < 3; channel++) {
	    for (int end = 0; end < 2; end++) {
		out[channel][end] = current[channel][end];
	    }
	}

	return best;
    }

    void findAxis (
	float shifted[MAX_BLOCK][4], float direction[3], float centre[3], bool& small, const float unit[MAX_BLOCK][4],
	const float counts[MAX_BLOCK], const int count
    ) {
	float correlation[3] = { 0, 0, 0 };
	float squares[3] = { 0, 0, 0 };

	direction[0] = direction[1] = direction[2] = 0.0f;
	centre[0] = centre[1] = centre[2] = 0.0f;

	float total = 0.0f;

	for (int i = 0; i < count; i++) {
	    centre[0] += unit[i][0] * counts[i];
	    centre[1] += unit[i][1] * counts[i];
	    centre[2] += unit[i][2] * counts[i];
	    total += counts[i];
	}

	centre[0] /= total;
	centre[1] /= total;
	centre[2] /= total;

	for (int i = 0; i < count; i++) {
	    shifted[i][0] = unit[i][0] - centre[0];
	    shifted[i][1] = unit[i][1] - centre[1];
	    shifted[i][2] = unit[i][2] - centre[2];

	    for (int j = 0; j < 3; j++) {
		squares[j] += shifted[i][j] * shifted[i][j] * counts[i];
		correlation[j] += shifted[i][j] * shifted[i][(j + 1) % 3] * counts[i];
	    }
	}

	int widest = 0;
	float widestSquares = 0.0f;
	int used = 0;
	const float epsilon = total * (2.0f / 255.0f) * (2.0f / 255.0f);

	for (int j = 0; j < 3; j++) {
	    if (squares[j] >= epsilon) {
		used++;
	    } else {
		squares[j] = 0.0f;
	    }

	    if (widestSquares < squares[j]) {
		widestSquares = squares[j];
		widest = j;
	    }
	}

	const float epsilon2 = total * 3.0f * (2.0f / 255.0f) * (2.0f / 255.0f);

	small = true;

	for (float square : squares) {
	    small = small && square < epsilon2;
	}

	if (small) {
	    return;
	}

	if (used == 1) {
	    direction[widest] = 1.0f;
	} else if (used == 2) {
	    const int second = squares[(widest + 1) % 3] > 0.0f ? (widest + 1) % 3 : (widest + 2) % 3;
	    const float related = second == (widest + 1) % 3 ? correlation[widest] : correlation[(widest + 2) % 3];

	    direction[second] = related / squares[widest];
	    direction[widest] = 1.0f;
	} else {
	    float maxDet = 100000.0f;

	    for (int j = 0; j < 3; j++) {
		const float det = squares[j] * squares[(j + 1) % 3] - correlation[j] * correlation[j];

		if (maxDet < det) {
		    maxDet = det;
		    widest = j;
		}
	    }

	    float inverse[2][2];
	    float known[2];
	    float solution[2];

	    known[0] = correlation[(widest + 2) % 3];
	    known[1] = correlation[(widest + 1) % 3];
	    inverse[0][0] = squares[(widest + 1) % 3];
	    inverse[1][1] = squares[widest];
	    inverse[1][0] = inverse[0][1] = -correlation[widest];
	    solution[0] = inverse[0][0] * known[0] + inverse[0][1] * known[1];
	    solution[1] = inverse[1][0] * known[0] + inverse[1][1] * known[1];
	    solution[0] /= maxDet;
	    solution[1] /= maxDet;
	    direction[widest] = 1.0f;
	    direction[(widest + 1) % 3] = 1.0f;
	    direction[(widest + 2) % 3] = solution[0] + solution[1];
	}

	float length = direction[0] * direction[0] + direction[1] * direction[1] + direction[2] * direction[2];

	length = std::sqrt (length);

	for (int j = 0; j < 3; j++) {
	    direction[j] = length > 0.0f ? direction[j] / length : 0.0f;
	}
    }

    // the error of a one dimensional ramp over the projected colours (the search above stops as soon as it is worse
    // than `stop`)
    float rampError (
	const float projected[MAX_BLOCK], const float offAxis[MAX_BLOCK], const float scaledCounts[MAX_BLOCK],
	const float stop, const float low, const float high, const int count, const int points
    ) {
	float error = 0.0f;
	const float step = (high - low) / static_cast<float> (points - 1);
	const float halfStep = step * 0.5f;
	const float reciprocal = 1.0f / step;

	for (int i = 0; i < count; i++) {
	    float value;
	    float delta = projected[i] - low;

	    if (delta <= 0) {
		value = low;
	    } else if (projected[i] - high >= 0) {
		value = high;
	    } else {
		value = std::floor ((delta + halfStep) * reciprocal) * step + low;
	    }

	    float difference = projected[i] - value;

	    difference *= difference;
	    error += scaledCounts[i] * difference + offAxis[i];

	    if (stop < error) {
		error = stop;
		break;
	    }
	}

	return error;
    }

    struct RampFit {
	float projected0[MAX_BLOCK] = {};
	float position[2] = {};
	float error = MAX_ERROR;
    };

    void firstAndLast (float found[3][2], const float source[MAX_BLOCK][4], const int count) {
	for (int j = 0; j < 3; j++) {
	    found[j][0] = source[0][j];
	    found[j][1] = source[count - 1][j];
	}
    }

    RampFit fitRamp (
	const float shifted[MAX_BLOCK][4], const float direction[3], const float counts[MAX_BLOCK], const int count,
	const int points
    ) {
	RampFit fit;
	float projected[MAX_BLOCK] = {};
	float offAxis[MAX_BLOCK] = {};
	float scaledCounts[MAX_BLOCK] = {};
	float bounds[2] = { 1000.0f, -1000.0f };

	for (int i = 0; i < count; i++) {
	    fit.projected0[i] = projected[i]
		= shifted[i][0] * direction[0] + shifted[i][1] * direction[1] + shifted[i][2] * direction[2];
	    offAxis[i] = (shifted[i][0] - direction[0] * projected[i]) * (shifted[i][0] - direction[0] * projected[i])
		+ (shifted[i][1] - direction[1] * projected[i]) * (shifted[i][1] - direction[1] * projected[i])
		+ (shifted[i][2] - direction[2] * projected[i]) * (shifted[i][2] - direction[2] * projected[i]);
	    bounds[0] = std::min (bounds[0], projected[i]);
	    bounds[1] = std::max (bounds[1], projected[i]);
	}

	float scale[2];

	scale[0] = bounds[0] - (bounds[1] - bounds[0]) * 0.125f;
	scale[1] = bounds[1] + (bounds[1] - bounds[0]) * 0.125f;

	const float scaleSquared = (scale[1] - scale[0]) * (scale[1] - scale[0]);
	const float overScale = 1.0f / (scale[1] - scale[0]);

	for (int i = 0; i < count; i++) {
	    projected[i] = (projected[i] - scale[0]) * overScale;
	    scaledCounts[i] = counts[i] * scaleSquared;
	}

	for (float& bound : bounds) {
	    bound = (bound - scale[0]) * overScale;
	}

	const float searchStep = 0.025f;
	const float lowStart = (bounds[0] - 2.0f * searchStep > 0.0f) ? bounds[0] - 2.0f * searchStep : 0.0f;
	const float highStart = (bounds[1] + 2.0f * searchStep < 1.0f) ? bounds[1] + 2.0f * searchStep : 1.0f;
	float lowStep = lowStart;

	for (int l = 0; l < 8; l++, lowStep += searchStep) {
	    float highStep = highStart;

	    for (int h = 0; h < 8; h++, highStep -= searchStep) {
		const float error
		    = rampError (projected, offAxis, scaledCounts, fit.error, lowStep, highStep, count, points);

		if (error < fit.error) {
		    fit.error = error;
		    fit.position[0] = lowStep;
		    fit.position[1] = highStep;
		}
	    }
	}

	for (float& k : fit.position) {
	    k = k * (scale[1] - scale[0]) + scale[0];
	}

	return fit;
    }

    void directionFromFit (
	float direction[3], const RampFit& fit, const float shifted[MAX_BLOCK][4], const float counts[MAX_BLOCK],
	const int count, const int points
    ) {
	float indexes[MAX_BLOCK];
	const float* position = fit.position;
	const float step = (position[1] - position[0]) / static_cast<float> (points - 1);
	const float halfStep = step * 0.5f;
	const float reciprocal = 1.0f / step;
	const float overPoints = 1.0f / static_cast<float> (points - 1);
	const float average = static_cast<float> (points - 1) / 2.0f;

	for (int i = 0; i < count; i++) {
	    const float delta = fit.projected0[i] - position[0];

	    if (delta <= 0) {
		indexes[i] = 0.0f;
	    } else if (fit.projected0[i] - position[1] >= 0) {
		indexes[i] = static_cast<float> (points - 1);
	    } else {
		indexes[i] = std::floor ((delta + halfStep) * reciprocal);
	    }

	    indexes[i] = (indexes[i] - average) * overPoints;
	}

	float cross[3] = { 0, 0, 0 };
	float length = 0.0f;

	for (int i = 0; i < count; i++) {
	    const float premultiplied = indexes[i] * counts[i];

	    length += indexes[i] * premultiplied;

	    for (int j = 0; j < 3; j++) {
		cross[j] += shifted[i][j] * premultiplied;
	    }
	}

	direction[0] = direction[1] = direction[2] = 0.0f;

	if (length > 0.0f) {
	    direction[0] = cross[0] / length;
	    direction[1] = cross[1] / length;
	    direction[2] = cross[2] / length;

	    float normal = direction[0] * direction[0] + direction[1] * direction[1] + direction[2] * direction[2];

	    normal = std::sqrt (normal);
	    direction[0] /= normal;
	    direction[1] /= normal;
	    direction[2] /= normal;
	}
    }

    void searchRampEnds (
	float found[3][2], const float shifted[MAX_BLOCK][4], const float axis0[3], const float centre[3],
	const float counts[MAX_BLOCK], const int count, const int points
    ) {
	float bestError = 10000000.0f;
	float bestDirection[3] = {};
	float bestPosition[2] = {};
	float direction[3] = { axis0[0], axis0[1], axis0[2] };

	for (;;) {
	    const RampFit fit = fitRamp (shifted, direction, counts, count, points);

	    if (!(static_cast<double> (fit.error) + 0.001 < static_cast<double> (bestError))) {
		break;
	    }

	    bestError = fit.error;
	    bestDirection[0] = direction[0];
	    bestDirection[1] = direction[1];
	    bestDirection[2] = direction[2];
	    bestPosition[0] = fit.position[0];
	    bestPosition[1] = fit.position[1];

	    directionFromFit (direction, fit, shifted, counts, count, points);
	}

	for (int k = 0; k < 2; k++) {
	    for (int j = 0; j < 3; j++) {
		found[j][k] = (bestPosition[k] * bestDirection[j] + centre[j]) * 255.0f;
	    }
	}
    }

    // CompressRGBBlockX: the end points (in bytes as floats) of a ramp of `points` colours for the distinct colours of
    // a block
    void findColourEnds (
	float result[3][2], const float source[MAX_BLOCK][4], const float counts[MAX_BLOCK], const int count,
	const int points, const int bits[3]
    ) {
	float unit[MAX_BLOCK][4] = {};
	float shifted[MAX_BLOCK][4] = {};
	float found[3][2];

	for (int i = 0; i < count; i++) {
	    for (int j = 0; j < 3; j++) {
		unit[i][j] = source[i][j] / 255.0f;
	    }
	}

	float axis0[3];
	float centre[3];
	bool small = true;

	if (count <= 2) {
	    firstAndLast (found, source, count);
	} else {
	    findAxis (shifted, axis0, centre, small, unit, counts, count);

	    if (small) {
		firstAndLast (found, source, count);
	    } else {
		searchRampEnds (found, shifted, axis0, centre, counts, count, points);
	    }
	}

	float rounded[3][2];

	roundToGrid (rounded, found, 0.0f, 255.0f, bits);
	// the build's one refinement step moves each end by up to one grid cell
	refine (result, rounded, source, counts, count, points, bits, 1);
    }
}

ColourBlock compressColourBlock (const std::array<uint32_t, 16>& pixels, const int points) {
    static const int BITS[3] = { 5, 6, 5 };
    // the bits per channel are indexed by BLUE, GREEN, RED like the colours; red and blue have five
    int bits[3];

    bits[RED] = BITS[0];
    bits[GREEN] = BITS[1];
    bits[BLUE] = BITS[2];

    int words[16];

    for (size_t i = 0; i < 16; i++) {
	words[i] = static_cast<int> (pixels[i] | 0xFF000000u);
    }

    std::qsort (words, 16, sizeof (int), compareColours);

    float counts[MAX_BLOCK] = {};
    float colours[MAX_BLOCK][4] = {};
    int unique = 0;
    int previous = words[0];
    int distinct[16];

    distinct[0] = words[0];
    counts[0] = 1.0f;

    for (int i = 1; i < 16; i++) {
	if (previous != words[i]) {
	    unique++;
	    previous = distinct[unique] = words[i];
	    counts[unique] = 1.0f;
	} else {
	    counts[unique] += 1.0f;
	}
    }

    unique++;

    for (int i = 0; i < unique; i++) {
	const auto word = static_cast<uint32_t> (distinct[i]);

	colours[i][RED] = static_cast<float> ((word >> 16) & 0xFF);
	colours[i][GREEN] = static_cast<float> ((word >> 8) & 0xFF);
	colours[i][BLUE] = static_cast<float> (word & 0xFF);
	colours[i][3] = 255.0f;
    }

    float found[3][2];

    findColourEnds (found, colours, counts, unique, points, bits);

    uint8_t ends[3][2];

    for (int i = 0; i < 3; i++) {
	for (int j = 0; j < 2; j++) {
	    ends[i][j] = static_cast<uint8_t> (found[i][j]);
	}
    }

    const auto packed = [&] (const int end) {
	return static_cast<unsigned> (
	    (ends[RED][end] >> 3) << 11 | (ends[GREEN][end] >> 2) << 5 | (ends[BLUE][end] >> 3)
	);
    };
    unsigned first = 0;
    unsigned second = 1;
    const unsigned c0 = packed (0);
    const unsigned c1 = packed (1);

    if ((!(points & 1) && c0 <= c1) || ((points & 1) && c0 > c1)) {
	first = 1;
	second = 0;
    }

    float ends4[3][2];

    for (int channel = 0; channel < 3; channel++) {
	ends4[channel][0] = static_cast<float> (ends[channel][first]);
	ends4[channel][1] = static_cast<float> (ends[channel][second]);
    }

    bool flat = false;
    float decoded[3][2];

    decodedEnds (flat, decoded, ends4, bits);

    float ramp[3][MAX_POINTS];

    for (int channel = 0; channel < 3; channel++) {
	buildRamp (ramp[channel], decoded[channel], points);
    }

    ColourBlock block;
    const int used = flat ? 1 : points;
    float error = 0.0f;

    for (size_t i = 0; i < 16; i++) {
	const auto red = static_cast<float> ((pixels[i] >> 16) & 0xFF);
	const auto green = static_cast<float> ((pixels[i] >> 8) & 0xFF);
	const auto blue = static_cast<float> (pixels[i] & 0xFF);
	float shortest = 99999999999.0f;
	int index = 0;

	for (int r = 0; r < used; r++) {
	    const float distance = (red - ramp[RED][r]) * (red - ramp[RED][r])
		+ (green - ramp[GREEN][r]) * (green - ramp[GREEN][r]) + (blue - ramp[BLUE][r]) * (blue - ramp[BLUE][r]);

	    if (distance < shortest) {
		shortest = distance;
		index = r;
	    }
	}

	error += shortest;

	// the compressed format's order of the ramp points
	if (index == points - 1) {
	    index = 1;
	} else if (index) {
	    index++;
	}

	block.indices[i] = static_cast<uint8_t> (index);
    }

    block.error = error;
    block.colours[0] = static_cast<uint16_t> (c0);
    block.colours[1] = static_cast<uint16_t> (c1);

    return block;
}

AlphaBlock searchAlpha (const std::array<uint8_t, 16>& alpha, const int levels, const bool extremes) {
    float data[16];

    for (int i = 0; i < 16; i++) {
	data[i] = static_cast<float> (alpha[static_cast<size_t> (i)]) / 255.0f;
    }

    std::array<float, 2> endpoints = findEndpoints (data, levels, extremes);
    AlphaBlock block;

    block.error = pickIndices (data, endpoints, levels, extremes, block.indices);
    block.endpoints = { static_cast<uint8_t> (static_cast<int> (endpoints[0])),
			static_cast<uint8_t> (static_cast<int> (endpoints[1])) };

    return block;
}

std::array<uint8_t, 8> compressAlphaDxt5 (const std::array<uint8_t, 16>& alpha) {
    const AlphaBlock eight = searchAlpha (alpha, 8, false);
    // a perfect eight value block is not tried against the other
    const AlphaBlock six = eight.error == 0.0f ? AlphaBlock {} : searchAlpha (alpha, 6, true);
    const float sixError = eight.error == 0.0f ? std::numeric_limits<float>::max () : six.error;
    const AlphaBlock& chosen = sixError < eight.error ? six : eight;
    std::array<uint8_t, 8> out {};

    out[0] = chosen.endpoints[0];
    out[1] = chosen.endpoints[1];

    uint64_t bits = 0;

    for (size_t i = 0; i < 16; i++) {
	bits |= static_cast<uint64_t> (chosen.indices[i] & 7) << (3 * i);
    }

    for (size_t i = 0; i < 6; i++) {
	out[2 + i] = static_cast<uint8_t> (bits >> (8 * i));
    }

    return out;
}

std::array<uint8_t, 16> compressDxt5 (const std::array<uint32_t, 16>& pixels) {
    std::array<uint8_t, 16> alpha {};

    for (size_t i = 0; i < 16; i++) {
	alpha[i] = static_cast<uint8_t> (pixels[i] >> 24);
    }

    const std::array<uint8_t, 8> alphaBytes = compressAlphaDxt5 (alpha);
    const ColourBlock colour = compressColourBlock (pixels, 4);
    const uint32_t c0 = colour.colours[0];
    const uint32_t c1 = colour.colours[1];
    const uint32_t word = c0 > c1 ? c0 | (c1 << 16) : c1 | (c0 << 16);
    uint32_t indices = 0;

    for (size_t i = 0; i < 16; i++) {
	indices |= static_cast<uint32_t> (colour.indices[i] & 3) << (2 * i);
    }

    std::array<uint8_t, 16> out {};

    std::copy (alphaBytes.begin (), alphaBytes.end (), out.begin ());

    for (size_t i = 0; i < 4; i++) {
	out[8 + i] = static_cast<uint8_t> (word >> (8 * i));
	out[12 + i] = static_cast<uint8_t> (indices >> (8 * i));
    }

    return out;
}

namespace {
    // the colour half of a block: the larger colour is the low half for four colours, the smaller one for three
    std::array<uint8_t, 8> colourBytes (const ColourBlock& colour, const int points) {
	const uint32_t c0 = colour.colours[0];
	const uint32_t c1 = colour.colours[1];
	const bool largerFirst = points == 4 ? c0 > c1 : c0 <= c1;
	const uint32_t word = largerFirst ? c0 | (c1 << 16) : c1 | (c0 << 16);
	uint32_t indices = 0;

	for (size_t i = 0; i < 16; i++) {
	    indices |= static_cast<uint32_t> (colour.indices[i] & 3) << (2 * i);
	}

	std::array<uint8_t, 8> out {};

	for (size_t i = 0; i < 4; i++) {
	    out[i] = static_cast<uint8_t> (word >> (8 * i));
	    out[4 + i] = static_cast<uint8_t> (indices >> (8 * i));
	}

	return out;
    }
}

std::array<uint8_t, 8> compressDxt1 (const std::array<uint32_t, 16>& pixels) {
    const ColourBlock three = compressColourBlock (pixels, 3);
    // a block the three colour search gets exactly right is not tried with four
    const ColourBlock four = three.error == 0.0f ? ColourBlock {} : compressColourBlock (pixels, 4);
    const float fourError = three.error == 0.0f ? std::numeric_limits<float>::max () : four.error;

    return fourError < three.error ? colourBytes (four, 4) : colourBytes (three, 3);
}

std::array<uint8_t, 16> compressDxt3 (const std::array<uint32_t, 16>& pixels) {
    uint64_t alpha = 0;

    for (size_t i = 0; i < 16; i++) {
	const unsigned value = pixels[i] >> 24;
	// the byte path's rounding (the float one of the library's source adds 8 from 128 up; this build's table was
	// read back for all 256 values)
	unsigned four = (value + 7 - (value >> 4)) >> 4;

	if (four > 0xF) {
	    four = 0xF;
	}

	alpha |= static_cast<uint64_t> (four) << (4 * i);
    }

    const std::array<uint8_t, 8> colour = colourBytes (compressColourBlock (pixels, 4), 4);
    std::array<uint8_t, 16> out {};

    for (size_t i = 0; i < 8; i++) {
	out[i] = static_cast<uint8_t> (alpha >> (8 * i));
	out[8 + i] = colour[i];
    }

    return out;
}
}
