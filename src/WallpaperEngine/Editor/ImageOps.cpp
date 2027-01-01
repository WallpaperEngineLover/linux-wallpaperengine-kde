#include "ImageOps.h"
#include "AutoMesh.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cfloat>
#include <climits>
#include <cmath>
#include <deque>
#include <map>
#include <type_traits>

namespace WallpaperEngine::Editor::ImageOps {
namespace {
    constexpr int CoefBits = 11;
    constexpr int CoefScale = 1 << CoefBits;

    int rounded (double value) { return static_cast<int> (std::nearbyint (value)); }

    // the source index and weight pairs of OpenCV's computeResizeAreaTab
    struct Share {
	int to;
	int from;
	float part;
    };

    std::vector<Share> areaTable (int from, int to, double scale) {
	std::vector<Share> made;

	for (int d = 0; d < to; d++) {
	    const double begin = d * scale, end = begin + scale;
	    const double cell = std::min (scale, from - begin);
	    int first = static_cast<int> (std::ceil (begin)), last = static_cast<int> (std::floor (end));

	    last = std::min (last, from - 1);
	    first = std::min (first, last);

	    if (first - begin > 1e-3) {
		made.push_back ({ d, first - 1, static_cast<float> ((first - begin) / cell) });
	    }

	    for (int s = first; s < last; s++) {
		made.push_back ({ d, s, static_cast<float> (1.0 / cell) });
	    }

	    if (end - last > 1e-3) {
		made.push_back ({ d, last, static_cast<float> (std::min (std::min (end - last, 1.0), cell) / cell) });
	    }
	}

	return made;
    }

    struct Taps {
	std::vector<int> index;
	std::vector<float> weight;
	// below `full` both taps are read, from there only the first
	int full = 0;
    };

    // OpenCV's linear coefficients; `area` is the variant INTER_AREA takes when it scales up. Across, the edges are
    // clamped (weight 0 on the first or last column); down (`rows`) the weight stays and the rows are clipped instead,
    // so an edge row is read twice with both weights
    Taps linearTaps (int from, int to, double inverse, bool area, bool rows = false) {
	const double scale = 1.0 / inverse;
	Taps made;

	made.full = to;
	made.index.resize (static_cast<size_t> (to));
	made.weight.resize (static_cast<size_t> (to));

	for (int d = 0; d < to; d++) {
	    int s;
	    float f;

	    if (area) {
		s = static_cast<int> (std::floor (d * scale));
		f = static_cast<float> ((d + 1) - (s + 1) * inverse);
		f = f <= 0 ? 0.0f : f - std::floor (f);
	    } else {
		f = static_cast<float> ((d + 0.5) * scale - 0.5);
		s = static_cast<int> (std::floor (f));
		f -= static_cast<float> (s);
	    }

	    if (rows) {
		made.index[static_cast<size_t> (d)] = s;
		made.weight[static_cast<size_t> (d)] = f;
		continue;
	    }

	    if (s < 0) {
		f = 0;
		s = 0;
	    }

	    if (s + 1 >= from) {
		made.full = std::min (made.full, d);

		if (s >= from - 1) {
		    f = 0;
		    s = from - 1;
		}
	    }

	    made.index[static_cast<size_t> (d)] = s;
	    made.weight[static_cast<size_t> (d)] = f;
	}

	return made;
    }

    int16_t fixedWeight (float weight) { return static_cast<int16_t> (rounded (weight * CoefScale)); }

    template <typename T> Plane<T> areaFast (const Plane<T>& from, int width, int height, int sx, int sy) {
	Plane<T> made (width, height, from.channels);
	const int area = sx * sy;
	const float scale = 1.0f / static_cast<float> (area);
	const int cn = from.channels;

	for (int y = 0; y < height; y++) {
	    for (int x = 0; x < width; x++) {
		for (int c = 0; c < cn; c++) {
		    std::conditional_t<std::is_same_v<T, float>, float, int> sum = 0;

		    for (int dy = 0; dy < sy; dy++) {
			for (int dx = 0; dx < sx; dx++) {
			    sum += from (x * sx + dx, y * sy + dy, c);
			}
		    }

		    if constexpr (std::is_same_v<T, float>) {
			made (x, y, c) = sum * scale;
		    } else if (sx == 2 && sy == 2 && (cn == 1 || cn == 3 || cn == 4)) {
			made (x, y, c) = static_cast<T> ((sum + 2) >> 2);
		    } else {
			made (x, y, c) = saturate (static_cast<float> (sum) * scale);
		    }
		}
	    }
	}

	return made;
    }

    bool integerScale (double scale, int& whole) {
	whole = rounded (scale);

	return std::abs (scale - whole) < DBL_EPSILON;
    }

    template <typename T> Plane<T> areaScaled (const Plane<T>& from, int width, int height) {
	const double inverseX = static_cast<double> (width) / from.width,
		     inverseY = static_cast<double> (height) / from.height;
	const double scaleX = 1.0 / inverseX, scaleY = 1.0 / inverseY;

	int wholeX = 0, wholeY = 0;

	if (integerScale (scaleX, wholeX) && integerScale (scaleY, wholeY)) {
	    return areaFast (from, width, height, wholeX, wholeY);
	}

	const auto settled = [] (float value) {
	    if constexpr (std::is_same_v<T, float>) {
		return value;
	    } else {
		return saturate (value);
	    }
	};
	const auto across = areaTable (from.width, width, scaleX);
	const auto down = areaTable (from.height, height, scaleY);
	Plane<T> made (width, height);
	std::vector<float> buffer (static_cast<size_t> (width)), sum (static_cast<size_t> (width), 0.0f);
	int previous = down.empty () ? 0 : down.front ().to;

	for (const Share& row : down) {
	    const T* source = from.row (row.from);

	    std::fill (buffer.begin (), buffer.end (), 0.0f);

	    for (const Share& column : across) {
		buffer[static_cast<size_t> (column.to)] += static_cast<float> (source[column.from]) * column.part;
	    }

	    if (row.to != previous) {
		T* target = made.row (previous);

		for (int x = 0; x < width; x++) {
		    target[x] = settled (sum[static_cast<size_t> (x)]);
		    sum[static_cast<size_t> (x)] = row.part * buffer[static_cast<size_t> (x)];
		}

		previous = row.to;
	    } else {
		for (int x = 0; x < width; x++) {
		    sum[static_cast<size_t> (x)] += row.part * buffer[static_cast<size_t> (x)];
		}
	    }
	}

	T* target = made.row (previous);

	for (int x = 0; x < width; x++) {
	    target[x] = settled (sum[static_cast<size_t> (x)]);
	}

	return made;
    }

    Plane<uint8_t> linear8 (const Plane<uint8_t>& from, int width, int height, bool area) {
	const int cn = from.channels;
	const Taps across = linearTaps (from.width, width, static_cast<double> (width) / from.width, area);
	const Taps down = linearTaps (from.height, height, static_cast<double> (height) / from.height, area, true);
	Plane<uint8_t> made (width, height, cn);
	std::vector<int32_t> first (static_cast<size_t> (width) * cn), second (first.size ());

	const auto horizontal = [&] (int y, std::vector<int32_t>& into) {
	    const uint8_t* source = from.row (y);

	    for (int x = 0; x < width; x++) {
		const int s = across.index[static_cast<size_t> (x)];
		const int16_t a1 = fixedWeight (across.weight[static_cast<size_t> (x)]);
		const int16_t a0 = fixedWeight (1.0f - across.weight[static_cast<size_t> (x)]);

		for (int c = 0; c < cn; c++) {
		    into[static_cast<size_t> (x) * cn + c] = x < across.full
			? source[s * cn + c] * a0 + source[(s + 1) * cn + c] * a1
			: source[s * cn + c] * CoefScale;
		}
	    }
	};

	const int total = width * cn;

	for (int y = 0; y < height; y++) {
	    const int s = down.index[static_cast<size_t> (y)];
	    const int16_t b1 = fixedWeight (down.weight[static_cast<size_t> (y)]);
	    const int16_t b0 = fixedWeight (1.0f - down.weight[static_cast<size_t> (y)]);

	    horizontal (std::clamp (s, 0, from.height - 1), first);
	    horizontal (std::clamp (s + 1, 0, from.height - 1), second);

	    uint8_t* target = made.row (y);

	    // OpenCV 4.4's row (VResizeLinearVec_32s8u and the loop after it): high products of the 16 bit halves
	    for (int x = 0; x < total; x++) {
		const int s0 = first[static_cast<size_t> (x)] >> 4, s1 = second[static_cast<size_t> (x)] >> 4;

		target[x] = static_cast<uint8_t> ((((b0 * s0) >> 16) + ((b1 * s1) >> 16) + 2) >> 2);
	    }
	}

	return made;
    }

    struct CubicTaps {
	std::vector<int> index;
	std::vector<std::array<float, 4>> weight;
    };

    CubicTaps cubicTaps (int from, int to) {
	const double scale = 1.0 / (static_cast<double> (to) / from);
	CubicTaps made;

	for (int d = 0; d < to; d++) {
	    constexpr float A = -0.75f;
	    const auto centre = static_cast<float> ((d + 0.5) * scale - 0.5);
	    const int s = static_cast<int> (std::floor (centre));
	    const float x = centre - static_cast<float> (s);
	    std::array<float, 4> w {};

	    w[0] = ((A * (x + 1) - 5 * A) * (x + 1) + 8 * A) * (x + 1) - 4 * A;
	    w[1] = ((A + 2) * x - (A + 3)) * x * x + 1;
	    w[2] = ((A + 2) * (1 - x) - (A + 3)) * (1 - x) * (1 - x) + 1;
	    w[3] = 1.0f - w[0] - w[1] - w[2];
	    made.index.push_back (s);
	    made.weight.push_back (w);
	}

	return made;
    }

