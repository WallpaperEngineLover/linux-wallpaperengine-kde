#include "FogGround.h"
#include "FogSurface.h"
#include "ImageOps.h"
#include "SheetDepth.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cfloat>
#include <cmath>
#include <numbers>
#include <thread>
#include <utility>

// The two channels of the fog's relief picture as wallpaperui 2.9.74 makes them (`1801ABCD0`, `1803B8490`), with the
// arithmetic of its OpenCV 4.4
namespace WallpaperEngine::Editor::FogGround {
namespace {
    using ImageOps::Field;
    using ImageOps::Gray;
    using ImageOps::Rect;

    constexpr float Tiny = 1e-8f;

    int rounded (double value) { return static_cast<int> (std::nearbyint (value)); }

    template <typename Make> Field each (const Field& like, Make&& make) {
	Field made (like.width, like.height);

	for (size_t i = 0; i < made.at.size (); i++) {
	    made.at[i] = make (i);
	}

	return made;
    }

    Field times (const Field& a, const Field& b) {
	return each (a, [&] (size_t i) { return a.at[i] * b.at[i]; });
    }

    float smoothstep (float value) {
	const float t = std::clamp (value, 0.0f, 1.0f);

	return t * t * (3.0f - 2.0f * t);
    }

    std::vector<double> gaussianWeights (int size, double sigma) {
	std::vector<double> weights;
	double sum = 0;

	for (int i = 0; i < size; i++) {
	    const double x = i - (size - 1) * 0.5;

	    weights.push_back (std::exp (-0.5 * x * x / (sigma * sigma)));
	    sum += weights.back ();
	}

	for (double& weight : weights) {
	    weight /= sum;
	}

	return weights;
    }

    // every filter here repeats the border pixels
    Field gaussian (const Field& from, double sigma) {
	const int size = rounded (sigma * 8 + 1) | 1, half = size / 2, width = from.width, height = from.height;
	const std::vector<double> exact = gaussianWeights (size, sigma);
	const std::vector<float> weights (exact.begin (), exact.end ());
	Field across (width, height), made (width, height);
	std::vector<float> line (static_cast<size_t> (width) + size - 1);

	for (int y = 0; y < height; y++) {
	    const float* source = from.row (y);
	    float* target = across.row (y);

	    for (int x = 0; x < width + 2 * half; x++) {
		line[static_cast<size_t> (x)] = source[std::clamp (x - half, 0, width - 1)];
	    }

	    for (int k = 0; k < size; k++) {
		const float weight = weights[static_cast<size_t> (k)];
		const float* shifted = line.data () + k;

		for (int x = 0; x < width; x++) {
		    target[x] += shifted[x] * weight;
		}
	    }
	}

	for (int y = 0; y < height; y++) {
	    float* target = made.row (y);

	    for (int k = 0; k < size; k++) {
		const float weight = weights[static_cast<size_t> (k)];
		const float* source = across.row (std::clamp (y + k - half, 0, height - 1));

		for (int x = 0; x < width; x++) {
		    target[x] += source[x] * weight;
		}
	    }
	}

	return made;
    }

