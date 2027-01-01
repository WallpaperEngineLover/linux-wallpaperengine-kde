#include "AiSeparation.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "CharacterSheet.h"
#include "ImageOps.h"
#include "OnnxModel.h"

namespace WallpaperEngine::Editor {
using namespace ImageOps;

namespace {
    constexpr auto EncoderFile = "datasets/sam2.1_hiera_tiny.encoder.onnx";
    constexpr auto DecoderFile = "datasets/sam2.1_hiera_tiny.decoder.onnx";
    constexpr auto PainterFile = "datasets/inpainting_lama_2025jan.onnx";
    constexpr int EncoderSize = 1024;
    constexpr int LowSize = 256;
    constexpr int PainterSize = 512;
    constexpr int MaxAutomaticPrompts = 16;

    // a prompt in WE's flipped picture (SAM sees the picture upside down): pixels, label 1 foreground, 0 background,
    // 2 and 3 the box corners; `user` for points the user placed
    struct Prompt {
	float x;
	float y;
	float label;
	bool user;

	bool operator== (const Prompt&) const = default;
    };

    struct Prepared {
	Gray alphaMask;
	Gray foregroundPaint;
	Gray backgroundPaint;
	Gray foregroundLowRaw;
	Gray backgroundLowRaw;
	Gray foregroundWork;
	Gray backgroundWork;
	Gray foregroundLow;
	Gray backgroundLow;
	bool hasForeground = false;
    };

    Gray alphaMaskOf (const TextureImage& image) {
	Gray made (image.width, image.height);

	for (size_t i = 0; i < made.at.size (); i++) {
	    made.at[i] = image.rgba[i * 4 + 3] > 8 ? 255 : 0;
	}

	return made;
    }

    Gray combined (const Gray& a, const Gray& b, bool both) {
	Gray made (a.width, a.height);

	for (size_t i = 0; i < made.at.size (); i++) {
	    made.at[i] = both ? (a.at[i] & b.at[i]) : (a.at[i] | b.at[i]);
	}

	return made;
    }

    Gray inverted (const Gray& from) {
	Gray made (from.width, from.height);

	std::transform (from.at.begin (), from.at.end (), made.at.begin (), [] (uint8_t value) {
	    return static_cast<uint8_t> (~value);
	});

	return made;
    }

    Prepared prepare (const TextureImage& image, const std::vector<uint8_t>& marks, bool segment) {
	const int width = image.width, height = image.height;
	Prepared made;

	made.alphaMask = alphaMaskOf (image);
	made.foregroundPaint = Gray (width, height);
	made.backgroundPaint = Gray (width, height);

	for (size_t i = 0; i < marks.size (); i++) {
	    if (marks[i] == static_cast<uint8_t> (SeparationMark::Foreground)) {
		made.foregroundPaint.at[i] = 255;
	    } else if (marks[i] == static_cast<uint8_t> (SeparationMark::Background)) {
		made.backgroundPaint.at[i] = 255;
	    }
	}

	if (!segment) {
	    return made;
	}

	const int longest = std::max (width, height);
	int workWidth = width, workHeight = height;

	if (longest > EncoderSize) {
	    const float scale = static_cast<float> (EncoderSize) / static_cast<float> (longest);

	    workHeight = std::max (1, static_cast<int> (static_cast<float> (height) * scale));
	    workWidth = std::max (1, static_cast<int> (static_cast<float> (width) * scale));
	}

	const auto work = [&] (const Gray& mask, Gray& atWork, Gray& low) {
	    Gray sized = resizeArea (mask, workWidth, workHeight);

	    if (longest > EncoderSize) {
		for (uint8_t& value : sized.at) {
		    value = value > 0 ? 255 : 0;
		}
	    }

	    atWork = flipped (sized);
	    low = flipped (resizeArea (mask, LowSize, LowSize));
	};

	made.foregroundLowRaw = flipped (resizeArea (made.foregroundPaint, LowSize, LowSize));
	made.backgroundLowRaw = flipped (resizeArea (made.backgroundPaint, LowSize, LowSize));

	const Gray foreground = combined (made.foregroundPaint, made.alphaMask, true);

	made.hasForeground = count (foreground) > 0;
	work (foreground, made.foregroundWork, made.foregroundLow);
	work (
	    combined (made.backgroundPaint, inverted (made.alphaMask), false), made.backgroundWork, made.backgroundLow
	);

	return made;
    }

    // one prompt at the deepest pixel of each painted region (the largest region first, then the others from the
    // smallest), then at the deepest pixels left, each wiping a circle around it; at most 16
    void automaticPrompts (const Gray& mask, int width, int height, float label, std::vector<Prompt>& into) {
	if (count (mask) == 0) {
	    return;
	}

	Plane<int32_t> labels;
	const int regions = components (mask, labels);
	Field depth = distance (mask);
	std::vector<float> deepest (static_cast<size_t> (regions), -1.0f);
	std::vector<std::pair<int, int>> where (static_cast<size_t> (regions), { 0, 0 });

	for (int y = 0; y < mask.height; y++) {
	    for (int x = 0; x < mask.width; x++) {
		const int region = labels (x, y);

		if (region > 0 && depth (x, y) > deepest[static_cast<size_t> (region)]) {
		    deepest[static_cast<size_t> (region)] = depth (x, y);
		    where[static_cast<size_t> (region)] = { x, y };
		}
	    }
	}

	std::vector<int> order;

	for (int region = 1; region < regions; region++) {
	    order.push_back (region);
	}

	std::stable_sort (order.begin (), order.end (), [&deepest] (int a, int b) {
	    return deepest[static_cast<size_t> (a)] < deepest[static_cast<size_t> (b)];
	});

	if (order.size () > 1) {
	    std::rotate (order.begin (), order.end () - 1, order.end ());
	}

	const size_t start = into.size ();
	const int radius = std::max (8, std::max (mask.width, mask.height) / 16);
	const float scaleX = static_cast<float> (width) / static_cast<float> (mask.width);
	const float scaleY = static_cast<float> (height) / static_cast<float> (mask.height);

	const auto add = [&] (int x, int y) {
	    float px = (static_cast<float> (x) + 0.5f) * scaleX - 0.5f;
	    float py = (static_cast<float> (y) + 0.5f) * scaleY - 0.5f;

	    px = std::clamp (px, 0.0f, static_cast<float> (width) - 1.0f);
	    py = std::clamp (py, 0.0f, static_cast<float> (height) - 1.0f);
	    into.push_back ({ px, py, label, false });
	    fillCircle (depth, x, y, radius, 0.0f);
	};

	for (int region : order) {
	    if (into.size () - start >= MaxAutomaticPrompts) {
		break;
	    }

	    add (where[static_cast<size_t> (region)].first, where[static_cast<size_t> (region)].second);
	}

	while (into.size () - start < MaxAutomaticPrompts) {
	    int x = 0, y = 0;

	    if (largest (depth, x, y) <= 0.0f) {
		break;
	    }

	    add (x, y);
	}
    }