    template <typename T, typename Sum, typename Weight, typename Settle>
    Plane<T> cubic (const Plane<T>& from, int width, int height, const Weight& weightOf, const Settle& settle) {
	const int cn = from.channels;
	const CubicTaps across = cubicTaps (from.width, width), down = cubicTaps (from.height, height);
	Plane<Sum> wide (width, from.height, cn);
	Plane<T> made (width, height, cn);

	for (int y = 0; y < from.height; y++) {
	    const T* source = from.row (y);
	    Sum* target = wide.row (y);

	    for (int x = 0; x < width; x++) {
		for (int c = 0; c < cn; c++) {
		    Sum sum = 0;

		    for (int tap = 0; tap < 4; tap++) {
			const int s = std::clamp (across.index[static_cast<size_t> (x)] - 1 + tap, 0, from.width - 1);

			sum += static_cast<Sum> (source[s * cn + c])
			    * weightOf (across.weight[static_cast<size_t> (x)][static_cast<size_t> (tap)]);
		    }

		    target[x * cn + c] = sum;
		}
	    }
	}

	for (int y = 0; y < height; y++) {
	    std::array<const Sum*, 4> rows {};

	    for (int tap = 0; tap < 4; tap++) {
		rows[static_cast<size_t> (tap)]
		    = wide.row (std::clamp (down.index[static_cast<size_t> (y)] - 1 + tap, 0, from.height - 1));
	    }

	    settle (rows, down.weight[static_cast<size_t> (y)], made.row (y), width * cn);
	}

	return made;
    }

    // a sliding window maximum (or minimum) of one row over [x + begin, x + end), the outside ignored
    void slide (const uint8_t* line, int width, int begin, int end, bool largest, uint8_t* into) {
	std::deque<int> window;
	int next = 0;

	for (int x = 0; x < width; x++) {
	    const int last = std::min (x + end, width);

	    for (; next < last; next++) {
		while (!window.empty ()
		       && (largest ? line[window.back ()] <= line[next] : line[window.back ()] >= line[next])) {
		    window.pop_back ();
		}

		window.push_back (next);
	    }

	    while (!window.empty () && window.front () < x + begin) {
		window.pop_front ();
	    }

	    into[x] = window.empty () ? (largest ? 0 : 255) : line[window.front ()];
	}
    }

    Gray morph (const Gray& from, const Gray& kernel, bool largest) {
	const int cx = kernel.width / 2, cy = kernel.height / 2;
	struct Span {
	    int dy;
	    int begin;
	    int end;
	};
	std::vector<Span> spans;

	for (int ky = 0; ky < kernel.height; ky++) {
	    int begin = -1, end = -1;

	    for (int kx = 0; kx < kernel.width; kx++) {
		if (kernel (kx, ky) != 0) {
		    begin = begin < 0 ? kx : begin;
		    end = kx + 1;
		}
	    }

	    if (begin >= 0) {
		spans.push_back ({ ky - cy, begin - cx, end - cx });
	    }
	}

	Gray made (from.width, from.height, 1, largest ? 0 : 255);

	// rows of the kernel with the same extent slide over the same lines
	std::ranges::stable_sort (spans, {}, [] (const Span& span) { return std::pair (span.begin, span.end); });

	Gray slid (from.width, from.height);

	for (size_t i = 0; i < spans.size (); i++) {
	    const Span& span = spans[i];

	    if (i == 0 || spans[i - 1].begin != span.begin || spans[i - 1].end != span.end) {
		for (int y = 0; y < from.height; y++) {
		    slide (from.row (y), from.width, span.begin, span.end, largest, slid.row (y));
		}
	    }

	    for (int y = std::max (0, -span.dy); y < std::min (from.height, from.height - span.dy); y++) {
		const uint8_t* line = slid.row (y + span.dy);
		uint8_t* target = made.row (y);

		for (int x = 0; x < from.width; x++) {
		    target[x] = largest ? std::max (target[x], line[x]) : std::min (target[x], line[x]);
		}
	    }
	}

	return made;
    }