    // the 8 bit variant sums in fixed point, eight fraction bits a weight
    Gray gaussian (const Gray& from, double sigma) {
	const int size = rounded (sigma * 6 + 1) | 1, half = size / 2, width = from.width, height = from.height;
	const std::vector<double> exact = gaussianWeights (size, sigma);
	std::vector<uint32_t> weights (exact.size ());
	double error = 0;
	uint32_t total = 0;

	for (int i = 0; i < half; i++) {
	    const double wanted = exact[static_cast<size_t> (i)] * 256.0 + error;
	    const auto weight = static_cast<uint32_t> (rounded (wanted));

	    error = wanted - weight;
	    weights[static_cast<size_t> (i)] = weights[static_cast<size_t> (size - 1 - i)] = weight;
	    total += 2 * weight;
	}

	weights[static_cast<size_t> (half)] = 256 - total;

	ImageOps::Plane<uint32_t> across (width, height);
	Gray made (width, height);

	for (int y = 0; y < height; y++) {
	    for (int x = 0; x < width; x++) {
		for (int k = 0; k < size; k++) {
		    across (x, y)
			+= weights[static_cast<size_t> (k)] * from (std::clamp (x + k - half, 0, width - 1), y);
		}
	    }
	}

	std::vector<uint32_t> sum;

	for (int y = 0; y < height; y++) {
	    sum.assign (static_cast<size_t> (width), 1U << 15);

	    for (int k = 0; k < size; k++) {
		const uint32_t* source = across.row (std::clamp (y + k - half, 0, height - 1));

		for (int x = 0; x < width; x++) {
		    sum[static_cast<size_t> (x)] += weights[static_cast<size_t> (k)] * source[x];
		}
	    }

	    for (int x = 0; x < width; x++) {
		made (x, y) = static_cast<uint8_t> (std::min (sum[static_cast<size_t> (x)] >> 16, 255U));
	    }
	}

	return made;
    }

    Field quotient (const Field& sum, const Field& weight, float least = Tiny) {
	return each (sum, [&] (size_t i) { return sum.at[i] / std::max (weight.at[i], least); });
    }

    Field smoothed (const Field& from, const Field& weight, double sigma) {
	return quotient (gaussian (times (from, weight), sigma), gaussian (weight, sigma));
    }

    Field median (const Field& from, int size) {
	const int half = size / 2;
	Field made (from.width, from.height);
	std::vector<float> near (static_cast<size_t> (size) * size);

	for (int y = 0; y < from.height; y++) {
	    for (int x = 0; x < from.width; x++) {
		auto next = near.begin ();

		for (int dy = -half; dy <= half; dy++) {
		    const float* source = from.row (std::clamp (y + dy, 0, from.height - 1));

		    for (int dx = -half; dx <= half; dx++) {
			*next++ = source[std::clamp (x + dx, 0, from.width - 1)];
		    }
		}

		const auto middle = near.begin () + size * size / 2;

		std::nth_element (near.begin (), middle, near.end ());
		made (x, y) = *middle;
	    }
	}

	return made;
    }

    Field boxed (const Field& from, int reach) {
	const int width = from.width, height = from.height;
	const double scale = 1.0 / ((2.0 * reach + 1) * (2.0 * reach + 1));
	ImageOps::Plane<double> across (width, height);
	Field made (width, height);

	for (int y = 0; y < height; y++) {
	    const float* source = from.row (y);
	    double sum = 0;

	    for (int x = -reach; x <= reach; x++) {
		sum += source[std::clamp (x, 0, width - 1)];
	    }

	    for (int x = 0; x < width; x++) {
		across (x, y) = sum;
		sum += static_cast<double> (source[std::min (x + reach + 1, width - 1)])
		    - source[std::max (x - reach, 0)];
	    }
	}

	for (int x = 0; x < width; x++) {
	    double sum = 0;

	    for (int y = -reach; y <= reach; y++) {
		sum += across (x, std::clamp (y, 0, height - 1));
	    }

	    for (int y = 0; y < height; y++) {
		made (x, y) = static_cast<float> (sum * scale);
		sum += across (x, std::min (y + reach + 1, height - 1)) - across (x, std::max (y - reach, 0));
	    }
	}

	return made;
    }