    // the painted marks as SAM's mask input: inside each marked region from 4 s^2 at its edge up to 20 s in its
    // middle, positive for foreground, negative for background (s = influence / 100)
    std::optional<Field> markPrior (const Prepared& prepared, int influence) {
	const float strength = static_cast<float> (std::clamp (influence, 0, 100)) / 100.0f;

	if (strength <= 0.0f) {
	    return std::nullopt;
	}

	const float low = strength * 4.0f * strength, high = strength * 20.0f;
	const Gray& foreground = prepared.foregroundLowRaw;
	const Gray& background = prepared.backgroundLowRaw;
	Gray front (LowSize, LowSize), back (LowSize, LowSize);
	bool any = false;

	for (size_t i = 0; i < front.at.size (); i++) {
	    const uint8_t f = foreground.at[i], b = background.at[i];

	    front.at[i] = f > b && f != 0 ? 255 : 0;
	    back.at[i] = b > f && b != 0 ? 255 : 0;
	}

	Field prior (LowSize, LowSize);

	for (const auto& [selection, sign] : { std::pair { &front, 1.0f }, std::pair { &back, -1.0f } }) {
	    if (count (*selection) == 0) {
		continue;
	    }

	    any = true;

	    const Field depth = cut (distance (padConstant (*selection, 1, 1, 1, 1, 0)), { 1, 1, LowSize, LowSize });
	    Plane<int32_t> labels;
	    const int regions = components (*selection, labels);
	    std::vector<float> deepest (static_cast<size_t> (regions), 0.0f);

	    for (size_t i = 0; i < labels.at.size (); i++) {
		if (labels.at[i] > 0) {
		    deepest[static_cast<size_t> (labels.at[i])]
			= std::max (deepest[static_cast<size_t> (labels.at[i])], depth.at[i]);
		}
	    }

	    for (size_t i = 0; i < labels.at.size (); i++) {
		if (labels.at[i] <= 0) {
		    continue;
		}

		const float most = deepest[static_cast<size_t> (labels.at[i])];
		float t = 0.0f;

		if (most > 1.0f) {
		    t = std::clamp ((depth.at[i] - 1.0f) / (most - 1.0f), 0.0f, 1.0f);
		}

		prior.at[i] = ((high - low) * t + low) * sign;
	    }
	}

	if (!any) {
	    return std::nullopt;
	}

	return prior;
    }

    struct Choice {
	int satisfied = 0;
	int satisfiedForeground = 0;
	int satisfiedBackground = 0;
	bool insideBox = true;
	float outside = 0.0f;
	int foregroundHits = 0;
	int backgroundHits = 0;
	float paint = 0.0f;
	float quality = 0.0f;
    };

    // WE's pick among SAM's masks: most user prompts met, then foreground, background ones, then a cut that stays in
    // the box, all prompts met, least outside the box, agreement with the paint, the model's own score
    bool better (const Choice& a, const Choice& b, bool box) {
	if (a.satisfied != b.satisfied) {
	    return a.satisfied > b.satisfied;
	}

	if (a.satisfiedForeground != b.satisfiedForeground) {
	    return a.satisfiedForeground > b.satisfiedForeground;
	}

	if (a.satisfiedBackground != b.satisfiedBackground) {
	    return a.satisfiedBackground > b.satisfiedBackground;
	}

	if (a.insideBox != b.insideBox) {
	    return a.insideBox;
	}

	if (box && !a.insideBox && !b.insideBox && a.outside != b.outside) {
	    return a.outside < b.outside;
	}

	if (a.foregroundHits != b.foregroundHits) {
	    return a.foregroundHits > b.foregroundHits;
	}

	if (a.backgroundHits != b.backgroundHits) {
	    return a.backgroundHits > b.backgroundHits;
	}

	if (box && a.outside != b.outside) {
	    return a.outside < b.outside;
	}

	if (a.paint != b.paint) {
	    return a.paint > b.paint;
	}

	return a.quality > b.quality;
    }