    // OpenCV's getGaussianKernelBitExact + getGaussianKernelFixedPoint_ED: 8 fraction bits, the error carried
    // forward, the centre takes the rest
    std::vector<uint16_t> gaussianTaps (int size) {
	std::vector<double> weights (static_cast<size_t> (size));

	if (size == 3) {
	    weights = { 0.25, 0.5, 0.25 };
	} else if (size == 5) {
	    weights = { 0.0625, 0.25, 0.375, 0.25, 0.0625 };
	} else if (size == 7) {
	    weights = { 0.03125, 0.109375, 0.21875, 0.28125, 0.21875, 0.109375, 0.03125 };
	} else {
	    const double sigma = 0.3 * ((size - 1) * 0.5 - 1) + 0.8;
	    const double mean = (size - 1) * 0.5, factor = -0.5 / (sigma * sigma);
	    double sum = 0;

	    for (int i = 0; i < size; i++) {
		const double x = i - mean;

		weights[static_cast<size_t> (i)] = std::exp (x * x * factor);
		sum += weights[static_cast<size_t> (i)];
	    }

	    sum = 1.0 / sum;

	    for (double& weight : weights) {
		weight *= sum;
	    }
	}

	std::vector<uint16_t> made (static_cast<size_t> (size));
	double error = 0;
	int64_t total = 0;

	for (int i = 0; i < size / 2; i++) {
	    const double adjusted = weights[static_cast<size_t> (i)] * 256.0 + error;
	    const auto value = static_cast<int64_t> (std::nearbyint (adjusted));

	    error = adjusted - static_cast<double> (value);
	    made[static_cast<size_t> (i)] = made[static_cast<size_t> (size - 1 - i)] = static_cast<uint16_t> (value);
	    total += value;
	}

	made[static_cast<size_t> (size / 2)] = static_cast<uint16_t> (256 - total * 2);

	return made;
    }
}

uint8_t saturate (float value) {
    return static_cast<uint8_t> (std::clamp (static_cast<int> (std::nearbyint (value)), 0, 255));
}

Gray resizeArea (const Gray& from, int width, int height) {
    if (from.width == width && from.height == height) {
	return from;
    }

    return width > from.width || height > from.height ? linear8 (from, width, height, true)
						      : areaScaled (from, width, height);
}

Field resizeArea (const Field& from, int width, int height) {
    return from.width == width && from.height == height ? from : areaScaled (from, width, height);
}

Plane<uint8_t> resizeLinear (const Plane<uint8_t>& from, int width, int height) {
    if (from.width == width && from.height == height) {
	return from;
    }

    int wholeX = 0, wholeY = 0;
    const double scaleX = 1.0 / (static_cast<double> (width) / from.width);
    const double scaleY = 1.0 / (static_cast<double> (height) / from.height);

    if (integerScale (scaleX, wholeX) && integerScale (scaleY, wholeY) && wholeX == 2 && wholeY == 2) {
	return areaFast (from, width, height, 2, 2);
    }

    return linear8 (from, width, height, false);
}

Field resizeLinear (const Field& from, int width, int height) {
    if (from.width == width && from.height == height) {
	return from;
    }

    int wholeX = 0, wholeY = 0;
    const double inverseX = static_cast<double> (width) / from.width;
    const double inverseY = static_cast<double> (height) / from.height;

    if (integerScale (1.0 / inverseX, wholeX) && integerScale (1.0 / inverseY, wholeY) && wholeX == 2 && wholeY == 2) {
	return areaFast (from, width, height, 2, 2);
    }

    const int cn = from.channels;
    const Taps across = linearTaps (from.width, width, inverseX, false);
    const Taps down = linearTaps (from.height, height, inverseY, false, true);
    Field made (width, height, cn);
    std::vector<float> first (static_cast<size_t> (width) * cn), second (first.size ());

    const auto horizontal = [&] (int y, std::vector<float>& into) {
	const float* source = from.row (y);

	for (int x = 0; x < width; x++) {
	    const int s = across.index[static_cast<size_t> (x)];
	    const float a1 = across.weight[static_cast<size_t> (x)], a0 = 1.0f - a1;

	    for (int c = 0; c < cn; c++) {
		into[static_cast<size_t> (x) * cn + c]
		    = x < across.full ? source[s * cn + c] * a0 + source[(s + 1) * cn + c] * a1 : source[s * cn + c];
	    }
	}
    };

    for (int y = 0; y < height; y++) {
	const int s = down.index[static_cast<size_t> (y)];
	const float b1 = down.weight[static_cast<size_t> (y)], b0 = 1.0f - b1;

	horizontal (std::clamp (s, 0, from.height - 1), first);
	horizontal (std::clamp (s + 1, 0, from.height - 1), second);

	float* target = made.row (y);

	for (int x = 0; x < width * cn; x++) {
	    target[x] = first[static_cast<size_t> (x)] * b0 + second[static_cast<size_t> (x)] * b1;
	}
    }

    return made;
}

Plane<uint8_t> resizeCubic (const Plane<uint8_t>& from, int width, int height) {
    if (from.width == width && from.height == height) {
	return from;
    }

    // eight values at a time in float, what is left of the row in whole numbers
    const auto settle = [] (const auto& rows, const std::array<float, 4>& weight, uint8_t* target, int total) {
	constexpr float Unit = 1.0f / (CoefScale * CoefScale);
	std::array<int, 4> fixed {};
	std::array<float, 4> part {};

	for (size_t tap = 0; tap < 4; tap++) {
	    fixed[tap] = fixedWeight (weight[tap]);
	    part[tap] = static_cast<float> (fixed[tap]) * Unit;
	}

	const int together = total - total % 8;

	for (int x = 0; x < together; x++) {
	    const auto at = [&rows, x] (size_t tap) { return static_cast<float> (rows[tap][x]); };

	    target[x] = saturate (at (0) * part[0] + (at (1) * part[1] + (at (2) * part[2] + at (3) * part[3])));
	}

	for (int x = together; x < total; x++) {
	    const int sum
		= rows[0][x] * fixed[0] + rows[1][x] * fixed[1] + rows[2][x] * fixed[2] + rows[3][x] * fixed[3];

	    target[x] = static_cast<uint8_t> (std::clamp ((sum + (1 << 21)) >> 22, 0, 255));
	}
    };

    return cubic<uint8_t, int32_t> (
	from, width, height, [] (float weight) { return static_cast<int32_t> (fixedWeight (weight)); }, settle
    );
}

Field resizeCubic (const Field& from, int width, int height) {
    if (from.width == width && from.height == height) {
	return from;
    }

    const auto settle = [] (const auto& rows, const std::array<float, 4>& weight, float* target, int total) {
	const int together = total - total % 4;

	for (int x = 0; x < total; x++) {
	    target[x] = x < together
		? rows[0][x] * weight[0] + (rows[1][x] * weight[1] + (rows[2][x] * weight[2] + rows[3][x] * weight[3]))
		: rows[0][x] * weight[0] + rows[1][x] * weight[1] + rows[2][x] * weight[2] + rows[3][x] * weight[3];
	}
    };

    return cubic<float, float> (from, width, height, [] (float weight) { return weight; }, settle);
}

Gray resizeNearest (const Gray& from, int width, int height) {
    Gray made (width, height);
    const double fx = 1.0 / (static_cast<double> (width) / from.width);
    const double fy = 1.0 / (static_cast<double> (height) / from.height);

    for (int y = 0; y < height; y++) {
	const int sy = std::min (static_cast<int> (std::floor (y * fy)), from.height - 1);

	for (int x = 0; x < width; x++) {
	    made (x, y) = from (std::min (static_cast<int> (std::floor (x * fx)), from.width - 1), sy);
	}
    }

    return made;
}

template <typename T> Plane<T> flipped (const Plane<T>& from) {
    Plane<T> made (from.width, from.height, from.channels);

    for (int y = 0; y < from.height; y++) {
	std::copy_n (from.row (from.height - 1 - y), static_cast<size_t> (from.width) * from.channels, made.row (y));
    }

    return made;
}

template <typename T> Plane<T> cut (const Plane<T>& from, const Rect& part) {
    Plane<T> made (part.width, part.height, from.channels);

    for (int y = 0; y < part.height; y++) {
	std::copy_n (
	    from.row (part.y + y) + static_cast<size_t> (part.x) * from.channels,
	    static_cast<size_t> (part.width) * from.channels, made.row (y)
	);
    }

    return made;
}

template <typename T> void paste (Plane<T>& into, const Plane<T>& part, int x, int y) {
    for (int row = 0; row < part.height; row++) {
	std::copy_n (
	    part.row (row), static_cast<size_t> (part.width) * part.channels,
	    into.row (y + row) + static_cast<size_t> (x) * into.channels
	);
    }
}

template Gray flipped (const Gray&);
template Field flipped (const Field&);
template Gray cut (const Gray&, const Rect&);
template Field cut (const Field&, const Rect&);
template void paste (Gray&, const Gray&, int, int);
template void paste (Field&, const Field&, int, int);

Field distance (const Gray& mask) {
    constexpr int Border = 2;
    constexpr uint32_t Far = INT32_MAX;
    constexpr int Shift = 16;
    const auto fixed = [] (float metric) { return static_cast<uint32_t> (std::nearbyint (metric * (1 << Shift))); };
    const uint32_t straight = fixed (1.0f), diagonal = fixed (1.4f), knight = fixed (2.1969f);
    const int width = mask.width, height = mask.height, step = width + 2 * Border;
    std::vector<uint32_t> temp (static_cast<size_t> (step) * (height + 2 * Border), Far);
    Field made (width, height);
    const auto at = [&] (int x, int y) -> uint32_t& {
	return temp[static_cast<size_t> (y + Border) * step + static_cast<size_t> (x + Border)];
    };

    for (int y = 0; y < height; y++) {
	const uint8_t* line = mask.row (y);

	for (int x = 0; x < width; x++) {
	    if (line[x] == 0) {
		at (x, y) = 0;
		continue;
	    }

	    uint32_t best = at (x - 1, y - 2) + knight;

	    best = std::min (best, at (x + 1, y - 2) + knight);
	    best = std::min (best, at (x - 2, y - 1) + knight);
	    best = std::min (best, at (x - 1, y - 1) + diagonal);
	    best = std::min (best, at (x, y - 1) + straight);
	    best = std::min (best, at (x + 1, y - 1) + diagonal);
	    best = std::min (best, at (x + 2, y - 1) + knight);
	    best = std::min (best, at (x - 1, y) + straight);
	    at (x, y) = best;
	}
    }

    const float scale = 1.0f / (1 << Shift);

    for (int y = height - 1; y >= 0; y--) {
	float* out = made.row (y);

	for (int x = width - 1; x >= 0; x--) {
	    uint32_t best = at (x, y);

	    if (best > straight) {
		best = std::min (best, at (x + 1, y + 2) + knight);
		best = std::min (best, at (x - 1, y + 2) + knight);
		best = std::min (best, at (x + 2, y + 1) + knight);
		best = std::min (best, at (x + 1, y + 1) + diagonal);
		best = std::min (best, at (x, y + 1) + straight);
		best = std::min (best, at (x - 1, y + 1) + diagonal);
		best = std::min (best, at (x - 2, y + 1) + knight);
		best = std::min (best, at (x + 1, y) + straight);
		at (x, y) = best;
	    }

	    out[x] = static_cast<float> (best) * scale;
	}
    }

    return made;
}

int components (const Gray& mask, Plane<int32_t>& labels) {
    labels = Plane<int32_t> (mask.width, mask.height);
    std::vector<int32_t> parent (1, 0);

    const auto root = [&parent] (int32_t label) {
	while (parent[static_cast<size_t> (label)] != label) {
	    parent[static_cast<size_t> (label)] = parent[static_cast<size_t> (parent[static_cast<size_t> (label)])];
	    label = parent[static_cast<size_t> (label)];
	}

	return label;
    };

    for (int y = 0; y < mask.height; y++) {
	for (int x = 0; x < mask.width; x++) {
	    if (mask (x, y) == 0) {
		continue;
	    }

	    int32_t found = 0;

	    for (const auto& [dx, dy] : { std::pair { -1, 0 }, { -1, -1 }, { 0, -1 }, { 1, -1 } }) {
		const int nx = x + dx, ny = y + dy;

		if (nx < 0 || ny < 0 || nx >= mask.width || labels (nx, ny) == 0) {
		    continue;
		}

		const int32_t other = root (labels (nx, ny));

		if (found == 0) {
		    found = other;
		} else if (other != found) {
		    parent[static_cast<size_t> (std::max (other, found))] = std::min (other, found);
		    found = std::min (other, found);
		}
	    }

	    if (found == 0) {
		found = static_cast<int32_t> (parent.size ());
		parent.push_back (found);
	    }

	    labels (x, y) = found;
	}
    }

    std::vector<int32_t> number (parent.size (), 0);
    int32_t next = 1;

    for (int32_t& label : labels.at) {
	if (label == 0) {
	    continue;
	}

	const int32_t top = root (label);

	if (number[static_cast<size_t> (top)] == 0) {
	    number[static_cast<size_t> (top)] = next++;
	}

	label = number[static_cast<size_t> (top)];
    }

    return next;
}

Gray median (const Gray& from, int size) {
    const int half = size / 2, width = from.width, height = from.height;
    const int middle = size * size / 2;
    Gray made (width, height);

    for (int y = 0; y < height; y++) {
	std::array<int, 256> histogram {};

	const auto column = [&] (int x, int sign) {
	    const int sx = std::clamp (x, 0, width - 1);

	    for (int dy = -half; dy <= half; dy++) {
		histogram[from (sx, std::clamp (y + dy, 0, height - 1))] += sign;
	    }
	};

	for (int dx = -half; dx <= half; dx++) {
	    column (dx, 1);
	}

	for (int x = 0; x < width; x++) {
	    int seen = 0, value = 0;

	    // most of a mask is white
	    if (size * size - histogram[255] <= middle) {
		value = 255;
	    }

	    for (; value < 255; value++) {
		seen += histogram[static_cast<size_t> (value)];

		if (seen > middle) {
		    break;
		}
	    }

	    made (x, y) = static_cast<uint8_t> (value);
	    column (x - half, -1);
	    column (x + half + 1, 1);
	}
    }

    return made;
}

Gray ellipse (int size) {
    Gray made (size, size);
    const int r = size / 2, c = size / 2;
    const double inverse = r != 0 ? 1.0 / (static_cast<double> (r) * r) : 0.0;

    for (int i = 0; i < size; i++) {
	const int dy = i - r;

	if (std::abs (dy) > r) {
	    continue;
	}

	const int dx = static_cast<int> (std::nearbyint (c * std::sqrt ((r * r - dy * dy) * inverse)));
	const int begin = std::max (c - dx, 0), end = std::min (c + dx + 1, size);

	std::fill (made.row (i) + begin, made.row (i) + end, uint8_t { 1 });
    }

    return made;
}

Gray square (int size) { return Gray (size, size, 1, 1); }

Gray dilate (const Gray& from, const Gray& kernel) { return morph (from, kernel, true); }

Gray erode (const Gray& from, const Gray& kernel) { return morph (from, kernel, false); }

Plane<uint8_t> gaussian (const Plane<uint8_t>& from, int size) {
    const std::vector<uint16_t> taps = gaussianTaps (size);
    const int half = size / 2, cn = from.channels, width = from.width, height = from.height;
    Plane<uint16_t> across (width, height, cn);
    Plane<uint8_t> made (width, height, cn);
    const auto mirrored = [half] (int count) {
	std::vector<int> places;

	for (int i = -half; i < count + half; i++) {
	    places.push_back (reflect101 (i, count));
	}

	return places;
    };
    const std::vector<int> columns = mirrored (width), rows = mirrored (height);

    for (int y = 0; y < height; y++) {
	for (int x = 0; x < width; x++) {
	    for (int c = 0; c < cn; c++) {
		uint32_t sum = 0;

		for (int k = 0; k < size; k++) {
		    sum += static_cast<uint32_t> (taps[static_cast<size_t> (k)])
			* from (columns[static_cast<size_t> (x) + k], y, c);
		}

		across (x, y, c) = static_cast<uint16_t> (std::min<uint32_t> (sum, 0xffff));
	    }
	}
    }

    for (int y = 0; y < height; y++) {
	for (int x = 0; x < width; x++) {
	    for (int c = 0; c < cn; c++) {
		uint64_t sum = 0;

		for (int k = 0; k < size; k++) {
		    sum += static_cast<uint64_t> (taps[static_cast<size_t> (k)])
			* across (x, rows[static_cast<size_t> (y) + k], c);
		}

		made (x, y, c) = static_cast<uint8_t> (std::min<uint64_t> ((sum + (1 << 15)) >> 16, 255));
	    }
	}
    }

    return made;
}

Field sobel (const Field& from, bool alongX) {
    const int width = from.width, height = from.height;
    constexpr std::array<float, 3> Difference { -1.0f, 0.0f, 1.0f }, Smooth { 1.0f, 2.0f, 1.0f };
    const auto& rowTaps = alongX ? Difference : Smooth;
    const auto& columnTaps = alongX ? Smooth : Difference;
    Field across (width, height), made (width, height);

    for (int y = 0; y < height; y++) {
	for (int x = 0; x < width; x++) {
	    float sum = 0;

	    for (int k = 0; k < 3; k++) {
		sum += rowTaps[static_cast<size_t> (k)] * from (reflect101 (x + k - 1, width), y);
	    }

	    across (x, y) = sum;
	}
    }

    for (int y = 0; y < height; y++) {
	for (int x = 0; x < width; x++) {
	    float sum = 0;

	    for (int k = 0; k < 3; k++) {
		sum += columnTaps[static_cast<size_t> (k)] * across (x, reflect101 (y + k - 1, height));
	    }

	    made (x, y) = sum;
	}
    }

    return made;
}

Rect bounds (const Gray& mask) {
    int left = mask.width, top = mask.height, right = -1, bottom = -1;

    for (int y = 0; y < mask.height; y++) {
	const uint8_t* line = mask.row (y);

	for (int x = 0; x < mask.width; x++) {
	    if (line[x] != 0) {
		left = std::min (left, x);
		right = std::max (right, x);
		top = std::min (top, y);
		bottom = std::max (bottom, y);
	    }
	}
    }

    return right < 0 ? Rect {} : Rect { left, top, right - left + 1, bottom - top + 1 };
}

Plane<uint8_t> padReplicate (const Plane<uint8_t>& from, int top, int bottom, int left, int right) {
    Plane<uint8_t> made (from.width + left + right, from.height + top + bottom, from.channels);

    for (int y = 0; y < made.height; y++) {
	const int sy = std::clamp (y - top, 0, from.height - 1);

	for (int x = 0; x < made.width; x++) {
	    const int sx = std::clamp (x - left, 0, from.width - 1);

	    for (int c = 0; c < from.channels; c++) {
		made (x, y, c) = from (sx, sy, c);
	    }
	}
    }

    return made;
}

Gray padConstant (const Gray& from, int top, int bottom, int left, int right, uint8_t value) {
    Gray made (from.width + left + right, from.height + top + bottom, 1, value);

    paste (made, from, left, top);

    return made;
}

void fillCircle (Field& into, int cx, int cy, int radius, float value) {
    int error = 0, dx = radius, dy = 0, plus = 1, minus = (radius << 1) - 1;

    const auto span = [&] (int y, int x0, int x1) {
	if (y < 0 || y >= into.height) {
	    return;
	}

	x0 = std::max (x0, 0);
	x1 = std::min (x1, into.width - 1);
	std::fill (into.row (y) + x0, into.row (y) + std::max (x1 + 1, x0), value);
    };

    while (dx >= dy) {
	span (cy - dy, cx - dx, cx + dx);
	span (cy + dy, cx - dx, cx + dx);
	span (cy - dx, cx - dy, cx + dy);
	span (cy + dx, cx - dy, cx + dy);
	dy++;
	error += plus;
	plus += 2;

	const int mask = (error <= 0) - 1;

	error -= minus & mask;
	dx += mask;
	minus -= mask & 2;
    }
}

float largest (const Field& from, int& x, int& y) {
    float best = -FLT_MAX;

    x = y = -1;

    for (int row = 0; row < from.height; row++) {
	const float* line = from.row (row);

	for (int column = 0; column < from.width; column++) {
	    if (line[column] > best) {
		best = line[column];
		x = column;
		y = row;
	    }
	}
    }

    return best;
}

int count (const Gray& mask) {
    return static_cast<int> (std::count_if (mask.at.begin (), mask.at.end (), [] (uint8_t value) {
	return value != 0;
    }));
}

namespace {
    // OpenCV's softfloat cbrt (Ken Turkowski's rational approximation, mantissa cut not rounded): one entry of the
    // Lab cube root table comes out one lower than with the correctly rounded cbrtf
    float softCbrt (float x) {
	const auto v = std::bit_cast<uint32_t> (x);
	int ex = static_cast<int> ((v >> 23) & 0xff) - 127;
	int shx = ex % 3;

	shx -= shx >= 0 ? 3 : 0;
	ex = (ex - shx) / 3 - 1;

	auto fr = std::bit_cast<double> (
	    (static_cast<uint64_t> (shx + 1023) << 52) | (static_cast<uint64_t> (v & 0x7fffff) << 29)
	);
	const auto a1 = std::bit_cast<double> (0x4046a09e6653ba70ULL),
		   a2 = std::bit_cast<double> (0x406808f46c6116e0ULL);
	const auto a3 = std::bit_cast<double> (0x405dca97439cae14ULL),
		   a4 = std::bit_cast<double> (0x402add70d2827500ULL);
	const auto a5 = std::bit_cast<double> (0x3fc4f15f83f55d2dULL),
		   a6 = std::bit_cast<double> (0x402d9e20660edb21ULL);
	const auto a7 = std::bit_cast<double> (0x4062ff15c0285815ULL),
		   a8 = std::bit_cast<double> (0x406510d06a8112ceULL);
	const auto a9 = std::bit_cast<double> (0x4040fecbc9e2c375ULL);

	fr = ((((a1 * fr + a2) * fr + a3) * fr + a4) * fr + a5) / ((((a6 * fr + a7) * fr + a8) * fr + a9) * fr + 1.0);

	const auto frac = static_cast<uint32_t> ((std::bit_cast<uint64_t> (fr) & ((uint64_t { 1 } << 52) - 1)) >> 29);

	if ((v & 0x7fffffffU) == 0) {
	    return 0.0f;
	}

	return std::bit_cast<float> ((v & 0x80000000U) + (static_cast<uint32_t> (ex + 127) << 23) + frac);
    }

