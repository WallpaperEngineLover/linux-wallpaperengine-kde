#include "ForegroundSeparation.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <stdexcept>

namespace WallpaperEngine::Editor {
namespace {
    using Color = std::array<float, 3>;

    struct Component {
	Color mean {};
	std::array<float, 9> inverse {};
	float cost = 0.0f;
    };

    struct Mixture {
	std::vector<Component> components;

	[[nodiscard]] float cost (const Color& c) const {
	    float best = 1e9f;

	    for (const Component& k : components) {
		const float d0 = c[0] - k.mean[0];
		const float d1 = c[1] - k.mean[1];
		const float d2 = c[2] - k.mean[2];
		const float m = d0 * (k.inverse[0] * d0 + k.inverse[1] * d1 + k.inverse[2] * d2)
		    + d1 * (k.inverse[3] * d0 + k.inverse[4] * d1 + k.inverse[5] * d2)
		    + d2 * (k.inverse[6] * d0 + k.inverse[7] * d1 + k.inverse[8] * d2);

		best = std::min (best, k.cost + 0.5f * m);
	    }

	    return best;
	}
    };

    bool invert3 (const std::array<float, 9>& m, std::array<float, 9>& out, float& determinant) {
	const float a = m[0], b = m[1], c = m[2], d = m[3], e = m[4], f = m[5], g = m[6], h = m[7], i = m[8];
	const float det = a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g);

	if (std::abs (det) < 1e-9f) {
	    return false;
	}

	const float inv = 1.0f / det;

	out = { (e * i - f * h) * inv, (c * h - b * i) * inv, (b * f - c * e) * inv,
		(f * g - d * i) * inv, (a * i - c * g) * inv, (c * d - a * f) * inv,
		(d * h - e * g) * inv, (b * g - a * h) * inv, (a * e - b * d) * inv };
	determinant = det;

	return true;
    }

    struct Clustering {
	std::vector<Color> centres;
	std::vector<size_t> owner;
    };

    Clustering kMeans (const std::vector<Color>& samples, const size_t clusters) {
	Clustering result { std::vector<Color> (clusters), std::vector<size_t> (samples.size (), 0) };
	auto& centres = result.centres;
	auto& owner = result.owner;

	for (size_t k = 0; k < clusters; k++) {
	    centres[k] = samples[(2 * k + 1) * samples.size () / (2 * clusters)];
	}

	for (int round = 0; round < 6; round++) {
	    std::vector<std::array<double, 4>> sums (clusters, { 0, 0, 0, 0 });

	    for (size_t i = 0; i < samples.size (); i++) {
		float best = 1e30f;

		for (size_t k = 0; k < clusters; k++) {
		    const float d0 = samples[i][0] - centres[k][0];
		    const float d1 = samples[i][1] - centres[k][1];
		    const float d2 = samples[i][2] - centres[k][2];
		    const float d = d0 * d0 + d1 * d1 + d2 * d2;

		    if (d < best) {
			best = d;
			owner[i] = k;
		    }
		}

		auto& sum = sums[owner[i]];

		sum[0] += samples[i][0];
		sum[1] += samples[i][1];
		sum[2] += samples[i][2];
		sum[3] += 1.0;
	    }

	    for (size_t k = 0; k < clusters; k++) {
		if (sums[k][3] > 0) {
		    centres[k]
			= { static_cast<float> (sums[k][0] / sums[k][3]), static_cast<float> (sums[k][1] / sums[k][3]),
			    static_cast<float> (sums[k][2] / sums[k][3]) };
		}
	    }
	}

	return result;
    }