    int choose (
	const Tensor& masks, const Tensor& scores, const std::vector<Prompt>& prompts, const Prepared& prepared,
	int width, int height
    ) {
	const int candidates = static_cast<int> (masks.shape[masks.shape.size () - 3]);
	const int maskHeight = static_cast<int> (masks.shape[masks.shape.size () - 2]);
	const int maskWidth = static_cast<int> (masks.shape.back ());
	const auto columns = static_cast<float> (width), rows = static_cast<float> (height);
	const auto across = static_cast<float> (maskWidth), down = static_cast<float> (maskHeight);
	std::optional<std::array<float, 4>> box;

	for (const Prompt& prompt : prompts) {
	    if (prompt.label == 2.0f) {
		box = { prompt.x, prompt.y, box ? (*box)[2] : 0.0f, box ? (*box)[3] : 0.0f };
	    } else if (prompt.label == 3.0f) {
		box = { box ? (*box)[0] : 0.0f, box ? (*box)[1] : 0.0f, prompt.x, prompt.y };
	    }
	}

	const bool hasBox
	    = std::any_of (prompts.begin (), prompts.end (), [] (const Prompt& p) { return p.label == 3.0f; });
	int left = 0, right = 0, top = 0, bottom = 0;

	if (hasBox) {
	    const int marginX = std::max (1, maskWidth / 50), marginY = std::max (1, maskHeight / 50);
	    const float x0 = std::min ((*box)[2], (*box)[0]), x1 = std::max ((*box)[2], (*box)[0]);
	    const float y0 = std::min ((*box)[3], (*box)[1]), y1 = std::max ((*box)[3], (*box)[1]);

	    left = std::max (static_cast<int> (x0 / columns * across) - marginX, 0);
	    top = std::max (static_cast<int> (y0 / rows * down) - marginY, 0);
	    right = std::min (marginX + static_cast<int> (x1 / columns * across), maskWidth - 1);
	    bottom = std::min (marginY + static_cast<int> (y1 / rows * down), maskHeight - 1);
	}

	const Gray& foreground = prepared.foregroundLow;
	const Gray& background = prepared.backgroundLow;
	const int foregroundCount = count (foreground), backgroundCount = count (background);
	std::optional<Choice> best;
	int chosen = -1;

	for (int k = 0; k < candidates; k++) {
	    const float* mask = masks.values.data () + static_cast<size_t> (k) * maskWidth * maskHeight;
	    Choice choice;

	    for (const Prompt& prompt : prompts) {
		if (prompt.label != 0.0f && prompt.label != 1.0f) {
		    continue;
		}

		const int px = std::clamp (static_cast<int> (prompt.x / columns * across), 0, maskWidth - 1);
		const int py = std::clamp (static_cast<int> (prompt.y / rows * down), 0, maskHeight - 1);
		float value = mask[py * maskWidth + px];

		if (prompt.label <= 0.5f) {
		    value = -value;
		}

		if (value <= 0.0f) {
		    continue;
		}

		choice.satisfied += prompt.user ? 1 : 0;

		if (prompt.label > 0.5f) {
		    choice.foregroundHits++;
		    choice.satisfiedForeground += prompt.user ? 1 : 0;
		} else {
		    choice.backgroundHits++;
		    choice.satisfiedBackground += prompt.user ? 1 : 0;
		}
	    }

	    int positive = 0, outside = 0;
	    float front = 0.0f, back = 0.0f;

	    for (int y = 0; y < maskHeight; y++) {
		for (int x = 0; x < maskWidth; x++) {
		    const float value = mask[y * maskWidth + x];
		    const size_t at = static_cast<size_t> (y) * maskWidth + x;

		    if (value > 0.0f) {
			positive++;

			if (hasBox && (x < left || x > right || y < top || y > bottom)) {
			    outside++;
			}
		    }

		    if (foreground.at[at] != 0) {
			front += std::clamp (value, -32.0f, 32.0f);
		    }

		    if (background.at[at] != 0) {
			back -= std::clamp (value, -32.0f, 32.0f);
		    }
		}
	    }

	    const float frontShare = foregroundCount > 0 ? front / static_cast<float> (foregroundCount) : 0.0f;
	    const float backShare = backgroundCount > 0 ? back / static_cast<float> (backgroundCount) : 0.0f;

	    if (hasBox) {
		choice.outside = positive > 0 ? static_cast<float> (outside) / static_cast<float> (positive) : 1.0f;
		choice.insideBox = choice.outside <= 0.05f;
	    }

	    choice.paint = backShare + frontShare;
	    choice.quality = scores.values[static_cast<size_t> (k)];

	    if (!best || better (choice, *best, hasBox)) {
		best = choice;
		chosen = k;
	    }
	}

	return chosen;
    }

    void fillGaps (Gray& mask, const Gray& alphaMask, int amount) {
	amount = std::min (amount, 100);

	if (amount <= 0) {
	    return;
	}

	const auto scaled = static_cast<float> (std::min (mask.width, mask.height) * amount);
	const float radius = std::max (static_cast<float> (static_cast<double> (scaled) * 0.001) * 0.5f, 1.0f);
	const Rect opaque = bounds (alphaMask);

	if (opaque.width <= 0 || opaque.height <= 0) {
	    return;
	}

	const int pad = static_cast<int> (std::ceil (radius + radius)) + 2;
	const int x0 = std::max (opaque.x - pad, 0), y0 = std::max (opaque.y - pad, 0);
	const int x1 = std::min (opaque.x + opaque.width + pad, mask.width);
	const int y1 = std::min (opaque.y + opaque.height + pad, mask.height);

	if (x1 <= x0 || y1 <= y0) {
	    return;
	}

	const Rect part { x0, y0, x1 - x0, y1 - y0 };
	Gray region = cut (mask, part);
	const Field away = distance (inverted (region));
	Gray grown (region.width, region.height);

	for (size_t i = 0; i < grown.at.size (); i++) {
	    grown.at[i] = away.at[i] <= radius ? 255 : 0;
	}

	const Field inside = distance (padConstant (grown, 1, 1, 1, 1, 0));

	for (int y = 0; y < region.height; y++) {
	    for (int x = 0; x < region.width; x++) {
		if (inside (x + 1, y + 1) > radius) {
		    region (x, y) = 255;
		}
	    }
	}

	paste (mask, region, x0, y0);
    }