    // OpenCV 4.4's RGB2Lab_b: 8 bit gamma and cube root tables, XYZ in 12 bit fixed point
    struct LabTables {
	static constexpr int XyzShift = 12;
	static constexpr int GammaShift = 3;
	static constexpr int LabShift2 = XyzShift + GammaShift;
	static constexpr int CbrtSize = 256 * 3 / 2 * (1 << GammaShift);

	std::array<uint16_t, 256> gamma {};
	std::array<uint16_t, CbrtSize> cbrt {};
	std::array<int, 9> coeffs {};

	LabTables () {
	    const auto even = [] (double value) { return static_cast<int> (std::nearbyint (value)); };

	    for (int i = 0; i < 256; i++) {
		const float x = static_cast<float> (i) / 255.0f;
		const double xd = x;
		const double linear = xd <= 809.0 / 20000.0
		    ? xd / (323.0 / 25.0)
		    : std::pow ((xd + 11.0 / 200.0) / (1.0 + 11.0 / 200.0), 12.0 / 5.0);

		gamma[static_cast<size_t> (i)] = static_cast<uint16_t> (
		    even (static_cast<float> (255 * (1 << GammaShift)) * static_cast<float> (linear))
		);
	    }

	    const float threshold = 216.0f / 24389.0f, slope = 841.0f / 108.0f, bias = 16.0f / 116.0f;
	    const float step = 1.0f / static_cast<float> (255 * (1 << GammaShift));

	    for (int i = 0; i < CbrtSize; i++) {
		const float x = step * static_cast<float> (i);
		const float f = x < threshold ? std::fma (x, slope, bias) : softCbrt (x);

		cbrt[static_cast<size_t> (i)] = static_cast<uint16_t> (even (static_cast<float> (1 << LabShift2) * f));
	    }

	    constexpr std::array<double, 9> ToXyz { 0.412453, 0.357580, 0.180423, 0.212671, 0.715160,
						    0.072169, 0.019334, 0.119193, 0.950227 };
	    constexpr std::array<double, 3> White { 0.950456, 1.0, 1.088754 };

	    // blue first, as COLOR_BGR2Lab reads the channels
	    for (size_t i = 0; i < 3; i++) {
		const auto scale = static_cast<double> (1 << XyzShift);

		coeffs[i * 3 + 2] = even (scale * ToXyz[i * 3] / White[i]);
		coeffs[i * 3 + 1] = even (scale * ToXyz[i * 3 + 1] / White[i]);
		coeffs[i * 3] = even (scale * ToXyz[i * 3 + 2] / White[i]);
	    }
	}
    };
}

Plane<uint8_t> lab (const Plane<uint8_t>& from) {
    static const LabTables tables;
    constexpr int Shift = LabTables::XyzShift, Shift2 = LabTables::LabShift2;
    constexpr int Lscale = (116 * 255 + 50) / 100;
    constexpr int Lshift = -((16 * 255 * (1 << Shift2) + 50) / 100);
    const auto descale = [] (int value, int n) { return (value + (1 << (n - 1))) >> n; };
    const auto& c = tables.coeffs;
    Plane<uint8_t> made (from.width, from.height, 3);

    for (int y = 0; y < from.height; y++) {
	for (int x = 0; x < from.width; x++) {
	    const int b = tables.gamma[from (x, y, 0)], g = tables.gamma[from (x, y, 1)],
		      r = tables.gamma[from (x, y, 2)];
	    const int fx = tables.cbrt[static_cast<size_t> (descale (b * c[0] + g * c[1] + r * c[2], Shift))];
	    const int fy = tables.cbrt[static_cast<size_t> (descale (b * c[3] + g * c[4] + r * c[5], Shift))];
	    const int fz = tables.cbrt[static_cast<size_t> (descale (b * c[6] + g * c[7] + r * c[8], Shift))];

	    made (x, y, 0) = static_cast<uint8_t> (std::clamp (descale (Lscale * fy + Lshift, Shift2), 0, 255));
	    made (x, y, 1)
		= static_cast<uint8_t> (std::clamp (descale (500 * (fx - fy) + 128 * (1 << Shift2), Shift2), 0, 255));
	    made (x, y, 2)
		= static_cast<uint8_t> (std::clamp (descale (200 * (fy - fz) + 128 * (1 << Shift2), Shift2), 0, 255));
	}
    }

    return made;
}
}