    std::optional<Component>
    clusterComponent (const std::vector<Color>& samples, const Clustering& clustering, const size_t k) {
	std::array<double, 9> covariance {};
	double count = 0;

	for (size_t i = 0; i < samples.size (); i++) {
	    if (clustering.owner[i] != k) {
		continue;
	    }

	    const Color& centre = clustering.centres[k];
	    const double d[3] = { samples[i][0] - centre[0], samples[i][1] - centre[1], samples[i][2] - centre[2] };

	    for (int r = 0; r < 3; r++) {
		for (int c = 0; c < 3; c++) {
		    covariance[static_cast<size_t> (r) * 3 + c] += d[r] * d[c];
		}
	    }

	    count += 1;
	}

	if (count < 1) {
	    return std::nullopt;
	}

	std::array<float, 9> matrix {};

	for (size_t n = 0; n < 9; n++) {
	    matrix[n] = static_cast<float> (covariance[n] / count);
	}

	// the pictures are 8 bit: a flat cluster still needs a spread of a few levels, or its density is a spike
	matrix[0] += 12.0f;
	matrix[4] += 12.0f;
	matrix[8] += 12.0f;

	Component component;
	float determinant = 1.0f;

	component.mean = clustering.centres[k];

	if (!invert3 (matrix, component.inverse, determinant) || determinant <= 0.0f) {
	    return std::nullopt;
	}

	component.cost = -std::log (static_cast<float> (count / static_cast<double> (samples.size ())))
	    + 0.5f * std::log (determinant);

	return component;
    }

    // a mixture of up to 5 colour clusters (k-means from an even spread over the brightness order, then a mean and a
    // covariance per cluster); costs are the negative log of weight times density
    Mixture fit (std::vector<Color> samples) {
	Mixture mixture;

	if (samples.empty ()) {
	    return mixture;
	}

	const size_t clusters = std::min<size_t> (5, std::max<size_t> (1, samples.size () / 8));

	std::sort (samples.begin (), samples.end (), [] (const Color& a, const Color& b) {
	    return a[0] + a[1] + a[2] < b[0] + b[1] + b[2];
	});

	const Clustering clustering = kMeans (samples, clusters);

	for (size_t k = 0; k < clusters; k++) {
	    if (auto component = clusterComponent (samples, clustering, k)) {
		mixture.components.push_back (*component);
	    }
	}

	return mixture;
    }

    struct Work {
	int width = 0;
	int height = 0;
	std::vector<Color> colour;
	std::vector<uint8_t> seed;
    };

    Work shrink (const TextureImage& image, const std::vector<uint8_t>& marks, int longSide) {
	const double scale = std::min (1.0, static_cast<double> (longSide) / std::max (image.width, image.height));
	Work work;

	work.width = std::max (1, static_cast<int> (std::lround (image.width * scale)));
	work.height = std::max (1, static_cast<int> (std::lround (image.height * scale)));
	work.colour.assign (static_cast<size_t> (work.width) * work.height, { 0, 0, 0 });
	work.seed.assign (work.colour.size (), 0);

	for (int y = 0; y < work.height; y++) {
	    const int y0 = static_cast<int> (static_cast<long long> (y) * image.height / work.height);
	    const int y1
		= std::max (y0 + 1, static_cast<int> ((static_cast<long long> (y) + 1) * image.height / work.height));

	    for (int x = 0; x < work.width; x++) {
		const int x0 = static_cast<int> (static_cast<long long> (x) * image.width / work.width);
		const int x1
		    = std::max (x0 + 1, static_cast<int> ((static_cast<long long> (x) + 1) * image.width / work.width));
		double sum[3] = { 0, 0, 0 };
		double weight = 0;
		int foreground = 0;
		int background = 0;

		for (int sy = y0; sy < y1 && sy < image.height; sy++) {
		    for (int sx = x0; sx < x1 && sx < image.width; sx++) {
			const size_t at = static_cast<size_t> (sy) * image.width + sx;
			const double alpha = image.rgba[at * 4 + 3] / 255.0;

			sum[0] += image.rgba[at * 4] * alpha;
			sum[1] += image.rgba[at * 4 + 1] * alpha;
			sum[2] += image.rgba[at * 4 + 2] * alpha;
			weight += alpha;

			if (!marks.empty ()) {
			    foreground += marks[at] == static_cast<uint8_t> (SeparationMark::Foreground);
			    background += marks[at] == static_cast<uint8_t> (SeparationMark::Background);
			}
		    }
		}

		const size_t to = static_cast<size_t> (y) * work.width + x;

		if (weight > 0) {
		    work.colour[to] = { static_cast<float> (sum[0] / weight), static_cast<float> (sum[1] / weight),
					static_cast<float> (sum[2] / weight) };
		}

		if (foreground > 0 || background > 0) {
		    work.seed[to] = foreground >= background ? 1 : 2;
		}
	    }
	}

	return work;
    }