    // holes of the cut inside the opaque part: filled when the tolerance grows the cut (and the grown cut covers them
    // without a background mark); on a sheet also every hole of at most max (4, 1e-5 of the picture) pixels that
    // touches neither the transparent part nor the picture's border
    void fillHoles (Gray& mask, const Gray& alphaMask, const Gray& backgroundPaint, int bias, bool sheet) {
	if (bias <= 0 && !sheet) {
	    return;
	}

	Gray grown;

	if (bias > 0) {
	    grown = dilate (mask, square (bias < 3 ? 5 : 7));
	}

	Gray holes (mask.width, mask.height);

	for (size_t i = 0; i < holes.at.size (); i++) {
	    holes.at[i] = static_cast<uint8_t> (~mask.at[i] & alphaMask.at[i]);
	}

	Plane<int32_t> labels;
	const int regions = components (holes, labels);

	if (regions <= 1) {
	    return;
	}

	Gray nearClear;

	if (sheet) {
	    nearClear = dilate (inverted (alphaMask), square (3));
	}

	std::vector<uint8_t> fill (static_cast<size_t> (regions), bias > 0 ? 1 : 0);
	std::vector<uint8_t> open (static_cast<size_t> (regions), 0);
	std::vector<int64_t> sizes (static_cast<size_t> (regions), 0);

	fill[0] = 0;

	for (int y = 0; y < mask.height; y++) {
	    for (int x = 0; x < mask.width; x++) {
		const size_t i = static_cast<size_t> (y) * mask.width + x;
		const int32_t label = labels.at[i];

		if (label <= 0) {
		    continue;
		}

		sizes[static_cast<size_t> (label)]++;

		if (bias > 0 && (grown.at[i] == 0 || backgroundPaint.at[i] != 0)) {
		    fill[static_cast<size_t> (label)] = 0;
		}

		if (sheet
		    && (nearClear.at[i] != 0 || x == 0 || y == 0 || x == mask.width - 1 || y == mask.height - 1)) {
		    open[static_cast<size_t> (label)] = 1;
		}
	    }
	}

	if (sheet) {
	    const auto limit = std::max (
		4,
		static_cast<int> (
		    std::round (static_cast<float> (static_cast<int64_t> (mask.width) * mask.height) * 1e-5f)
		)
	    );

	    for (size_t label = 1; label < sizes.size (); label++) {
		if (sizes[label] > limit) {
		    open[label] = 1;
		}
	    }
	}

	for (size_t i = 0; i < labels.at.size (); i++) {
	    const int32_t label = labels.at[i];

	    if (label > 0
		&& (fill[static_cast<size_t> (label)] != 0 || (sheet && open[static_cast<size_t> (label)] == 0))) {
		mask.at[i] = 255;
	    }
	}
    }

    float squared (const uint8_t* a, const uint8_t* b) {
	float sum = 0.0f;

	for (int c = 0; c < 3; c++) {
	    const auto d = static_cast<float> (static_cast<int> (a[c]) - static_cast<int> (b[c]));

	    sum += d * d;
	}

	return sum;
    }

    // Detail: near the edge of the cut, a pixel joins (positive detail) or leaves (negative) the foreground when its
    // colour is closer to the colour just inside than to the one just outside and the two differ enough. Both are
    // sampled one pixel past the reach, in Lab of the picture taken as BGR like WE; the outline is then redrawn
    // anti-aliased
    void refineDetail (Gray& mask, const TextureImage& image, const Prepared& prepared, int detail, int sensitivity) {
	detail = std::clamp (detail, -100, 100);

	if (detail == 0) {
	    return;
	}

	const float share = static_cast<float> (std::abs (detail)) / 100.0f;
	const float reach = share * 16.0f * share;
	int radius = static_cast<int> (
	    std::round (static_cast<float> (std::min (mask.width, mask.height)) * reach * 0.0009765625f)
	);

	radius = std::max (radius, 1);

	const Rect shape = bounds (mask);

	if (shape.width <= 0 || shape.height <= 0) {
	    return;
	}

	const Rect part = grown (shape, 2 * radius + 3, mask.width, mask.height);
	const Gray before = cut (mask, part);
	const Field inside = distance (before), outside = distance (inverted (before));
	Field signedDistance (part.width, part.height);

	for (size_t i = 0; i < signedDistance.at.size (); i++) {
	    signedDistance.at[i] = inside.at[i] - outside.at[i];
	}

	const Field alongX = sobel (signedDistance, true), alongY = sobel (signedDistance, false);
	Plane<uint8_t> colours (part.width, part.height, 3);

	for (int y = 0; y < part.height; y++) {
	    for (int x = 0; x < part.width; x++) {
		const uint8_t* pixel = &image.rgba[((static_cast<size_t> (part.y) + y) * image.width + part.x + x) * 4];

		std::reverse_copy (pixel, pixel + 3, &colours (x, y));
	    }
	}

	const Plane<uint8_t> tones = lab (gaussian (colours, 3));
	const Gray alpha = cut (prepared.alphaMask, part), marked = cut (prepared.backgroundPaint, part);
	Gray region = before;
	const float strength = static_cast<float> (std::clamp (sensitivity, 0, 100)) / 100.0f;
	const float weight = strength * 0.35f + 0.65f, threshold = 64.0f - strength * 56.0f;
	const auto reachF = static_cast<float> (radius);
	const float sampleReach = reachF + 1.0f;

	const auto place
	    = [] (float value, int last) { return std::clamp (static_cast<int> (std::round (value)), 0, last); };

	for (int y = 0; y < part.height; y++) {
	    for (int x = 0; x < part.width; x++) {
		if (alpha (x, y) == 0 || marked (x, y) != 0) {
		    region (x, y) = 0;
		    continue;
		}

		const bool on = before (x, y) != 0;

		if (detail > 0 ? on : !on) {
		    continue;
		}

		const float sd = signedDistance (x, y);

		if (std::abs (sd) > reachF) {
		    continue;
		}

		const float gy = alongY (x, y), gx = alongX (x, y);
		const float length = std::sqrt (gy * gy + gx * gx);

		if (length <= 9.999999747378752e-05f) {
		    continue;
		}

		const float nx = gx / length, ny = gy / length;
		const auto fx = static_cast<float> (x), fy = static_cast<float> (y);
		const int ix = place ((sampleReach - sd) * nx + fx, part.width - 1);
		const int iy = place ((sampleReach - sd) * ny + fy, part.height - 1);
		const int ox = place (fx - (sd + sampleReach) * nx, part.width - 1);
		const int oy = place (fy - (sd + sampleReach) * ny, part.height - 1);

		if (before (ix, iy) == 0 || before (ox, oy) != 0 || alpha (ix, iy) == 0 || alpha (ox, oy) == 0) {
		    continue;
		}

		const uint8_t* in = &tones (ix, iy);
		const uint8_t* out = &tones (ox, oy);
		const uint8_t* here = &tones (x, y);
		float t = std::min ((std::sqrt (squared (in, out)) - threshold) / std::max (threshold, 1.0f), 1.0f);

		t = t > 0.0f ? t : 0.0f;

		const float edge = (3.0f - (t + t)) * (t * t);

		if (edge <= 0.0f) {
		    continue;
		}

		const float toOut = squared (here, out);
		const float closer = toOut / std::max (toOut + squared (here, in), 9.999999747378752e-05f);
		const float side = std::clamp (sd / (reachF + reachF) + 0.5f, 0.0f, 1.0f);
		const float k = edge * weight;

		region (x, y) = (1.0f - k) * side + k * closer >= 0.5f ? 255 : 0;
	    }
	}

	paste (mask, redrawContoursAA (region), part.x, part.y);

	for (size_t i = 0; i < mask.at.size (); i++) {
	    if (prepared.backgroundPaint.at[i] != 0) {
		mask.at[i] = 0;
	    }

	    mask.at[i] &= prepared.alphaMask.at[i];
	}
    }