namespace WallpaperEngine::Editor::ImageOps {
namespace {
    struct Point {
	int64_t x = 0;
	int64_t y = 0;
    };

    constexpr int XyShift = 16;
    constexpr int64_t XyOne = int64_t { 1 } << XyShift;

    constexpr std::array<uint8_t, 32> SlopeCorrection { 181, 181, 181, 182, 182, 183, 184, 185, 187, 188, 190,
							192, 194, 196, 198, 201, 203, 206, 209, 211, 214, 218,
							221, 224, 227, 231, 235, 238, 242, 246, 250, 254 };
    constexpr std::array<int, 64> AaFilter { 168, 177, 185, 194, 202, 210, 218, 224, 231, 236, 241, 246, 249,
					     252, 254, 254, 254, 254, 252, 249, 246, 241, 236, 231, 224, 218,
					     210, 202, 194, 185, 177, 168, 158, 149, 140, 131, 122, 114, 105,
					     97,  89,  82,  75,  68,  62,  56,  50,  45,  40,  36,  32,  28,
					     25,  22,  19,  16,  14,  12,  11,  9,   8,   7,   5,   5 };

    bool clipLine (int64_t width, int64_t height, Point& a, Point& b) {
	const int64_t right = width - 1, bottom = height - 1;

	if (width <= 0 || height <= 0) {
	    return false;
	}

	auto code = [&] (const Point& p) {
	    return (p.x < 0 ? 1 : 0) + (p.x > right ? 2 : 0) + (p.y < 0 ? 4 : 0) + (p.y > bottom ? 8 : 0);
	};
	int c1 = code (a), c2 = code (b);

	if ((c1 & c2) == 0 && (c1 | c2) != 0) {
	    if ((c1 & 12) != 0) {
		const int64_t edge = c1 < 8 ? 0 : bottom;
		a.x += static_cast<int64_t> (
		    static_cast<double> (edge - a.y) * static_cast<double> (b.x - a.x) / static_cast<double> (b.y - a.y)
		);
		a.y = edge;
		c1 = (a.x < 0 ? 1 : 0) + (a.x > right ? 2 : 0);
	    }
	    if ((c2 & 12) != 0) {
		const int64_t edge = c2 < 8 ? 0 : bottom;
		b.x += static_cast<int64_t> (
		    static_cast<double> (edge - b.y) * static_cast<double> (b.x - a.x) / static_cast<double> (b.y - a.y)
		);
		b.y = edge;
		c2 = (b.x < 0 ? 1 : 0) + (b.x > right ? 2 : 0);
	    }
	    if ((c1 & c2) == 0 && (c1 | c2) != 0) {
		if (c1 != 0) {
		    const int64_t edge = c1 == 1 ? 0 : right;
		    a.y += static_cast<int64_t> (
			static_cast<double> (edge - a.x) * static_cast<double> (b.y - a.y)
			/ static_cast<double> (b.x - a.x)
		    );
		    a.x = edge;
		    c1 = 0;
		}
		if (c2 != 0) {
		    const int64_t edge = c2 == 1 ? 0 : right;
		    b.y += static_cast<int64_t> (
			static_cast<double> (edge - b.x) * static_cast<double> (b.y - a.y)
			/ static_cast<double> (b.x - a.x)
		    );
		    b.x = edge;
		    c2 = 0;
		}
	    }
	}

	return (c1 | c2) == 0;
    }