    float sigmoid (float x) { return 1.0f / (1.0f + std::exp (-std::clamp (x, -30.0f, 30.0f))); }

    // a pixel past the border counts as background for a dilation and as foreground for an erosion
    bool discHit (const std::vector<uint8_t>& in, int width, int height, int x, int y, int radius, bool grow) {
	const int limit = radius * radius;

	for (int dy = -radius; dy <= radius; dy++) {
	    for (int dx = -radius; dx <= radius; dx++) {
		if (dx * dx + dy * dy > limit) {
		    continue;
		}

		const int nx = x + dx;
		const int ny = y + dy;
		const bool value = nx >= 0 && ny >= 0 && nx < width && ny < height
		    ? in[static_cast<size_t> (ny) * width + nx] != 0
		    : !grow;

		if (value == grow) {
		    return grow;
		}
	    }
	}

	return !grow;
    }

    std::vector<uint8_t> morphology (const std::vector<uint8_t>& in, int width, int height, int radius, bool grow) {
	std::vector<uint8_t> out (in.size (), grow ? 0 : 1);

	for (int y = 0; y < height; y++) {
	    for (int x = 0; x < width; x++) {
		out[static_cast<size_t> (y) * width + x] = discHit (in, width, height, x, y, radius, grow) ? 1 : 0;
	    }
	}

	return out;
    }

    void close (std::vector<uint8_t>& mask, int width, int height, int radius) {
	if (radius <= 0) {
	    return;
	}

	mask = morphology (morphology (mask, width, height, radius, true), width, height, radius, false);
    }

    void blur (std::vector<float>& values, int width, int height, int radius) {
	if (radius <= 0) {
	    return;
	}

	std::vector<float> temp (values.size ());

	for (int y = 0; y < height; y++) {
	    for (int x = 0; x < width; x++) {
		float sum = 0;
		int count = 0;

		for (int d = -radius; d <= radius; d++) {
		    const int nx = x + d;

		    if (nx >= 0 && nx < width) {
			sum += values[static_cast<size_t> (y) * width + nx];
			count++;
		    }
		}

		temp[static_cast<size_t> (y) * width + x] = sum / static_cast<float> (count);
	    }
	}

	for (int y = 0; y < height; y++) {
	    for (int x = 0; x < width; x++) {
		float sum = 0;
		int count = 0;

		for (int d = -radius; d <= radius; d++) {
		    const int ny = y + d;

		    if (ny >= 0 && ny < height) {
			sum += temp[static_cast<size_t> (ny) * width + x];
			count++;
		    }
		}

		values[static_cast<size_t> (y) * width + x] = sum / static_cast<float> (count);
	    }
	}
    }
}