    // fillConvexPoly with four fraction bits, 8 connected
    void fillTriangle (Gray& mask, const std::array<std::array<int64_t, 2>, 3>& corners) {
	constexpr int Shift = 16;
	constexpr int64_t One = 1 << Shift;
	constexpr int Fraction = 4;
	const auto put = [&mask] (int64_t x, int64_t y) {
	    if (x >= 0 && y >= 0 && x < mask.width && y < mask.height) {
		mask (static_cast<int> (x), static_cast<int> (y)) = 255;
	    }
	};
	const auto line = [&] (std::array<int64_t, 2> from, std::array<int64_t, 2> to) {
	    const int64_t wide = std::abs (to[0] - from[0]), high = std::abs (to[1] - from[1]);
	    const size_t along = wide > high ? 0 : 1, other = 1 - along;

	    if (to[along] < from[along]) {
		std::swap (from, to);
	    }

	    const int64_t step = (to[other] - from[other]) * One / (std::max (wide, high) | 1);
	    const int64_t count = (to[along] - from[along]) >> Shift;
	    int64_t place = from[other] + One / 2;
	    const int64_t first = (from[along] + One / 2) >> Shift;

	    put ((to[0] + One / 2) >> Shift, (to[1] + One / 2) >> Shift);

	    for (int64_t i = 0; i <= count; i++, place += step) {
		along == 0 ? put (first + i, place >> Shift) : put (place >> Shift, first + i);
	    }
	};
	const auto scaled = [] (int64_t value) { return value * (One >> Fraction); };
	const auto whole = [] (int64_t value) { return (value + (1 << Fraction) / 2) >> Fraction; };
	size_t top = 0;

	for (size_t i = 0; i < 3; i++) {
	    const auto& a = corners[(i + 2) % 3];
	    const auto& b = corners[i];

	    line ({ scaled (a[0]), scaled (a[1]) }, { scaled (b[0]), scaled (b[1]) });
	    top = b[1] < corners[top][1] ? i : top;
	}

	struct Side {
	    size_t at = 0;
	    size_t turn = 0;
	    int64_t end = 0;
	    int64_t x = -One;
	    int64_t step = 0;
	};

	int64_t y = whole (corners[top][1]);
	const int64_t last
	    = std::min<int64_t> (whole (std::max ({ corners[0][1], corners[1][1], corners[2][1] })), mask.height - 1);
	std::array<Side, 2> sides { { { top, 1, y }, { top, 2, y } } };
	int left = 3;

	do {
	    for (Side& side : sides) {
		if (y < side.end) {
		    continue;
		}

		size_t from = side.at, to = (from + side.turn) % 3;

		for (; left-- > 0; from = to, to = (to + side.turn) % 3) {
		    if (const int64_t end = whole (corners[to][1]); end > y) {
			side.step = (scaled (corners[to][0] - corners[from][0]) * 2 + (end - y)) / (2 * (end - y));
			side.x = scaled (corners[from][0]);
			side.end = end;
			side.at = to;
			break;
		    }
		}
	    }

	    if (left < 0) {
		break;
	    }

	    const auto [low, high] = std::minmax (sides[0].x, sides[1].x);

	    for (int64_t x = (low + One / 2) >> Shift; x <= (high + One / 2) >> Shift; x++) {
		put (x, y);
	    }

	    for (Side& side : sides) {
		side.x += side.step;
	    }
	} while (++y <= last);
    }

    Gray coverage (const Mesh& ground, int width, int height) {
	Gray mask (width, height);
	const double across = (width - 1) * (16.0 / FogSurface::FullScale);
	const double down = (height - 1) * (16.0 / FogSurface::FullScale);

	for (const auto& face : ground.triangles) {
	    std::array<std::array<int64_t, 2>, 3> corners {};

	    for (size_t c = 0; c < 3; c++) {
		const auto& sample = ground.samples[face[c]];

		corners[c] = { rounded (sample[0] * across), rounded (sample[1] * down) };
	    }

	    fillTriangle (mask, corners);
	}

	return mask;
    }

    Field lightness (const TextureImage& picture, const Gray& mask) {
	std::array<float, 256> linear {};

	for (size_t i = 0; i < linear.size (); i++) {
	    const float value = static_cast<float> (i) / 255.0f;

	    linear[i] = value <= 0.04045f ? value / 12.92f : std::pow ((value + 0.055f) / 1.055f, 2.4f);
	}

	Field made (picture.width, picture.height);

	for (size_t i = 0; i < made.at.size (); i++) {
	    const uint8_t* pixel = &picture.rgba[i * 4];

	    if (mask.at[i] != 0) {
		made.at[i] = std::log2 (
		    linear[pixel[1]] * 0.7152f + linear[pixel[2]] * 0.0722f + linear[pixel[0]] * 0.2126f + 0.006f
		);
	    }
	}

	return made;
    }