    Tensor encoderInput (const TextureImage& image) {
	Plane<uint8_t> picture (image.width, image.height, 4);

	picture.at = image.rgba;

	const Plane<uint8_t> sized = flipped (resizeLinear (picture, EncoderSize, EncoderSize));
	constexpr std::array Mean { 0.485f, 0.456f, 0.406f };
	constexpr std::array Deviation { 0.229f, 0.224f, 0.225f };
	const auto scale = static_cast<float> (1.0 / 255.0);
	Tensor made { { 1, 3, EncoderSize, EncoderSize }, {} };

	made.values.resize (static_cast<size_t> (3) * EncoderSize * EncoderSize);

	for (int c = 0; c < 3; c++) {
	    float* plane = made.values.data () + static_cast<size_t> (c) * EncoderSize * EncoderSize;

	    for (size_t i = 0; i < static_cast<size_t> (EncoderSize) * EncoderSize; i++) {
		plane[i] = (static_cast<float> (sized.at[i * 4 + c]) * scale - Mean[static_cast<size_t> (c)])
		    / Deviation[static_cast<size_t> (c)];
	    }
	}

	return made;
    }
}

struct AiSeparation::Models {
    std::unique_ptr<OnnxModel> decoder;
    std::vector<Tensor> embedding;
    // the last decoded cut: only the fine-tuning changed, the decoder is not run again (WE's reuseSegmentation)
    std::vector<Prompt> prompts;
    std::vector<uint8_t> marks;
    int influence = -1;
    Field low;
};

AiSeparation::AiSeparation (std::filesystem::path assets, TextureImage image) :
    m_assets (std::move (assets)), m_image (std::move (image)), m_models (std::make_unique<Models> ()) {
    if (m_image.width <= 0 || m_image.height <= 0
	|| m_image.rgba.size () != static_cast<size_t> (m_image.width) * m_image.height * 4) {
	throw std::invalid_argument ("the picture is empty");
    }

    bleedTransparent (m_image);
}

AiSeparation::~AiSeparation () = default;

bool AiSeparation::available (const std::filesystem::path& assets) {
    std::error_code failure;

    return OnnxModel::available () && std::filesystem::exists (assets / EncoderFile, failure)
	&& std::filesystem::exists (assets / DecoderFile, failure)
	&& std::filesystem::exists (assets / PainterFile, failure);
}

SeparationMask AiSeparation::separate (
    const std::vector<uint8_t>& marks, const std::vector<SeparationPoint>& points,
    const std::optional<SeparationBox>& box, const AiSeparationSettings& settings
) {
    const int width = m_image.width, height = m_image.height;

    if (!marks.empty () && marks.size () != static_cast<size_t> (width) * height) {
	throw std::invalid_argument ("the marks do not cover the picture");
    }

    const Prepared prepared = prepare (m_image, marks, settings.segment);
    Gray mask;

    if (settings.segment) {
	std::vector<Prompt> prompts;
	bool user = false;
	const auto columns = static_cast<float> (width), rows = static_cast<float> (height);

	if (box) {
	    const float left = std::clamp (std::min (box->x0, box->x1), 0.0f, 1.0f);
	    const float right = std::clamp (std::max (box->x0, box->x1), 0.0f, 1.0f);
	    const float low = std::clamp (std::min (box->y0, box->y1), 0.0f, 1.0f);
	    const float high = std::clamp (std::max (box->y0, box->y1), 0.0f, 1.0f);

	    if (left < right && 1.0f - high < 1.0f - low) { //-V584
		prompts.push_back ({ columns * left, rows * (1.0f - high), 2.0f, false });
		prompts.push_back ({ columns * right, rows * (1.0f - low), 3.0f, false });
		user = true;
	    }
	}

	for (const SeparationPoint& point : points) {
	    const float x = std::clamp (point.x, 0.0f, 1.0f), y = std::clamp (point.y, 0.0f, 1.0f);

	    prompts.push_back (
		{ std::min (columns * x, columns - 1.0f), std::min (rows * (1.0f - y), rows - 1.0f),
		  point.foreground ? 1.0f : 0.0f, true }
	    );
	    user = user || point.foreground;
	}

	if (settings.automaticPrompts) {
	    if (user || prepared.hasForeground) {
		automaticPrompts (prepared.foregroundWork, width, height, 1.0f, prompts);
		automaticPrompts (prepared.backgroundWork, width, height, 0.0f, prompts);
	    }
	} else if (!user) {
	    prompts.clear ();
	}

	if (prompts.empty ()) {
	    return { width, height, std::vector<uint8_t> (static_cast<size_t> (width) * height, 0) };
	}

	// the encoder runs once for a picture, so it is not kept
	std::unique_ptr<OnnxModel> encoder;

	if (m_models->embedding.empty ()) {
	    encoder = std::make_unique<OnnxModel> (m_assets / EncoderFile);
	}

	if (!m_models->decoder) {
	    m_models->decoder = std::make_unique<OnnxModel> (m_assets / DecoderFile);
	}

	if (encoder) {
	    m_models->embedding = encoder->run (
		{ { "image", encoderInput (m_image) } },
		std::vector<std::string> { "high_res_feats_0", "high_res_feats_1", "image_embed" }
	    );
	    encoder.reset ();
	}

	const auto decode = [&] (const Field& input, float has) {
	    Tensor coords { { 1, static_cast<int64_t> (prompts.size ()), 2 }, {} };
	    Tensor labels { { 1, static_cast<int64_t> (prompts.size ()) }, {} };

	    for (const Prompt& prompt : prompts) {
		coords.values.push_back (prompt.x / columns * 1024.0f);
		coords.values.push_back (prompt.y / rows * 1024.0f);
		labels.values.push_back (prompt.label);
	    }

	    return m_models->decoder->run (
		{ { "image_embed", m_models->embedding[2] },
		  { "high_res_feats_0", m_models->embedding[0] },
		  { "high_res_feats_1", m_models->embedding[1] },
		  { "point_coords", std::move (coords) },
		  { "point_labels", std::move (labels) },
		  { "mask_input", Tensor { { 1, 1, LowSize, LowSize }, input.at } },
		  { "has_mask_input", Tensor { { 1 }, { has } } } },
		std::vector<std::string> { "masks", "iou_predictions" }
	    );
	};

	const auto lowOf = [&] (const std::vector<Tensor>& result) {
	    const int chosen = choose (result[0], result[1], prompts, prepared, width, height);
	    const int maskHeight = static_cast<int> (result[0].shape[result[0].shape.size () - 2]);
	    const int maskWidth = static_cast<int> (result[0].shape.back ());
	    Field low (maskWidth, maskHeight);
	    const size_t size = static_cast<size_t> (maskWidth) * maskHeight;

	    std::copy_n (
		result[0].values.begin () + static_cast<ptrdiff_t> (static_cast<size_t> (chosen) * size), size,
		low.at.begin ()
	    );

	    return low;
	};

	Models& models = *m_models;

	if (models.low.empty () || models.prompts != prompts || models.marks != marks
	    || models.influence != settings.maskInfluence) {
	    const Field empty (LowSize, LowSize);
	    Field low = lowOf (decode (empty, 0.0f));

	    if (const auto prior = markPrior (prepared, settings.maskInfluence)) {
		for (size_t i = 0; i < low.at.size (); i++) {
		    if (prior->at[i] != 0.0f) {
			low.at[i] = prior->at[i];
		    }
		}

		low = lowOf (decode (low, 1.0f));
	    }

	    models.low = std::move (low);
	    models.prompts = prompts;
	    models.marks = marks;
	    models.influence = settings.maskInfluence;
	}

	const Field logits = flipped (resizeLinear (models.low, width, height));

	mask = Gray (width, height);

	for (size_t i = 0; i < mask.at.size (); i++) {
	    mask.at[i] = logits.at[i] > 0.0f ? 255 : 0;
	}

	if (settings.smoothing > 0) {
	    mask = median (mask, std::min (2 * settings.smoothing + 1, 9));
	}

	if (settings.maskBias != 0) {
	    const Gray kernel = ellipse (2 * std::abs (settings.maskBias) + 1);

	    mask = settings.maskBias > 0 ? dilate (mask, kernel) : erode (mask, kernel);
	}

	fillGaps (mask, prepared.alphaMask, settings.fillGaps);

	for (size_t i = 0; i < mask.at.size (); i++) {
	    if (prepared.backgroundPaint.at[i] != 0) {
		mask.at[i] = 0;
	    }
	}
    } else {
	mask = prepared.foregroundPaint;
    }

    for (size_t i = 0; i < mask.at.size (); i++) {
	mask.at[i] &= prepared.alphaMask.at[i];
    }

    fillHoles (
	mask, prepared.alphaMask, prepared.backgroundPaint, settings.segment ? settings.maskBias : 0, settings.sheet
    );

    if (settings.segment) {
	refineDetail (mask, m_image, prepared, settings.detail * 10, settings.detailSensitivity);
    }

    return { width, height, std::move (mask.at) };
}

TextureImage AiSeparation::background (const SeparationMask& mask) const {
    const int width = m_image.width, height = m_image.height;

    if (mask.width != width || mask.height != height || mask.alpha.size () != static_cast<size_t> (width) * height) {
	throw std::invalid_argument ("the mask does not fit the picture");
    }

    Gray removed (width, height);
    TextureImage made = m_image;

    removed.at = mask.alpha;
    static_cast<void> (paintOver (made, removed, nullptr)); //-V530

    return made;
}

// LaMa over `removed` (its pixels that are opaque in the picture), mixed into `into` by a share: the cut grown by 5
// and blurred, or for a sheet the rebuilt share itself, which then also decides the part of the picture sent
bool AiSeparation::paintOver (TextureImage& into, const Gray& removedMask, const Gray* share) const {
    const int width = m_image.width, height = m_image.height;
    const Gray alphaMask = alphaMaskOf (m_image);
    Gray removed (width, height);

    for (size_t i = 0; i < removed.at.size (); i++) {
	removed.at[i] = removedMask.at[i] > 0 ? alphaMask.at[i] : 0;
    }

    if (count (removed) == 0 || (share != nullptr && count (*share) == 0)) {
	return false;
    }

    const Rect shape = bounds (share != nullptr ? *share : removed);
    const int pad = std::max (64, std::max (shape.width, shape.height) / 4);
    Rect part = grown (shape, pad, width, height);

    if (4LL * part.width * part.height >= 3LL * width * height) {
	part = { 0, 0, width, height };
    }

    const Gray hole = cut (removed, part);
    // LaMa takes the colours as blue, green, red
    Plane<uint8_t> colours (part.width, part.height, 3);

    for (int y = 0; y < part.height; y++) {
	for (int x = 0; x < part.width; x++) {
	    const uint8_t* pixel = &m_image.rgba[((static_cast<size_t> (part.y) + y) * width + part.x + x) * 4];

	    colours (x, y, 0) = pixel[2];
	    colours (x, y, 1) = pixel[1];
	    colours (x, y, 2) = pixel[0];
	}
    }

    const float scale = std::min (
	static_cast<float> (PainterSize) / static_cast<float> (part.height),
	static_cast<float> (PainterSize) / static_cast<float> (part.width)
    );
    const int w = std::clamp (static_cast<int> (std::round (static_cast<float> (part.width) * scale)), 1, PainterSize);
    const int h = std::clamp (static_cast<int> (std::round (static_cast<float> (part.height) * scale)), 1, PainterSize);
    const int left = (PainterSize - w) / 2, top = (PainterSize - h) / 2;
    const Plane<uint8_t> picture = flipped (
	padReplicate (resizeLinear (colours, w, h), top, PainterSize - top - h, left, PainterSize - left - w)
    );
    const Gray holes = flipped (dilate (
	padConstant (resizeNearest (hole, w, h), top, PainterSize - top - h, left, PainterSize - left - w, 0),
	ellipse (17)
    ));
    constexpr size_t Area = static_cast<size_t> (PainterSize) * PainterSize;
    Tensor image { { 1, 3, PainterSize, PainterSize }, std::vector<float> (3 * Area) };
    Tensor where { { 1, 1, PainterSize, PainterSize }, std::vector<float> (Area) };

    for (size_t i = 0; i < Area; i++) {
	for (size_t c = 0; c < 3; c++) {
	    image.values[c * Area + i] = static_cast<float> (static_cast<double> (picture.at[i * 3 + c]) / 255.0);
	}

	where.values[i] = holes.at[i] != 0 ? 1.0f : 0.0f;
    }

    const OnnxModel painter (m_assets / PainterFile);
    const Tensor result = painter.run ({ { "image", std::move (image) }, { "mask", std::move (where) } }, "output");
    Plane<uint8_t> painted (PainterSize, PainterSize, 3);

    for (size_t i = 0; i < Area; i++) {
	for (size_t c = 0; c < 3; c++) {
	    painted.at[i * 3 + c] = static_cast<uint8_t> (
		std::clamp (static_cast<int> (std::round (result.values[c * Area + i])), 0, 255)
	    );
	}
    }

    const Plane<uint8_t> filled = resizeLinear (cut (flipped (painted), { left, top, w, h }), part.width, part.height);
    Plane<uint8_t> blend (part.width, part.height, 1);

    if (share != nullptr) {
	blend = cut (*share, part);
    } else {
	blend.at = dilate (hole, ellipse (11)).at;
	blend = gaussian (blend, 11);
    }

    for (int y = 0; y < part.height; y++) {
	for (int x = 0; x < part.width; x++) {
	    const int share = blend (x, y);
	    uint8_t* pixel = &into.rgba[((static_cast<size_t> (part.y) + y) * width + part.x + x) * 4];

	    for (int c = 0; c < 3; c++) {
		const int original = colours (x, y, c), fresh = filled (x, y, c);

		pixel[2 - c] = static_cast<uint8_t> (((255 - share) * original + share * fresh + 127) / 255);
	    }
	}
    }

    return true;
}

namespace {
    float unit (float value) { return !(1.0f > value) ? 1.0f : (value > 0.0f ? value : 0.0f); }