namespace {
    float colourDistance (const Color& a, const Color& b) {
	return (a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]);
    }

    // the colour distance between neighbours sets how much the mask may change across an edge
    float edgeBeta (const Work& work) {
	double distanceSum = 0;
	size_t pairs = 0;

	for (int y = 0; y < work.height; y++) {
	    for (int x = 0; x < work.width; x++) {
		const Color& a = work.colour[static_cast<size_t> (y) * work.width + x];

		for (const auto& [dx, dy] : { std::pair { 1, 0 }, std::pair { 0, 1 } }) {
		    if (x + dx >= work.width || y + dy >= work.height) {
			continue;
		    }

		    distanceSum += colourDistance (a, work.colour[static_cast<size_t> (y + dy) * work.width + x + dx]);
		    pairs++;
		}
	    }
	}

	return pairs > 0 && distanceSum > 0
	    ? static_cast<float> (1.0 / (2.0 * distanceSum / static_cast<double> (pairs)))
	    : 0.0f;
    }

    struct EdgeWeights {
	std::vector<float> right;
	std::vector<float> down;
    };

    EdgeWeights edgeWeights (const Work& work, const float beta) {
	EdgeWeights weights { std::vector<float> (work.colour.size (), 0.0f),
			      std::vector<float> (work.colour.size (), 0.0f) };

	for (int y = 0; y < work.height; y++) {
	    for (int x = 0; x < work.width; x++) {
		const size_t at = static_cast<size_t> (y) * work.width + x;
		const Color& a = work.colour[at];

		if (x + 1 < work.width) {
		    weights.right[at] = std::exp (-beta * colourDistance (a, work.colour[at + 1]));
		}

		if (y + 1 < work.height) {
		    weights.down[at]
			= std::exp (-beta * colourDistance (a, work.colour[at + static_cast<size_t> (work.width)]));
		}
	    }
	}

	return weights;
    }

    // the border stands for the background when nothing was marked as such
    bool borderPixel (const Work& work, size_t i) {
	const int x = static_cast<int> (i % static_cast<size_t> (work.width));
	const int y = static_cast<int> (i / static_cast<size_t> (work.width));

	return x == 0 || y == 0 || x == work.width - 1 || y == work.height - 1;
    }

    // a Gauss-Seidel sweep of: the pixel is its prior plus the neighbours weighted by how alike their colours are
    void smoothProbabilities (
	const Work& work, const EdgeWeights& weights, const std::vector<float>& prior, std::vector<float>& probability,
	const int sweeps
    ) {
	constexpr float smoothness = 8.0f;

	for (int sweep = 0; sweep < sweeps; sweep++) {
	    const bool forward = sweep % 2 == 0;

	    for (int step = 0; step < work.height; step++) {
		const int y = forward ? step : work.height - 1 - step;

		for (int stepX = 0; stepX < work.width; stepX++) {
		    const int x = forward ? stepX : work.width - 1 - stepX;
		    const size_t at = static_cast<size_t> (y) * work.width + x;

		    if (work.seed[at] != 0) {
			continue;
		    }

		    float total = 1.0f;
		    float sum = prior[at];

		    if (x > 0) {
			sum += smoothness * weights.right[at - 1] * probability[at - 1];
			total += smoothness * weights.right[at - 1];
		    }

		    if (x + 1 < work.width) {
			sum += smoothness * weights.right[at] * probability[at + 1];
			total += smoothness * weights.right[at];
		    }

		    if (y > 0) {
			const size_t up = at - static_cast<size_t> (work.width);

			sum += smoothness * weights.down[up] * probability[up];
			total += smoothness * weights.down[up];
		    }

		    if (y + 1 < work.height) {
			const size_t down = at + static_cast<size_t> (work.width);

			sum += smoothness * weights.down[at] * probability[down];
			total += smoothness * weights.down[at];
		    }

		    probability[at] = sum / total;
		}
	    }
	}
    }

    // The colour models of the foreground and the background from the marks (later rounds: from what the last round
    // decided) give each pixel a prior, which the neighbours then smooth. Returns false when a model has no colours.
    bool refineRound (
	const Work& work, const EdgeWeights& weights, const int round, const int quality, const bool anyBackground,
	const float bias, std::vector<float>& prior, std::vector<float>& probability
    ) {
	const size_t count = work.colour.size ();
	std::vector<Color> foregroundSamples;
	std::vector<Color> backgroundSamples;

	for (size_t i = 0; i < count; i++) {
	    const bool foreground = round == 0 ? work.seed[i] == 1 : probability[i] > 0.5f;
	    const bool background = round == 0
		? (work.seed[i] == 2 || (!anyBackground && work.seed[i] != 1 && borderPixel (work, i)))
		: probability[i] <= 0.5f;

	    if (foreground) {
		foregroundSamples.push_back (work.colour[i]);
	    } else if (background) {
		backgroundSamples.push_back (work.colour[i]);
	    }
	}

	const Mixture foregroundModel = fit (std::move (foregroundSamples));
	const Mixture backgroundModel = fit (std::move (backgroundSamples));

	if (foregroundModel.components.empty () || backgroundModel.components.empty ()) {
	    return false;
	}

	for (size_t i = 0; i < count; i++) {
	    prior[i] = sigmoid (backgroundModel.cost (work.colour[i]) - foregroundModel.cost (work.colour[i]) + bias);

	    if (round == 0 && work.seed[i] == 0) {
		probability[i] = prior[i];
	    }
	}

	smoothProbabilities (work, weights, prior, probability, 60 + 30 * quality);

	return true;
    }

    void closeAndBlur (const Work& work, std::vector<float>& probability, const SeparationSettings& settings) {
	const size_t count = work.colour.size ();

	if (settings.fillGaps > 0) {
	    std::vector<uint8_t> hard (count);

	    for (size_t i = 0; i < count; i++) {
		hard[i] = probability[i] > 0.5f ? 1 : 0;
	    }

	    close (hard, work.width, work.height, 1 + settings.fillGaps * 8 / 100);

	    for (size_t i = 0; i < count; i++) {
		if (hard[i] != 0) {
		    probability[i] = std::max (probability[i], 0.95f);
		}
	    }
	}

	blur (probability, work.width, work.height, settings.smoothing * 4 / 100);
    }

    // back to the picture's size: bilinear, a steeper curve at the edge, and the user's own marks decide their pixels
    void enlargeMask (
	const TextureImage& image, const Work& work, const std::vector<float>& probability,
	const std::vector<uint8_t>& marks, SeparationMask& mask
    ) {
	for (int y = 0; y < image.height; y++) {
	    const float fy = std::clamp (
		(static_cast<float> (y) + 0.5f) * work.height / image.height - 0.5f, 0.0f,
		static_cast<float> (work.height - 1)
	    );
	    const int y0 = static_cast<int> (fy);
	    const int y1 = std::min (y0 + 1, work.height - 1);
	    const float ty = fy - static_cast<float> (y0);

	    for (int x = 0; x < image.width; x++) {
		const float fx = std::clamp (
		    (static_cast<float> (x) + 0.5f) * work.width / image.width - 0.5f, 0.0f,
		    static_cast<float> (work.width - 1)
		);
		const int x0 = static_cast<int> (fx);
		const int x1 = std::min (x0 + 1, work.width - 1);
		const float tx = fx - static_cast<float> (x0);
		const auto at
		    = [&] (int px, int py) { return probability[static_cast<size_t> (py) * work.width + px]; };
		const float top = at (x0, y0) * (1 - tx) + at (x1, y0) * tx;
		const float bottom = at (x0, y1) * (1 - tx) + at (x1, y1) * tx;
		const float value = top * (1 - ty) + bottom * ty;
		const float edge = std::clamp ((value - 0.35f) / 0.3f, 0.0f, 1.0f);
		const size_t index = static_cast<size_t> (y) * image.width + x;
		float alpha = edge * edge * (3.0f - 2.0f * edge);

		if (!marks.empty () && marks[index] == static_cast<uint8_t> (SeparationMark::Foreground)) {
		    alpha = 1.0f;
		} else if (!marks.empty () && marks[index] == static_cast<uint8_t> (SeparationMark::Background)) {
		    alpha = 0.0f;
		}

		mask.alpha[index] = static_cast<uint8_t> (std::lround (alpha * 255.0f));
	    }
	}
    }
}