    // a bilateral filter in steps of 0.221, `guide` says which values belong together
    Field bilateral (const Field& from, const Field& guide, const Field& weight, double sigma) {
	constexpr double Step = 0.221;
	const auto [least, most] = std::ranges::minmax (guide.at);
	const double low = std::floor (least / Step) * Step;
	const Field place = each (guide, [&] (size_t i) { return static_cast<float> ((guide.at[i] - low) / Step); });
	Field made (from.width, from.height);

	for (int level = 0; level <= static_cast<int> (std::ceil ((most - low) / Step)); level++) {
	    const Field share = each (place, [&] (size_t i) {
		return std::max (1.0f - std::abs (place.at[i] - static_cast<float> (level)), 0.0f);
	    });

	    if (std::ranges::none_of (share.at, [] (float part) { return part != 0.0f; })) {
		continue;
	    }

	    const Field like = each (guide, [&] (size_t i) {
		const auto far = static_cast<float> ((guide.at[i] - (level * Step + low)) / 0.34);

		return std::exp (-0.5f * far * far) * weight.at[i];
	    });
	    const Field value = smoothed (from, like, sigma);

	    for (size_t i = 0; i < made.at.size (); i++) {
		made.at[i] += share.at[i] * value.at[i];
	    }
	}

	return made;
    }

    Field guided (const Field& guide, const Field& from, const Field& weight, int reach) {
	const Field count = boxed (weight, reach);
	const auto mean = [&] (const Field& of) { return quotient (boxed (times (of, weight), reach), count, 1e-6f); };
	const Field meanGuide = mean (guide), meanFrom = mean (from);
	const Field square = mean (times (guide, guide)), product = mean (times (guide, from));
	const Field slope = each (guide, [&] (size_t i) {
	    const float variance = std::max (square.at[i] - meanGuide.at[i] * meanGuide.at[i], 0.0f);

	    return (product.at[i] - meanGuide.at[i] * meanFrom.at[i]) / (variance + 0.0144f);
	});
	const Field rest
	    = mean (each (guide, [&] (size_t i) { return meanFrom.at[i] - slope.at[i] * meanGuide.at[i]; }));
	const Field steep = mean (slope);

	return each (guide, [&] (size_t i) { return steep.at[i] * guide.at[i] + rest.at[i]; });
    }

    // cv::phase
    float phase (float x, float y) {
	constexpr auto Degrees = static_cast<float> (180.0 / std::numbers::pi);
	constexpr float P1 = 0.9997878412794807f * Degrees, P3 = -0.3258083974640975f * Degrees,
			P5 = 0.1555786518463281f * Degrees, P7 = -0.04432655554792128f * Degrees;
	const float wide = std::abs (x), high = std::abs (y);
	const float c = std::min (wide, high) / (std::max (wide, high) + static_cast<float> (DBL_EPSILON)),
		    square = c * c;
	float angle = (((P7 * square + P5) * square + P3) * square + P1) * c;

	angle = wide >= high ? angle : 90.0f - angle;
	angle = x < 0 ? 180.0f - angle : angle;
	angle = y < 0 ? 360.0f - angle : angle;

	return angle * static_cast<float> (std::numbers::pi / 180.0);
    }

    struct Tap {
	int x;
	int y;
	float weight;
    };

    Field filtered (const Field& from, const std::vector<Tap>& taps, int reach) {
	const int width = from.width, height = from.height;
	Field wide (width + 2 * reach, height), made (width, height);

	for (int y = 0; y < height; y++) {
	    for (int x = 0; x < wide.width; x++) {
		wide (x, y) = from (std::clamp (x - reach, 0, width - 1), y);
	    }
	}

	for (int y = 0; y < height; y++) {
	    float* target = made.row (y);

	    for (const Tap& tap : taps) {
		const float* source = wide.row (std::clamp (y + tap.y, 0, height - 1)) + reach + tap.x;

		for (int x = 0; x < width; x++) {
		    target[x] += source[x] * tap.weight;
		}
	    }
	}

	return made;
    }