    // OpenCV's LineAA on one 8 bit channel, points in 16.16 fixed point
    void lineAA (Gray& img, Point pt1, Point pt2, int colour) {
	if (!clipLine (
		static_cast<int64_t> (img.width) << XyShift, static_cast<int64_t> (img.height) << XyShift, pt1, pt2
	    )) {
	    return;
	}

	int64_t dx = pt2.x - pt1.x, dy = pt2.y - pt1.y;
	int64_t j = dx < 0 ? -1 : 0;
	const int64_t ax = (dx ^ j) - j;
	int64_t i = dy < 0 ? -1 : 0;
	const int64_t ay = (dy ^ i) - i;
	int64_t xStep = 0, yStep = 0;
	int ecount = 0, slope = 0;

	if (ax > ay) {
	    dy = (dy ^ j) - j;
	    pt1.x ^= pt2.x & j;
	    pt2.x ^= pt1.x & j;
	    pt1.x ^= pt2.x & j;
	    pt1.y ^= pt2.y & j;
	    pt2.y ^= pt1.y & j;
	    pt1.y ^= pt2.y & j;

	    xStep = XyOne;
	    yStep = (dy << XyShift) / (ax | 1);
	    pt2.x += XyOne;
	    ecount = static_cast<int> ((pt2.x >> XyShift) - (pt1.x >> XyShift));
	    j = -(pt1.x & (XyOne - 1));
	    pt1.y += ((yStep * j) >> XyShift) + (XyOne >> 1);
	    slope = static_cast<int> ((yStep >> (XyShift - 5)) & 0x3f);
	    slope ^= yStep < 0 ? 0x3f : 0;

	    i = (pt1.x >> (XyShift - 7)) & 0x78;
	    j = (pt2.x >> (XyShift - 7)) & 0x78;
	} else {
	    dx = (dx ^ i) - i;
	    pt1.x ^= pt2.x & i;
	    pt2.x ^= pt1.x & i;
	    pt1.x ^= pt2.x & i;
	    pt1.y ^= pt2.y & i;
	    pt2.y ^= pt1.y & i;
	    pt1.y ^= pt2.y & i;

	    xStep = (dx << XyShift) / (ay | 1);
	    yStep = XyOne;
	    pt2.y += XyOne;
	    ecount = static_cast<int> ((pt2.y >> XyShift) - (pt1.y >> XyShift));
	    j = -(pt1.y & (XyOne - 1));
	    pt1.x += ((xStep * j) >> XyShift) + (XyOne >> 1);
	    slope = static_cast<int> ((xStep >> (XyShift - 5)) & 0x3f);
	    slope ^= xStep < 0 ? 0x3f : 0;

	    i = (pt1.y >> (XyShift - 7)) & 0x78;
	    j = (pt2.y >> (XyShift - 7)) & 0x78;
	}

	slope = (slope & 0x20) != 0 ? 0x100 : SlopeCorrection[static_cast<size_t> (slope)];

	std::array<int, 9> ends {};
	{
	    const int t0 = slope << 7;
	    const int t1 = ((0x78 - static_cast<int> (i)) | 4) * slope;
	    const int t2 = (static_cast<int> (j) | 4) * slope;

	    ends[0] = 0;
	    ends[8] = slope;
	    ends[1] = ends[3] = static_cast<int> (((((j - i) & 0x78) | 4) * slope >> 8) & 0x1ff);
	    ends[2] = (t1 >> 8) & 0x1ff;
	    ends[4] = static_cast<int> (((((j - i) + 0x80) | 4) * slope >> 8) & 0x1ff);
	    ends[5] = ((t1 + t0) >> 8) & 0x1ff;
	    ends[6] = (t2 >> 8) & 0x1ff;
	    ends[7] = ((t2 + t0) >> 8) & 0x1ff;
	}

	auto put = [&] (int x, int y, int a) {
	    uint8_t& pixel = img (x, y);
	    int value = pixel;

	    value += ((colour - value) * a + 127) >> 8;
	    value += ((colour - value) * a + 127) >> 8;
	    pixel = static_cast<uint8_t> (value);
	};
	auto endCorrection = [&] (int scount, int left) {
	    return ends[static_cast<size_t> (
		(((scount >= 2 ? 1 : 0) + 1) & (scount | 2)) * 3 + (((left >= 2 ? 1 : 0) + 1) & (left | 2))
	    )];
	};
	const auto width = static_cast<unsigned> (img.width), height = static_cast<unsigned> (img.height);
	int scount = 0;

	if (ax > ay) {
	    auto x = static_cast<int> (pt1.x >> XyShift);

	    for (; ecount >= 0; x++, pt1.y += yStep, scount++, ecount--) {
		if (static_cast<unsigned> (x) >= width) {
		    continue;
		}

		const auto y = static_cast<int> ((pt1.y >> XyShift) - 1);
		const int corr = endCorrection (scount, ecount);
		const auto dist = static_cast<int> ((pt1.y >> (XyShift - 5)) & 31);

		if (static_cast<unsigned> (y) < height) {
		    put (x, y, (corr * AaFilter[static_cast<size_t> (dist) + 32] >> 8) & 0xff);
		}
		if (static_cast<unsigned> (y + 1) < height) {
		    put (x, y + 1, (corr * AaFilter[static_cast<size_t> (dist)] >> 8) & 0xff);
		}
		if (static_cast<unsigned> (y + 2) < height) {
		    put (x, y + 2, (corr * AaFilter[static_cast<size_t> (63 - dist)] >> 8) & 0xff);
		}
	    }
	} else {
	    auto y = static_cast<int> (pt1.y >> XyShift);

	    for (; ecount >= 0; y++, pt1.x += xStep, scount++, ecount--) {
		if (static_cast<unsigned> (y) >= height) {
		    continue;
		}

		const auto x = static_cast<int> ((pt1.x >> XyShift) - 1);
		const int corr = endCorrection (scount, ecount);
		const auto dist = static_cast<int> ((pt1.x >> (XyShift - 5)) & 31);

		if (static_cast<unsigned> (x) < width) {
		    put (x, y, (corr * AaFilter[static_cast<size_t> (dist) + 32] >> 8) & 0xff);
		}
		if (static_cast<unsigned> (x + 1) < width) {
		    put (x + 1, y, (corr * AaFilter[static_cast<size_t> (dist)] >> 8) & 0xff);
		}
		if (static_cast<unsigned> (x + 2) < width) {
		    put (x + 2, y, (corr * AaFilter[static_cast<size_t> (63 - dist)] >> 8) & 0xff);
		}
	    }
	}
    }

    // CollectPolyEdges with LINE_AA, shift 0 and no offset: the outline drawn, the edges kept for the fill
    void collectEdges (Gray& img, const std::vector<Point>& v, std::vector<PolyEdge>& edges, int colour) {
	Point pt0 = v.back ();

	pt0.x <<= XyShift;
	edges.reserve (edges.size () + v.size ());

	for (const Point& at : v) {
	    Point pt1 { at.x << XyShift, at.y };

	    lineAA (img, { pt0.x, pt0.y << XyShift }, { pt1.x, pt1.y << XyShift }, colour);

	    if (pt0.y != pt1.y) {
		PolyEdge edge;

		if (pt0.y < pt1.y) {
		    edge.y0 = static_cast<int> (pt0.y);
		    edge.y1 = static_cast<int> (pt1.y);
		    edge.x = pt0.x;
		} else {
		    edge.y0 = static_cast<int> (pt1.y);
		    edge.y1 = static_cast<int> (pt0.y);
		    edge.x = pt1.x;
		}
		edge.dx = (pt1.x - pt0.x) / (pt1.y - pt0.y);
		edges.push_back (edge);
	    }

	    pt0 = pt1;
	}
    }
}

void fillEdges (Gray& img, std::vector<PolyEdge>& edges, uint8_t colour) {
    const int total = static_cast<int> (edges.size ());
    int yMax = INT_MIN, yMin = INT_MAX;
    int64_t xMax = -1, xMin = INT64_MAX;

    if (total < 2) {
	return;
    }

    for (const PolyEdge& e1 : edges) {
	const int64_t x1 = e1.x + (e1.y1 - e1.y0) * e1.dx;

	yMin = std::min (yMin, e1.y0);
	yMax = std::max (yMax, e1.y1);
	xMin = std::min ({ xMin, e1.x, x1 });
	xMax = std::max ({ xMax, e1.x, x1 });
    }

    if (yMax < 0 || yMin >= img.height || xMax < 0 || xMin >= (static_cast<int64_t> (img.width) << XyShift)) {
	return;
    }

    std::sort (edges.begin (), edges.end (), [] (const PolyEdge& a, const PolyEdge& b) {
	if (a.y0 != b.y0) {
	    return a.y0 < b.y0;
	}
	return a.x != b.x ? a.x < b.x : a.dx < b.dx;
    });

    PolyEdge tmp;

    tmp.y0 = INT_MAX;
    edges.push_back (tmp);
    tmp.next = nullptr;

    int i = 0;
    PolyEdge* e = &edges[0];

    yMax = std::min (yMax, img.height);

    for (int y = e->y0; y < yMax; y++) {
	PolyEdge *last = nullptr, *prelast = nullptr, *keepPrelast = nullptr;
	bool sortFlag = false, draw = false;
	const bool clipped = y < 0;

	prelast = &tmp;
	last = tmp.next;
	while (last != nullptr || e->y0 == y) {
	    if (last != nullptr && last->y1 == y) {
		prelast->next = last->next;
		last = last->next;
		continue;
	    }
	    keepPrelast = prelast;
	    if (last != nullptr && (e->y0 > y || last->x < e->x)) {
		prelast = last;
		last = last->next;
	    } else if (i < total) {
		prelast->next = e;
		e->next = last;
		prelast = e;
		e = &edges[static_cast<size_t> (++i)];
	    } else {
		break;
	    }

	    if (draw) {
		if (!clipped) {
		    int x1 = 0, x2 = 0;

		    if (keepPrelast->x > prelast->x) {
			x1 = static_cast<int> ((prelast->x + XyOne - 1) >> XyShift);
			x2 = static_cast<int> (keepPrelast->x >> XyShift);
		    } else {
			x1 = static_cast<int> ((keepPrelast->x + XyOne - 1) >> XyShift);
			x2 = static_cast<int> (prelast->x >> XyShift);
		    }

		    if (x1 < img.width && x2 >= 0) {
			x1 = std::max (x1, 0);
			x2 = std::min (x2, img.width - 1);
			for (int x = x1; x <= x2; x++) {
			    img (x, y) = colour;
			}
		    }
		}
		keepPrelast->x += keepPrelast->dx;
		prelast->x += prelast->dx;
	    }
	    draw = !draw;
	}

	keepPrelast = nullptr;

	do {
	    prelast = &tmp;
	    last = tmp.next;

	    while (last != keepPrelast && last->next != nullptr) {
		PolyEdge* te = last->next;

		if (last->x > te->x) {
		    prelast->next = te;
		    last->next = te->next;
		    te->next = last;
		    prelast = te;
		    sortFlag = true;
		} else {
		    prelast = last;
		    last = te;
		}
	    }
	    keepPrelast = prelast;
	} while (sortFlag && keepPrelast != tmp.next && keepPrelast != &tmp);
    }
}

namespace {
    // OpenCV's CvPriorityQueueFloat: smallest time first, equal times in the order they came
    class FrontQueue {
    public:
	void push (int i, int j, float t) { m_items.emplace (t, std::pair { i, j }); }

	bool pop (int& i, int& j) {
	    if (m_items.empty ()) {
		return false;
	    }

	    i = m_items.begin ()->second.first;
	    j = m_items.begin ()->second.second;
	    m_items.erase (m_items.begin ());

	    return true;
	}

    private:
	std::multimap<float, std::pair<int, int>> m_items;
    };

    constexpr uint8_t Known = 0, Band = 1, Inside = 2, Change = 3;

    float solve (int i1, int j1, int i2, int j2, std::vector<uint8_t>& f, std::vector<float>& t, int cols) {
	const double a11 = t[static_cast<size_t> (i1) * cols + j1];
	const double a22 = t[static_cast<size_t> (i2) * cols + j2];
	const double m12 = std::min (a11, a22);
	double sol = 0.0;

	if (f[static_cast<size_t> (i1) * cols + j1] != Inside) {
	    if (f[static_cast<size_t> (i2) * cols + j2] != Inside) {
		if (std::fabs (a11 - a22) >= 1.0) {
		    sol = 1 + m12;
		} else {
		    sol = (a11 + a22 + std::sqrt (2 - (a11 - a22) * (a11 - a22))) * 0.5;
		}
	    } else {
		sol = 1 + a11;
	    }
	} else if (f[static_cast<size_t> (i2) * cols + j2] != Inside) {
	    sol = 1 + a22;
	} else {
	    sol = 1 + m12;
	}

	return static_cast<float> (sol);
    }