TextureImage pictureOfMarks (const std::vector<uint8_t>& marks, int width, int height) {
    const size_t pixels = static_cast<size_t> (width) * static_cast<size_t> (height);
    TextureImage picture { width, height, std::vector<uint8_t> (pixels * 4, 0) };

    for (size_t i = 0; i < std::min (marks.size (), pixels); i++) {
	const auto mark = static_cast<SeparationMark> (marks[i]);

	if (mark != SeparationMark::None) {
	    std::fill_n (&picture.rgba[i * 4], 3, static_cast<uint8_t> (mark == SeparationMark::Foreground ? 255 : 0));
	    picture.rgba[i * 4 + 3] = 255;
	}
    }

    return picture;
}

std::vector<uint8_t> marksOfPicture (const TextureImage& picture) {
    std::vector<uint8_t> marks;

    marks.reserve (picture.rgba.size () / 4);

    for (size_t i = 0; i + 3 < picture.rgba.size (); i += 4) {
	const uint8_t* pixel = &picture.rgba[i];
	const auto mark = pixel[3] <= 127                ? SeparationMark::None
	    : *std::max_element (pixel, pixel + 3) > 127 ? SeparationMark::Foreground
							 : SeparationMark::Background;

	marks.push_back (static_cast<uint8_t> (mark));
    }

    return marks;
}