    constexpr int Directions = 12;

    struct Grain {
	Field value;
	// how much a place has one direction, 0 - 1
	Field coherence;
	Field ridge;
    };

    std::vector<Tap> directionTaps (int direction, double size, int reach) {
	const double angle = direction * std::numbers::pi / Directions;
	const double c = std::cos (angle), s = std::sin (angle);
	const auto length = static_cast<float> (size) * 0.021f;
	const float thickness = std::max (0.85f, static_cast<float> (size) * 0.0018f);
	std::vector<Tap> taps;
	double sum = 0;

	for (int y = -reach; y <= reach; y++) {
	    for (int x = -reach; x <= reach; x++) {
		const double along = (x * c + y * s) / length, beside = (x * s - y * c) / thickness;
		const auto weight = static_cast<float> (std::exp (-0.5 * (along * along + beside * beside)));

		sum += weight;

		if (weight > 1e-8f) {
		    taps.push_back ({ x, y, weight });
		}
	    }
	}

	for (Tap& tap : taps) {
	    tap.weight = static_cast<float> (tap.weight / sum);
	}

	return taps;
    }

    // remap with INTER_LINEAR, places in steps of 1/32
    std::array<float, 2> sampled (const Field& value, const Field& weight, float x, float y) {
	const int atX = rounded (x * 32.0f), atY = rounded (y * 32.0f);
	const float fx = static_cast<float> (atX & 31) / 32.0f, fy = static_cast<float> (atY & 31) / 32.0f;
	const int x0 = std::clamp (atX >> 5, 0, value.width - 1), x1 = std::clamp ((atX >> 5) + 1, 0, value.width - 1);
	const int y0 = std::clamp (atY >> 5, 0, value.height - 1),
		  y1 = std::clamp ((atY >> 5) + 1, 0, value.height - 1);
	const auto of = [&] (const Field& field) {
	    return field (x0, y0) * ((1.0f - fx) * (1.0f - fy)) + field (x1, y0) * (fx * (1.0f - fy))
		+ field (x0, y1) * ((1.0f - fx) * fy) + field (x1, y1) * (fx * fy);
	};

	return { of (value), of (weight) };
    }

    Field ridges (const Field& value, const Field& weight, const Field& direction, float size) {
	Field made (value.width, value.height);

	for (int y = 0; y < value.height; y++) {
	    for (int x = 0; x < value.width; x++) {
		const float angle = direction (x, y) * 0.261799395f;
		const float across = -std::sin (angle), down = std::cos (angle);

		for (const float part : { 0.007f, 0.016f, 0.03f }) {
		    const float dx = across * (size * part), dy = down * (size * part);
		    const auto a = sampled (value, weight, static_cast<float> (x) - dx, static_cast<float> (y) - dy);
		    const auto b = sampled (value, weight, static_cast<float> (x) + dx, static_cast<float> (y) + dy);

		    if (std::min (a[1], b[1]) <= 0.75f) {
			continue;
		    }

		    const auto [low, high] = std::minmax ({ value (x, y) - a[0], value (x, y) - b[0] });
		    const float height = std::min (0.0f, high) + std::max (0.0f, low);

		    if (std::abs (height) > std::abs (made (x, y))) {
			made (x, y) = height;
		    }
		}
	    }
	}

	return made;
    }