    // WE's underlap: `other` (the layer behind) is grown under `region` (the layer in front) where they meet. The
    // share of a region pixel comes from its distance to `other` and its depth inside both layers together: a reach
    // from the shorter side (3 % past 1.25 pixels, scaled by (amount / 50)^2), the region's own deepest point when it
    // is enclosed and the amount below 50, the whole region at 50 and above, or by the amount when the region also
    // borders the transparent part. The painted mask raises it. `otherAlpha` is the alpha of the layer behind (its
    // pixels times the picture's alpha, raised by alpha * share), `reach` the share (0 to 255), softened up to three
    // pixels into `other`
    void underlap (
	const Gray& region, const Gray& other, const Gray& alpha, const Gray* painted, int amount, bool limb,
	Gray& otherAlpha, Gray& reach
    ) {
	const int width = region.width, height = region.height;
	int level = std::min (amount, 100);
	int steps = 1, pad = 0;

	if (level <= 0) {
	    level = 0;
	    pad = 2;
	} else {
	    steps = std::min (level + 1, 3);
	    pad = steps == 3 ? 4 : level + 2;
	}

	const float strength = std::min (static_cast<float> (level) / 50.0f, 1.0f);
	const float scale = strength * strength;
	float base = static_cast<float> (std::min (width, height)) * 0.03f - 1.25f;

	if (!(base > 0.0f)) {
	    base = 0.0f;
	}

	const float reachEdge = std::floor (base * scale + 1.25f) + 0.5f;

	otherAlpha = Gray (width, height);

	for (size_t i = 0; i < otherAlpha.at.size (); i++) {
	    otherAlpha.at[i] = static_cast<uint8_t> (static_cast<int> (
		static_cast<float> (other.at[i]) / 255.0f * static_cast<float> (alpha.at[i]) / 255.0f * 255.0f
	    ));
	}

	reach = Gray (width, height);

	Gray both (width, height);

	for (size_t i = 0; i < both.at.size (); i++) {
	    both.at[i] = region.at[i] | other.at[i];
	}

	const Rect box = bounds (both);

	if (box.width <= 0 || box.height <= 0) {
	    return;
	}

	const auto stepsF = static_cast<float> (steps);
	const float least = 1.5f > stepsF ? 1.5f : stepsF;
	const int margin = static_cast<int> (std::ceil (least > reachEdge ? least : reachEdge)) + 2;
	const Rect part = grown (box, margin, width, height);

	if (part.width <= 0 || part.height <= 0) {
	    return;
	}

	const Gray inFront = cut (region, part), behind = cut (other, part), opacity = cut (alpha, part);
	const Field toBehind = distance (inverted (behind));
	const Field depth
	    = cut (distance (padConstant (cut (both, part), 1, 1, 1, 1, 0)), { 1, 1, part.width, part.height });
	const Gray shrunk = erode (inFront, square (3));
	bool open = false;

	for (size_t i = 0; i < inFront.at.size () && !open; i++) {
	    const auto rim = static_cast<uint8_t> (std::max (0, inFront.at[i] - shrunk.at[i]));

	    open = rim != 0 && 1.5f >= depth.at[i] && toBehind.at[i] > depth.at[i];
	}

	const int behindCount = count (behind);
	double deepest = 0.0;

	if (behindCount > 0 && !open && level > 0 && level < 50) {
	    for (size_t i = 0; i < inFront.at.size (); i++) {
		if (inFront.at[i] != 0) {
		    deepest = std::max (deepest, static_cast<double> (toBehind.at[i]));
		}
	    }
	}

	const float edge = reachEdge + 0.5f;

	for (int y = 0; y < part.height; y++) {
	    for (int x = 0; x < part.width; x++) {
		const size_t i = static_cast<size_t> (y) * part.width + x;

		if (inFront.at[i] == 0) {
		    continue;
		}

		const float inside = depth.at[i], away = toBehind.at[i];
		const float near = unit (inside + 0.5f - away);
		const float close = unit (edge - away);
		float share = 0.0f;

		if (behindCount > 0 && level > 0) {
		    if (level == 100) {
			share = 1.0f;
		    } else if (open) {
			const float rest = 1.0f - static_cast<float> (level) * 0.01f;

			share = unit ((1.0f - rest) * inside - rest * away + 0.5f);
		    } else if (level >= 50) {
			share = 1.0f;
		    } else {
			float extra = static_cast<float> (deepest) - reachEdge;

			if (!(extra > 0.0f)) {
			    extra = 0.0f;
			}

			share = unit (std::floor (extra * scale + reachEdge) + 0.5f + 0.5f - away);
		    }
		}

		if (limb && share > close) {
		    share = close;
		}

		const float least = close * near;

		share = share > least ? share : least;

		if (painted != nullptr) {
		    const float wanted
			= static_cast<float> (painted->at[(static_cast<size_t> (part.y) + y) * width + part.x + x])
			/ 255.0f;

		    share = wanted > share ? wanted : share;
		}

		const size_t at = (static_cast<size_t> (part.y) + y) * width + part.x + x;

		reach.at[at] = static_cast<uint8_t> (static_cast<int> (std::round (share * 255.0f)));

		const auto raised
		    = static_cast<uint8_t> (static_cast<int> (std::round (static_cast<float> (opacity.at[i]) * share)));

		otherAlpha.at[at] = std::max (otherAlpha.at[at], raised);
	    }
	}

	const Gray reached = cut (reach, part);

	if (count (reached) == 0) {
	    return;
	}

	const Rect soft = grown (bounds (reached), pad, part.width, part.height);

	if (soft.width <= 0 || soft.height <= 0) {
	    return;
	}

	const Gray behindSoft = cut (behind, soft), reachedSoft = cut (reached, soft);
	const Field depthSoft = cut (depth, soft);
	Gray unreached (soft.width, soft.height);

	for (size_t i = 0; i < unreached.at.size (); i++) {
	    unreached.at[i] = reachedSoft.at[i] > 0 ? 0 : 255;
	}

	const Field toReach = distance (unreached);

	for (int y = 0; y < soft.height; y++) {
	    for (int x = 0; x < soft.width; x++) {
		const size_t i = static_cast<size_t> (y) * soft.width + x;
		const float d = toReach.at[i];

		if (behindSoft.at[i] == 0 || d > stepsF) {
		    continue;
		}

		float t = std::min ((stepsF + 1.0f - d) / stepsF, 1.0f);

		if (!(t > 0.0f)) {
		    t = 0.0f;
		}

		const float fade = unit (depthSoft.at[i] + 0.5f - d);
		const auto value
		    = static_cast<uint8_t> (static_cast<int> (std::round ((3.0f - (t + t)) * (t * t) * fade * 255.0f)));
		uint8_t& target = reach.at[(static_cast<size_t> (part.y) + soft.y + y) * width + part.x + soft.x + x];

		target = std::max (target, value);
	    }
	}
    }
}

SheetLayers AiSeparation::sheetLayers (
    const SeparationMask& mask, const std::vector<uint8_t>& underlapMask, const SheetSettings& settings
) const {
    const int width = m_image.width, height = m_image.height;
    const size_t size = static_cast<size_t> (width) * height;

    if (mask.width != width || mask.height != height || mask.alpha.size () != size) {
	throw std::invalid_argument ("the mask does not fit the picture");
    }

    if (!underlapMask.empty () && underlapMask.size () != size) {
	throw std::invalid_argument ("the underlap mask does not fit the picture");
    }

    Gray alpha (width, height), front (width, height), back (width, height);

    for (size_t i = 0; i < size; i++) {
	const uint8_t a = m_image.rgba[i * 4 + 3];
	const uint8_t opaque = a > 0 ? 255 : 0;

	alpha.at[i] = a;
	front.at[i] = (mask.alpha[i] > 127 ? 255 : 0) & opaque;
	back.at[i] = static_cast<uint8_t> (~front.at[i]) & opaque;
    }

    Gray painted;

    if (!underlapMask.empty ()) {
	painted = Gray (width, height);
	painted.at = underlapMask;
    }

    const Gray* paint = painted.empty () ? nullptr : &painted;
    Gray frontAlpha, backAlpha, reach;
    const bool limb = settings.backgroundLimb;

    if (limb) {
	underlap (back, front, alpha, paint, settings.underlapAmount, true, frontAlpha, reach);
	backAlpha = Gray (width, height);

	for (size_t i = 0; i < size; i++) {
	    backAlpha.at[i] = static_cast<uint8_t> (static_cast<int> (
		static_cast<float> (back.at[i]) / 255.0f * static_cast<float> (alpha.at[i]) / 255.0f * 255.0f
	    ));
	}
    } else {
	underlap (front, back, alpha, paint, settings.underlapAmount, false, backAlpha, reach);
    }

    SheetLayers layers { m_image, m_image, std::vector<uint8_t> (size, 0) };

    for (size_t i = 0; i < size; i++) {
	layers.foreground.rgba[i * 4 + 3] = limb ? frontAlpha.at[i] : std::min (m_image.rgba[i * 4 + 3], mask.alpha[i]);
	layers.background.rgba[i * 4 + 3] = backAlpha.at[i];
    }

    if (settings.inpaint && paintOver (limb ? layers.foreground : layers.background, limb ? back : front, &reach)) {
	layers.fill = std::move (reach.at);
    }

    return layers;
}
}