SeparationMask
separateForeground (const TextureImage& image, const std::vector<uint8_t>& marks, const SeparationSettings& settings) {
    SeparationMask mask;

    if (image.width <= 0 || image.height <= 0
	|| image.rgba.size () != static_cast<size_t> (image.width) * image.height * 4
	|| (!marks.empty () && marks.size () != static_cast<size_t> (image.width) * image.height)) {
	throw std::runtime_error ("the marks do not fit the picture");
    }

    mask.width = image.width;
    mask.height = image.height;
    mask.alpha.assign (static_cast<size_t> (image.width) * image.height, 0);

    const int quality = std::clamp (settings.quality, 1, 5);
    const Work work = shrink (image, marks, 160 + 120 * quality);
    const size_t count = work.colour.size ();
    bool anyForeground = false;
    bool anyBackground = false;

    for (const uint8_t seed : work.seed) {
	anyForeground = anyForeground || seed == 1;
	anyBackground = anyBackground || seed == 2;
    }

    if (!anyForeground) {
	return mask;
    }

    const EdgeWeights weights = edgeWeights (work, edgeBeta (work));
    const float bias = (static_cast<float> (std::clamp (settings.tolerance, 0, 100)) - 50.0f) / 50.0f * 3.0f;
    std::vector<float> probability (count, 0.5f);
    std::vector<float> prior (count, 0.5f);

    for (size_t i = 0; i < count; i++) {
	probability[i] = work.seed[i] == 1 ? 1.0f : work.seed[i] == 2 ? 0.0f : 0.5f;
    }

    for (int round = 0; round < quality; round++) {
	if (!refineRound (work, weights, round, quality, anyBackground, bias, prior, probability)) {
	    break;
	}
    }

    closeAndBlur (work, probability, settings);
    enlargeMask (image, work, probability, marks, mask);

    return mask;
}

TextureImage foregroundOf (const TextureImage& image, const SeparationMask& mask) {
    TextureImage out = image;

    if (mask.alpha.size () * 4 != image.rgba.size ()) {
	throw std::runtime_error ("the mask does not fit the picture");
    }

    for (size_t i = 0; i < mask.alpha.size (); i++) {
	out.rgba[i * 4 + 3] = static_cast<uint8_t> (std::lround (image.rgba[i * 4 + 3] * (mask.alpha[i] / 255.0)));
    }

    return out;
}

namespace {
    // push-pull: the known colours (weight of the background) are averaged into smaller and smaller levels, and the
    // holes take the colour of the coarsest level that has any, blended down
    struct Level {
	int width;
	int height;
	std::vector<float> sum;
	std::vector<float> weight;
    };

    Level baseLevel (const TextureImage& image, const SeparationMask& mask) {
	Level level { image.width, image.height, {}, {} };

	level.sum.resize (mask.alpha.size () * 3);
	level.weight.resize (mask.alpha.size ());

	for (size_t i = 0; i < mask.alpha.size (); i++) {
	    const float known = 1.0f - static_cast<float> (mask.alpha[i]) / 255.0f;

	    level.weight[i] = known;

	    for (size_t c = 0; c < 3; c++) {
		level.sum[i * 3 + c] = image.rgba[i * 4 + c] * known;
	    }
	}

	return level;
    }