    Grain grainOf (const Field& light, const Field& weight, double size) {
	const Field soft = gaussian (median (light, 3), std::max (0.65f, static_cast<float> (size) * 0.0015f));
	Field slopeX = ImageOps::sobel (soft, true), slopeY = ImageOps::sobel (soft, false);

	for (Field* slope : { &slopeX, &slopeY }) {
	    for (float& value : slope->at) {
		value *= 0.125f;
	    }
	}

	const Field near = gaussian (weight, size * 0.009);
	const auto tensor = [&] (const Field& a, const Field& b) {
	    return quotient (gaussian (times (times (a, b), weight), size * 0.009), near);
	};
	const Field xx = tensor (slopeX, slopeX), yy = tensor (slopeY, slopeY), xy = tensor (slopeX, slopeY);
	const Field direction = each (light, [&] (size_t i) {
	    const float place = phase (xx.at[i] - yy.at[i], 2.0f * xy.at[i]) * 1.909859317102744f + 6.0f;

	    return place >= 12.0f ? place - 12.0f : place;
	});
	Grain made;

	made.coherence = each (light, [&] (size_t i) {
	    const float x = xx.at[i] - yy.at[i], y = 2.0f * xy.at[i];

	    return std::sqrt (x * x + y * y) / (xx.at[i] + yy.at[i] + 0.0005f);
	});

	const Field weighted = times (soft, weight);
	const int reach = rounded (static_cast<float> (size) * 0.021f * 2.7f);
	std::array<Field, Directions> values;
	std::atomic<int> next = 0;
	const auto work = [&] {
	    for (int o = next++; o < Directions; o = next++) {
		const std::vector<Tap> taps = directionTaps (o, size, reach);

		values[static_cast<size_t> (o)]
		    = quotient (filtered (weighted, taps, reach), filtered (weight, taps, reach), 1e-5f);
	    }
	};
	std::vector<std::jthread> others;

	for (unsigned i = 1; i < std::clamp (std::thread::hardware_concurrency (), 1U, 6U); i++) {
	    others.emplace_back (work);
	}

	work ();
	others.clear ();
	made.value = Field (light.width, light.height);

	for (int o = 0; o < Directions; o++) {
	    for (size_t i = 0; i < light.at.size (); i++) {
		const float far = std::abs (direction.at[i] - static_cast<float> (o));

		made.value.at[i]
		    += std::max (1.0f - std::min (far, 12.0f - far), 0.0f) * values[static_cast<size_t> (o)].at[i];
	    }
	}

	made.ridge = ridges (made.value, weight, direction, static_cast<float> (size));

	return made;
    }

    Field pieces (const Field& height, const Gray& solid, float contrast, float size) {
	const float area = size * size;
	const float low = std::max (0.31f, 0.28f * contrast), high = std::max (0.58f, 0.55f * contrast);
	const int smallest = std::max (5, static_cast<int> (area * 0.00012f));
	const int strongest = std::max (2, rounded (area * 2.5e-5f));
	const int hole = std::max (5, static_cast<int> (area * 8e-5f));
	Gray mask (height.width, height.height);

	for (size_t i = 0; i < mask.at.size (); i++) {
	    mask.at[i] = height.at[i] > low && solid.at[i] != 0;
	}

	ImageOps::Plane<int32_t> labels;
	const auto count = [&] {
	    const int found = ImageOps::components (mask, labels);
	    std::vector<std::array<int, 2>> sizes (static_cast<size_t> (found));

	    for (size_t i = 0; i < labels.at.size (); i++) {
		auto& piece = sizes[static_cast<size_t> (labels.at[i])];

		piece[0]++;
		piece[1] += height.at[i] > high;
	    }

	    return sizes;
	};
	const auto found = count ();

	for (size_t i = 0; i < mask.at.size (); i++) {
	    const auto label = static_cast<size_t> (labels.at[i]);

	    mask.at[i] = label == 0 || found[label][0] < smallest || found[label][1] < strongest;
	}

	const auto holes = count ();
	const Field shape = each (height, [&] (size_t i) {
	    const auto label = static_cast<size_t> (labels.at[i]);

	    return solid.at[i] != 0 && (label == 0 || holes[label][0] < hole) ? 1.0f : 0.0f;
	});

	return gaussian (shape, std::max (0.65f, size * 0.0018f));
    }