    float min4 (float a, float b, float c, float d) {
	a = std::min (a, b);
	c = std::min (c, d);

	return std::min (a, c);
    }

    float fastTime (int i, int j, std::vector<uint8_t>& f, std::vector<float>& t, int cols) {
	return min4 (
	    solve (i - 1, j, i, j - 1, f, t, cols), solve (i + 1, j, i, j - 1, f, t, cols),
	    solve (i - 1, j, i, j + 1, f, t, cols), solve (i + 1, j, i, j + 1, f, t, cols)
	);
    }

    Gray dilateFlags (const Gray& from, int radius, bool cross) {
	Gray made (from.width, from.height);

	for (int y = 0; y < from.height; y++) {
	    for (int x = 0; x < from.width; x++) {
		uint8_t best = 0;

		for (int dy = -radius; dy <= radius; dy++) {
		    for (int dx = -radius; dx <= radius; dx++) {
			if (cross && dx != 0 && dy != 0) {
			    continue;
			}

			const int sx = x + dx, sy = y + dy;

			if (sx >= 0 && sy >= 0 && sx < from.width && sy < from.height) {
			    best = std::max (best, from (sx, sy));
			}
		    }
		}

		made (x, y) = best;
	    }
	}

	return made;
    }

    void clearBorder (Gray& image) {
	for (int x = 0; x < image.width; x++) {
	    image (x, 0) = image (x, image.height - 1) = 0;
	}

	for (int y = 0; y < image.height; y++) {
	    image (0, y) = image (image.width - 1, y) = 0;
	}
    }
}

Plane<uint8_t> inpaintTelea (const Plane<uint8_t>& from, const Gray& inpaintMask, double radius) {
    Plane<uint8_t> out = from;
    const int range = std::min (std::max (static_cast<int> (std::lrint (radius)), 1), 100);
    const int erows = from.height + 2, ecols = from.width + 2;
    Gray mask (ecols, erows);

    for (int i = 0; i < from.height; i++) {
	for (int j = 0; j < from.width; j++) {
	    if (inpaintMask (j, i) != 0) {
		mask (j + 1, i + 1) = Inside;
	    }
	}
    }

    clearBorder (mask);

    std::vector<float> t (static_cast<size_t> (erows) * ecols, 1.0e6f);
    std::vector<uint8_t> f (static_cast<size_t> (erows) * ecols, Known);
    Gray band = dilateFlags (mask, 1, true);

    if (count (band) <= 0) {
	return out;
    }

    for (size_t i = 0; i < band.at.size (); i++) {
	band.at[i] = static_cast<uint8_t> (std::max (0, band.at[i] - mask.at[i]));
    }

    clearBorder (band);

    FrontQueue heap;

    for (int i = 0; i < erows; i++) {
	for (int j = 0; j < ecols; j++) {
	    if (band (j, i) != 0) {
		heap.push (i, j, 0.0f);
	    }
	}
    }

    for (size_t i = 0; i < f.size (); i++) {
	if (band.at[i] != 0) {
	    f[i] = Band;
	}

	if (mask.at[i] != 0) {
	    f[i] = Inside;
	}

	if (band.at[i] != 0) {
	    t[i] = 0.0f;
	}
    }

    Gray outer = dilateFlags (mask, range, false);

    for (size_t i = 0; i < outer.at.size (); i++) {
	outer.at[i] = static_cast<uint8_t> (std::max (0, outer.at[i] - mask.at[i]));
    }

    if (count (outer) <= 0) {
	return out;
    }

    FrontQueue ring;

    for (int i = 0; i < erows; i++) {
	for (int j = 0; j < ecols; j++) {
	    if (band (j, i) != 0) {
		ring.push (i, j, 0.0f);
	    }
	}
    }

    for (size_t i = 0; i < outer.at.size (); i++) {
	outer.at[i] = static_cast<uint8_t> (std::max (0, outer.at[i] - band.at[i]));
    }

    clearBorder (outer);

    {
	std::vector<uint8_t>& of = outer.at;
	int ii = 0, jj = 0;

	while (ring.pop (ii, jj)) {
	    of[static_cast<size_t> (ii) * ecols + jj] = Change;

	    for (int q = 0; q < 4; q++) {
		const int i = q == 0 ? ii - 1 : q == 2 ? ii + 1 : ii;
		const int j = q == 1 ? jj - 1 : q == 3 ? jj + 1 : jj;

		if (i <= 0 || j <= 0 || i > erows || j > ecols) {
		    continue;
		}

		if (of[static_cast<size_t> (i) * ecols + j] == Inside) {
		    const float dist = fastTime (i, j, of, t, ecols);

		    t[static_cast<size_t> (i) * ecols + j] = dist;
		    of[static_cast<size_t> (i) * ecols + j] = Band;
		    ring.push (i, j, dist);
		}
	    }
	}

	for (size_t i = 0; i < of.size (); i++) {
	    if (of[i] == Change) {
		of[i] = Known;
		t[i] = -t[i];
	    }
	}
    }

    std::vector<uint8_t>& mf = mask.at;
    const auto flag = [&] (int i, int j) { return mf[static_cast<size_t> (i) * ecols + j]; };
    const auto time = [&] (int i, int j) { return t[static_cast<size_t> (i) * ecols + j]; };
    const auto pixel = [&] (int y, int x, int c) -> uint8_t& { return out (x, y, c); };
    int ii = 0, jj = 0;

    while (heap.pop (ii, jj)) {
	mf[static_cast<size_t> (ii) * ecols + jj] = Known;

	for (int q = 0; q < 4; q++) {
	    const int i = q == 0 ? ii - 1 : q == 2 ? ii + 1 : ii;
	    const int j = q == 1 ? jj - 1 : q == 3 ? jj + 1 : jj;

	    if (i <= 0 || j <= 0 || i > erows - 1 || j > ecols - 1) {
		continue;
	    }

	    if (flag (i, j) != Inside) {
		continue;
	    }

	    const float dist = fastTime (i, j, mf, t, ecols);

	    t[static_cast<size_t> (i) * ecols + j] = dist;

	    for (int color = 0; color < out.channels; color++) {
		float gradTx = 0.0f, gradTy = 0.0f;
		float ia = 0.0f, jx = 0.0f, jy = 0.0f, s = 1.0e-20f;

		if (flag (i, j + 1) != Inside) {
		    gradTx = flag (i, j - 1) != Inside ? (time (i, j + 1) - time (i, j - 1)) * 0.5f
						       : time (i, j + 1) - time (i, j);
		} else {
		    gradTx = flag (i, j - 1) != Inside ? time (i, j) - time (i, j - 1) : 0.0f;
		}

		if (flag (i + 1, j) != Inside) {
		    gradTy = flag (i - 1, j) != Inside ? (time (i + 1, j) - time (i - 1, j)) * 0.5f
						       : time (i + 1, j) - time (i, j);
		} else {
		    gradTy = flag (i - 1, j) != Inside ? time (i, j) - time (i - 1, j) : 0.0f;
		}

		for (int k = i - range; k <= i + range; k++) {
		    const int km = k - 1 + (k == 1 ? 1 : 0), kp = k - 1 - (k == erows - 2 ? 1 : 0);

		    for (int l = j - range; l <= j + range; l++) {
			const int lm = l - 1 + (l == 1 ? 1 : 0), lp = l - 1 - (l == ecols - 2 ? 1 : 0);

			if (!(k > 0 && l > 0 && k < erows - 1 && l < ecols - 1)) {
			    continue;
			}

			if (flag (k, l) == Inside || (l - j) * (l - j) + (k - i) * (k - i) > range * range) {
			    continue;
			}

			const auto ry = static_cast<float> (i - k), rx = static_cast<float> (j - l);
			const float length = rx * rx + ry * ry;
			// the 3 channel loop takes the root in double, the 1 channel one in float
			const auto dst = static_cast<float> (
			    out.channels == 3 ? 1. / (length * std::sqrt (static_cast<double> (length)))
					      : 1. / (length * std::sqrt (length))
			);
			const auto lev = static_cast<float> (1. / (1 + std::fabs (time (k, l) - time (i, j))));
			float dir = rx * gradTx + ry * gradTy;

			if (std::fabs (dir) <= 0.01) {
			    dir = 0.000001f;
			}

			const float w = std::fabs (dst * lev * dir);
			float gradIx = 0.0f, gradIy = 0.0f;

			if (flag (k, l + 1) != Inside) {
			    gradIx = flag (k, l - 1) != Inside
				? static_cast<float> (pixel (km, lp + 1, color) - pixel (km, lm - 1, color)) * 2.0f
				: static_cast<float> (pixel (km, lp + 1, color) - pixel (km, lm, color));
			} else {
			    gradIx = flag (k, l - 1) != Inside
				? static_cast<float> (pixel (km, lp, color) - pixel (km, lm - 1, color))
				: 0.0f;
			}

			if (flag (k + 1, l) != Inside) {
			    gradIy = flag (k - 1, l) != Inside
				? static_cast<float> (pixel (kp + 1, lm, color) - pixel (km - 1, lm, color)) * 2.0f
				: static_cast<float> (pixel (kp + 1, lm, color) - pixel (km, lm, color));
			} else {
			    gradIy = flag (k - 1, l) != Inside
				? static_cast<float> (pixel (kp, lm, color) - pixel (km - 1, lm, color))
				: 0.0f;
			}

			ia += w * static_cast<float> (pixel (km, lm, color));
			jx -= w * (gradIx * rx);
			jy -= w * (gradIy * ry);
			s += w;
		    }
		}

		const float sat = ia / s + (jx + jy) / (std::sqrt (jx * jx + jy * jy) + 1.0e-20f) + 0.5f;

		pixel (i - 1, j - 1, color)
		    = static_cast<uint8_t> (std::clamp (static_cast<int> (std::lrint (sat)), 0, 255));
	    }

	    mf[static_cast<size_t> (i) * ecols + j] = Band;
	    heap.push (i, j, dist);
	}
    }

    return out;
}

Rect grown (const Rect& from, int by, int width, int height) {
    const int left = std::max (from.x - by, 0), top = std::max (from.y - by, 0);

    return { left, top, std::min (from.x + from.width + by, width) - left,
	     std::min (from.y + from.height + by, height) - top };
}

Gray redrawContoursAA (const Gray& mask) {
    const auto contours = AutoMeshParts::findContours (
	mask.at, mask.width, mask.height, true, AutoMeshParts::ChainApproximation::Simple
    );
    Gray out (mask.width, mask.height, 1, 0);

    if (contours.empty ()) {
	return mask;
    }

    std::vector<PolyEdge> edges;

    for (const auto& contour : contours) {
	std::vector<Point> closed;

	closed.reserve (contour.points.size ());
	for (const auto& point : contour.points) {
	    closed.push_back ({ point.x, point.y });
	}

	closed.push_back (closed.front ());
	collectEdges (out, closed, edges, 255);
    }

    fillEdges (out, edges, 255);
    return out;
}

Field distanceLabelled (const Gray& mask, Plane<int32_t>& labels) {
    constexpr int Border = 2;
    constexpr uint32_t Far = INT32_MAX;
    constexpr uint32_t Most = INT32_MAX >> 2;
    constexpr int Shift = 16;
    const auto fixed = [] (float metric) { return static_cast<uint32_t> (std::nearbyint (metric * (1 << Shift))); };
    const uint32_t straight = fixed (1.0f), diagonal = fixed (1.4f), knight = fixed (2.1969f);
    const int width = mask.width, height = mask.height, step = width + 2 * Border;
    std::vector<uint32_t> temp (static_cast<size_t> (step) * (height + 2 * Border), Far);
    Field made (width, height);

    labels = Plane<int32_t> (width, height);

    int32_t next = 1;

    for (int y = 0; y < height; y++) {
	for (int x = 0; x < width; x++) {
	    if (mask (x, y) == 0) {
		labels (x, y) = next++;
	    }
	}
    }

    const auto at = [&] (int x, int y) -> uint32_t& {
	return temp[static_cast<size_t> (y + Border) * step + static_cast<size_t> (x + Border)];
    };
    // the first strictly better neighbour wins, in OpenCV's order
    const auto take = [&] (uint32_t& best, int32_t& label, int x, int y, uint32_t cost) {
	const uint32_t through = at (x, y) + cost;

	if (best > through) {
	    best = through;
	    label = labels (x, y);
	}
    };

    for (int y = 0; y < height; y++) {
	for (int x = 0; x < width; x++) {
	    if (mask (x, y) == 0) {
		at (x, y) = 0;
		continue;
	    }

	    uint32_t best = Far;
	    int32_t label = 0;

	    take (best, label, x - 1, y - 2, knight);
	    take (best, label, x + 1, y - 2, knight);
	    take (best, label, x - 2, y - 1, knight);
	    take (best, label, x - 1, y - 1, diagonal);
	    take (best, label, x, y - 1, straight);
	    take (best, label, x + 1, y - 1, diagonal);
	    take (best, label, x + 2, y - 1, knight);
	    take (best, label, x - 1, y, straight);
	    at (x, y) = best;
	    labels (x, y) = label;
	}
    }

    const float scale = 1.0f / (1 << Shift);

    for (int y = height - 1; y >= 0; y--) {
	for (int x = width - 1; x >= 0; x--) {
	    uint32_t best = at (x, y);
	    int32_t label = labels (x, y);

	    if (best > straight) {
		take (best, label, x + 1, y + 2, knight);
		take (best, label, x - 1, y + 2, knight);
		take (best, label, x + 2, y + 1, knight);
		take (best, label, x + 1, y + 1, diagonal);
		take (best, label, x, y + 1, straight);
		take (best, label, x - 1, y + 1, diagonal);
		take (best, label, x - 2, y + 1, knight);
		take (best, label, x + 1, y, straight);
		at (x, y) = best;
		labels (x, y) = label;
	    }

	    made (x, y) = static_cast<float> (std::min (best, Most)) * scale;
	}
    }

    return made;
}

Field distance3 (const Gray& mask) {
    constexpr uint32_t Far = INT32_MAX;
    constexpr uint32_t Most = INT32_MAX >> 2;
    constexpr int Shift = 16;
    const auto fixed = [] (float metric) { return static_cast<uint32_t> (std::nearbyint (metric * (1 << Shift))); };
    const uint32_t straight = fixed (0.955f), diagonal = fixed (1.3693f);
    const int width = mask.width, height = mask.height, step = width + 2;
    std::vector<uint32_t> temp (static_cast<size_t> (step) * (height + 2), Far);
    Field made (width, height);
    const auto at = [&] (int x, int y) -> uint32_t& {
	return temp[static_cast<size_t> (y + 1) * step + static_cast<size_t> (x + 1)];
    };

    for (int y = 0; y < height; y++) {
	for (int x = 0; x < width; x++) {
	    if (mask (x, y) == 0) {
		at (x, y) = 0;
		continue;
	    }

	    uint32_t best = at (x - 1, y - 1) + diagonal;

	    best = std::min (best, at (x, y - 1) + straight);
	    best = std::min (best, at (x + 1, y - 1) + diagonal);
	    best = std::min (best, at (x - 1, y) + straight);
	    at (x, y) = best;
	}
    }

    const float scale = 1.0f / (1 << Shift);

    for (int y = height - 1; y >= 0; y--) {
	for (int x = width - 1; x >= 0; x--) {
	    uint32_t best = at (x, y);

	    if (best > straight) {
		best = std::min (best, at (x + 1, y + 1) + diagonal);
		best = std::min (best, at (x, y + 1) + straight);
		best = std::min (best, at (x - 1, y + 1) + diagonal);
		best = std::min (best, at (x + 1, y) + straight);
		at (x, y) = best;
	    }

	    made (x, y) = static_cast<float> (std::min (best, Most)) * scale;
	}
    }

    return made;
}

Field pyrDown (const Field& from) {
    const int width = from.width, height = from.height;
    const int toWidth = (width + 1) / 2, toHeight = (height + 1) / 2;
    Field rows (toWidth, height);
    Field made (toWidth, toHeight);

    for (int y = 0; y < height; y++) {
	const float* line = from.row (y);

	for (int x = 0; x < toWidth; x++) {
	    const int c = 2 * x;

	    rows (x, y) = line[reflect101 (c, width)] * 6.0f
		+ (line[reflect101 (c - 1, width)] + line[reflect101 (c + 1, width)]) * 4.0f
		+ line[reflect101 (c - 2, width)] + line[reflect101 (c + 2, width)];
	}
    }

    for (int y = 0; y < toHeight; y++) {
	const int c = 2 * y;
	const float* r0 = rows.row (reflect101 (c - 2, height));
	const float* r1 = rows.row (reflect101 (c - 1, height));
	const float* r2 = rows.row (reflect101 (c, height));
	const float* r3 = rows.row (reflect101 (c + 1, height));
	const float* r4 = rows.row (reflect101 (c + 2, height));

	for (int x = 0; x < toWidth; x++) {
	    made (x, y) = (r2[x] * 6.0f + (r1[x] + r3[x]) * 4.0f + r0[x] + r4[x]) * (1.0f / 256.0f);
	}
    }

    return made;
}

Field gaussian5 (const Field& from) {
    constexpr float k0 = 0.375f, k1 = 0.25f, k2 = 0.0625f;
    const int width = from.width, height = from.height;
    const auto clampTo = [] (int p, int n) { return std::clamp (p, 0, n - 1); };
    Field across (width, height);
    Field made (width, height);

    for (int y = 0; y < height; y++) {
	const float* line = from.row (y);

	for (int x = 0; x < width; x++) {
	    across (x, y) = line[x] * k0 + (line[clampTo (x - 1, width)] + line[clampTo (x + 1, width)]) * k1
		+ (line[clampTo (x - 2, width)] + line[clampTo (x + 2, width)]) * k2;
	}
    }

    for (int y = 0; y < height; y++) {
	const float* r0 = across.row (clampTo (y - 2, height));
	const float* r1 = across.row (clampTo (y - 1, height));
	const float* r2 = across.row (y);
	const float* r3 = across.row (clampTo (y + 1, height));
	const float* r4 = across.row (clampTo (y + 2, height));

	for (int x = 0; x < width; x++) {
	    made (x, y) = r2[x] * k0 + (r1[x] + r3[x]) * k1 + (r0[x] + r4[x]) * k2;
	}
    }

    return made;
}
}