    Level halved (const Level& fine) {
	Level coarse { (fine.width + 1) / 2, (fine.height + 1) / 2, {}, {} };

	coarse.sum.assign (static_cast<size_t> (coarse.width) * coarse.height * 3, 0.0f);
	coarse.weight.assign (static_cast<size_t> (coarse.width) * coarse.height, 0.0f);

	for (int y = 0; y < fine.height; y++) {
	    for (int x = 0; x < fine.width; x++) {
		const size_t from = static_cast<size_t> (y) * fine.width + x;
		const size_t to = static_cast<size_t> (y / 2) * coarse.width + x / 2;

		coarse.weight[to] += fine.weight[from];

		for (size_t c = 0; c < 3; c++) {
		    coarse.sum[to * 3 + c] += fine.sum[from * 3 + c];
		}
	    }
	}

	return coarse;
    }

    std::vector<float>
    filledLevel (const std::vector<Level>& levels, const std::vector<std::vector<float>>& filled, size_t l) {
	const Level& level = levels[l];
	std::vector<float> out (static_cast<size_t> (level.width) * level.height * 3, 0.0f);

	for (int y = 0; y < level.height; y++) {
	    for (int x = 0; x < level.width; x++) {
		const size_t at = static_cast<size_t> (y) * level.width + x;
		const float weight = level.weight[at];
		float guess[3] = { 128.0f, 128.0f, 128.0f };

		if (l + 1 < levels.size ()) {
		    const Level& up = levels[l + 1];
		    const size_t parent = static_cast<size_t> (y / 2) * up.width + x / 2;

		    for (size_t c = 0; c < 3; c++) {
			guess[c] = filled[l + 1][parent * 3 + c];
		    }
		}

		const float own = std::min (1.0f, weight / static_cast<float> (l == 0 ? 1.0 : (1 << (2 * l))));

		for (size_t c = 0; c < 3; c++) {
		    const float known = weight > 1e-6f ? level.sum[at * 3 + c] / weight : guess[c];

		    out[at * 3 + c] = known * own + guess[c] * (1.0f - own);
		}
	    }
	}

	return out;
    }

    std::vector<float> pushPull (const TextureImage& image, const SeparationMask& mask) {
	std::vector<Level> levels;

	levels.push_back (baseLevel (image, mask));

	while (levels.back ().width > 1 || levels.back ().height > 1) {
	    levels.push_back (halved (levels.back ()));
	}

	std::vector<std::vector<float>> filled (levels.size ());

	for (size_t l = levels.size (); l-- > 0;) {
	    filled[l] = filledLevel (levels, filled, l);
	}

	return std::move (filled[0]);
    }
}

TextureImage backgroundWithout (const TextureImage& image, const SeparationMask& mask, bool transparent) {
    TextureImage out = image;

    if (mask.alpha.size () * 4 != image.rgba.size ()) {
	throw std::runtime_error ("the mask does not fit the picture");
    }

    if (transparent) {
	for (size_t i = 0; i < mask.alpha.size (); i++) {
	    out.rgba[i * 4 + 3]
		= static_cast<uint8_t> (std::lround (image.rgba[i * 4 + 3] * (1.0 - mask.alpha[i] / 255.0)));
	}

	return out;
    }

    const std::vector<float> filled = pushPull (image, mask);

    for (size_t i = 0; i < mask.alpha.size (); i++) {
	const float hole = static_cast<float> (mask.alpha[i]) / 255.0f;

	for (size_t c = 0; c < 3; c++) {
	    out.rgba[i * 4 + c] = static_cast<uint8_t> (std::lround (
		std::clamp (image.rgba[i * 4 + c] * (1.0f - hole) + filled[i * 3 + c] * hole, 0.0f, 255.0f)
	    ));
	}
    }

    return out;
}
}