    float percentile (const std::vector<float>& sorted, double part) {
	const double place = static_cast<double> (sorted.size () - 1) * part;
	const float low = sorted[static_cast<size_t> (std::floor (place))];

	return static_cast<float> (place - std::floor (place)) * (sorted[static_cast<size_t> (std::ceil (place))] - low)
	    + low;
    }

    // what is raised (up to 1) and what is sunk (down to -1), without the grain of the picture and its large shades
    Field heights (const Field& light, const Field& weight, const Gray& solid, double size) {
	const int width = light.width, height = light.height;
	const double shrink = std::min (240.0 / size, 1.0);
	const int small = std::max (1, rounded (width * shrink)), low = std::max (1, rounded (height * shrink));
	const bool full = small == width && low == height;
	const Field weightSmall = ImageOps::resizeArea (weight, small, low);
	const auto shrunk = [&] (const Field& of) {
	    return full ? of : quotient (ImageOps::resizeArea (times (of, weight), small, low), weightSmall);
	};
	const Field clean = median (light, 5), cleanSmall = shrunk (clean);
	const double sigma = size * shrink * 0.0125;
	Field value = smoothed (cleanSmall, weightSmall, sigma);

	for (int i = 0; i < 3; i++) {
	    value = bilateral (cleanSmall, value, weightSmall, sigma);
	}

	if (!full) {
	    value = quotient (
		ImageOps::resizeLinear (times (value, weightSmall), width, height),
		ImageOps::resizeLinear (weightSmall, width, height)
	    );
	}

	value = guided (clean, value, weight, std::max (2, rounded (static_cast<float> (size) * 0.006f)));

	const Grain grain = grainOf (light, weight, size);
	std::vector<float> sorted;

	for (size_t i = 0; i < value.at.size (); i++) {
	    value.at[i] += smoothstep ((grain.coherence.at[i] - 0.2f) / 0.5f) * (grain.value.at[i] - value.at[i]);

	    if (solid.at[i] != 0) {
		sorted.push_back (value.at[i]);
	    }
	}

	std::ranges::sort (sorted);

	const float middle = percentile (sorted, 0.5);
	const float contrast = std::max (1.0f, (percentile (sorted, 0.9) - percentile (sorted, 0.1)) * 0.5f);
	const Field shade
	    = ImageOps::resizeLinear (smoothed (shrunk (value), weightSmall, size * shrink * 0.09), width, height);

	for (size_t i = 0; i < value.at.size (); i++) {
	    value.at[i] -= (shade.at[i] - middle) * 0.32f;
	    value.at[i] += std::clamp (grain.ridge.at[i], -1.5f, 1.5f)
		* smoothstep ((grain.coherence.at[i] - 0.26f) / 0.42f) * 0.55f;
	    value.at[i] -= middle;
	}

	const Field raised = pieces (value, solid, contrast, static_cast<float> (size));
	const Field sunk = pieces (
	    each (value, [&] (size_t i) { return -value.at[i]; }), solid, contrast, static_cast<float> (size)
	);

	return each (value, [&] (size_t i) {
	    const float strength
		= 0.5f * smoothstep ((std::abs (value.at[i]) - 0.28f) / static_cast<float> (contrast * 0.95 - 0.28));
	    const float up = value.at[i] > 0 ? strength : 0.0f, down = value.at[i] < 0 ? strength : 0.0f;

	    return raised.at[i] * (0.5f + up) - sunk.at[i] * (0.5f + down);
	});
    }

    Gray lightAndShadow (const TextureImage& picture, const Mesh& ground) {
	const int width = picture.width, height = picture.height, shorter = std::min (width, height);
	const Gray mask = coverage (ground, width, height);
	const double shrink = std::min ({ 1.0, 640.0 / shorter, 1400.0 / std::max (width, height) });
	const int small = std::max (1, rounded (width * shrink)), low = std::max (1, rounded (height * shrink));
	Gray made (width, height, 1, 128);
	Field inside (width, height);

	for (size_t i = 0; i < mask.at.size (); i++) {
	    inside.at[i] = mask.at[i] != 0 ? 1.0f : 0.0f;
	}

	const Field weight = ImageOps::resizeArea (inside, small, low);
	const Field light = quotient (ImageOps::resizeArea (lightness (picture, mask), small, low), weight);
	Gray some (small, low);

	for (size_t i = 0; i < some.at.size (); i++) {
	    some.at[i] = static_cast<double> (weight.at[i]) > 0.01;
	}

	const Rect used = ImageOps::bounds (some);

	if (used.width <= 0 || used.height <= 0) {
	    return made;
	}

	const Rect part = ImageOps::grown (used, 12, small, low);
	const Field weightPart = ImageOps::cut (weight, part);
	Field lightPart = ImageOps::cut (light, part);
	Gray solid (part.width, part.height);

	for (size_t i = 0; i < solid.at.size (); i++) {
	    solid.at[i] = weightPart.at[i] > 0.5f;
	}

	if (ImageOps::count (solid) == 0) {
	    return made;
	}

	Field away;
	lightPart = SheetDepthDetail::nearestFill (solid, lightPart, away);

	Field all (small, low);

	ImageOps::paste (
	    all, times (heights (lightPart, weightPart, solid, std::min (small, low)), weightPart), part.x, part.y
	);

	const Field large = ImageOps::resizeLinear (all, width, height);
	const Field cover = ImageOps::resizeLinear (weight, width, height);

	for (size_t i = 0; i < made.at.size (); i++) {
	    if (mask.at[i] != 0) {
		const float value = large.at[i] / std::max (0.01f, cover.at[i]);

		made.at[i] = ImageOps::saturate ((value >= 0 ? 127.0f : 128.0f) * value + 128.0f);
	    }
	}

	const double sigma = shorter * 0.0015;
	const Rect rim
	    = ImageOps::grown (ImageOps::bounds (mask), static_cast<int> (std::ceil (sigma * 4.0)), width, height);
	const Gray sharp = ImageOps::cut (made, rim);
	Field values (rim.width, rim.height);

	std::ranges::copy (sharp.at, values.at.begin ());

	const Field soft = smoothed (values, ImageOps::cut (inside, rim), sigma);

	for (int y = 0; y < rim.height; y++) {
	    for (int x = 0; x < rim.width; x++) {
		if (mask (rim.x + x, rim.y + y) != 0) {
		    made (rim.x + x, rim.y + y) = ImageOps::saturate (soft (x, y));
		}
	    }
	}

	return made;
    }

    Gray bumps (const TextureImage& picture) {
	Gray grey (picture.width, picture.height);

	for (size_t i = 0; i < grey.at.size (); i++) {
	    const uint8_t* pixel = &picture.rgba[i * 4];

	    // cvtColor's 15 bit weights
	    grey.at[i]
		= static_cast<uint8_t> ((pixel[0] * 9798 + pixel[1] * 19235 + pixel[2] * 3735 + (1 << 14)) >> 15);
	}

	Gray made = gaussian (grey, 1.4);
	const Gray coarse = gaussian (grey, 16.0);

	for (size_t i = 0; i < made.at.size (); i++) {
	    const auto detail = static_cast<float> (made.at[i] - coarse.at[i]);

	    made.at[i] = ImageOps::saturate (std::tanh (detail / 36.975f) * 127.0f + 128.0f);
	}

	return made;
    }
}

TextureImage relief (const TextureImage& picture, const Mesh& ground) {
    const Gray red = bumps (picture), green = lightAndShadow (picture, ground);
    TextureImage made { picture.width, picture.height, std::vector<uint8_t> (picture.rgba.size (), 255) };

    for (size_t i = 0; i < red.at.size (); i++) {
	made.rgba[i * 4] = red.at[i];
	made.rgba[i * 4 + 1] = green.at[i];
	made.rgba[i * 4 + 2] = 0;
    }

    return made;
}
}
