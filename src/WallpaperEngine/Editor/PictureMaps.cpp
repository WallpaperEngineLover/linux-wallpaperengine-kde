#include "PictureMaps.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

#include "ImageOps.h"
#include "OnnxModel.h"

namespace WallpaperEngine::Editor::PictureMaps {
namespace {
    constexpr int ModelSize = 512;
    constexpr int DepthSize = 518;
    constexpr int DepthBlock = 14;
    constexpr std::array Mean { 0.485f, 0.456f, 0.406f };
    constexpr std::array Deviation { 0.229f, 0.224f, 0.225f };
    constexpr auto DepthModel = "datasets/depth_anything_v2_small.onnx";
    constexpr auto ClassModel = "datasets/efficientvit_seg_b1_ade20k.onnx";
    constexpr auto PaintModel = "datasets/inpainting_lama_2025jan.onnx";

    using Plane = ImageOps::Field;
    using ImageOps::Rect;
    using Colors = std::array<Plane, 3>;

    enum class Scaling { Linear, Cubic, Area };

    float byteOf (float value) { return std::clamp (std::nearbyint (value), 0.0f, 255.0f); }

    int rounded (float value) { return static_cast<int> (std::round (value)); }

    float smoothstep (float t) {
	t = std::clamp (t, 0.0f, 1.0f);

	return t * t * (3.0f - 2.0f * t);
    }

    template <typename T>
    ImageOps::Plane<T> resized (const ImageOps::Plane<T>& from, int width, int height, Scaling scaling) {
	switch (scaling) {
	    case Scaling::Linear:
		return ImageOps::resizeLinear (from, width, height);
	    case Scaling::Cubic:
		return ImageOps::resizeCubic (from, width, height);
	    case Scaling::Area:
		return ImageOps::resizeArea (from, width, height);
	}

	return from;
    }

    Plane scaled (const Plane& from, int width, int height, Scaling scaling, bool bytes) {
	if (!bytes) {
	    return resized (from, width, height, scaling);
	}

	ImageOps::Gray source (from.width, from.height);

	std::ranges::transform (from.at, source.at.begin (), [] (float value) { return static_cast<uint8_t> (value); });

	const auto done = resized (source, width, height, scaling);
	Plane made (width, height);

	std::ranges::copy (done.at, made.at.begin ());

	return made;
    }

    // together and with a fourth channel like the original: what is left of a row at its end is rounded another way
    Colors scaled (const Colors& from, int width, int height, Scaling scaling) {
	if (scaling == Scaling::Area) {
	    return { scaled (from[0], width, height, scaling, true), scaled (from[1], width, height, scaling, true),
		     scaled (from[2], width, height, scaling, true) };
	}

	ImageOps::Plane<uint8_t> source (from[0].width, from[0].height, 4);

	for (size_t c = 0; c < from.size (); c++) {
	    for (size_t i = 0; i < from[c].at.size (); i++) {
		source.at[i * 4 + c] = static_cast<uint8_t> (from[c].at[i]);
	    }
	}

	const auto done = scaling == Scaling::Cubic ? ImageOps::resizeCubic (source, width, height)
						    : ImageOps::resizeLinear (source, width, height);
	Colors made { Plane (width, height), Plane (width, height), Plane (width, height) };

	for (size_t c = 0; c < made.size (); c++) {
	    for (size_t i = 0; i < made[c].at.size (); i++) {
		made[c].at[i] = done.at[i * 4 + c];
	    }
	}

	return made;
    }

    Plane channel (const TextureImage& picture, size_t index) {
	Plane made (picture.width, picture.height);

	for (size_t i = 0; i < made.at.size (); i++) {
	    made.at[i] = picture.rgba[i * 4 + index];
	}

	return made;
    }

    Colors colorsOf (const TextureImage& picture) {
	if (picture.width <= 0 || picture.height <= 0) {
	    throw std::runtime_error ("the picture is empty");
	}

	return { channel (picture, 0), channel (picture, 1), channel (picture, 2) };
    }

    TextureImage pictureOf (const Plane& red, const Plane& green, const Plane& blue) {
	TextureImage made { red.width, red.height, std::vector<uint8_t> (red.at.size () * 4, 255) };

	for (size_t i = 0; i < red.at.size (); i++) {
	    made.rgba[i * 4] = static_cast<uint8_t> (byteOf (red.at[i]));
	    made.rgba[i * 4 + 1] = static_cast<uint8_t> (byteOf (green.at[i]));
	    made.rgba[i * 4 + 2] = static_cast<uint8_t> (byteOf (blue.at[i]));
	}

	return made;
    }

    TextureImage pictureOf (const Plane& grey) { return pictureOf (grey, grey, grey); }

    // the original's two models take the same numbers, rounded another way
    enum class Input { Depth, Classes };

    Tensor normalized (const Colors& colors, int width, int height, int x, int y, Input input) {
	Tensor made { { 1, 3, height, width }, {} };

	for (size_t c = 0; c < 3; c++) {
	    Plane field (width, height);

	    for (int line = 0; line < colors[c].height; line++) {
		const float* source = colors[c].row (line);

		std::transform (source, source + colors[c].width, field.row (y + line) + x, [c, input] (float value) {
		    if (input == Input::Classes) {
			return std::fma (
			    value, static_cast<float> (1.0 / (static_cast<double> (Deviation[c]) * 255.0)),
			    -Mean[c] / Deviation[c]
			);
		    }

		    return (value * (1.0f / 255.0f) - Mean[c]) / Deviation[c];
		});
	    }

	    made.values.insert (made.values.end (), field.at.begin (), field.at.end ());
	}

	return made;
    }

    Plane planeOf (const Tensor& tensor, size_t index) {
	const auto width = static_cast<int> (tensor.shape.back ());
	const auto height = static_cast<int> (tensor.shape[tensor.shape.size () - 2]);
	Plane made (width, height);

	std::copy_n (
	    tensor.values.begin () + static_cast<std::ptrdiff_t> (index * made.at.size ()), made.at.size (),
	    made.at.begin ()
	);

	return made;
    }

    Plane dilated (const Plane& from, int radius) {
	Plane made (from.width, from.height, 1, std::numeric_limits<float>::lowest ());

	for (int dy = -radius; dy <= radius; dy++) {
	    const double height = static_cast<double> (dy) / radius;
	    const int reach = static_cast<int> (std::nearbyint (radius * std::sqrt (1.0 - height * height)));

	    for (int y = std::max (0, -dy); y < std::min (from.height, from.height - dy); y++) {
		const float* source = from.row (y + dy);
		float* target = made.row (y);

		for (int x = 0; x < from.width; x++) {
		    const int end = std::min (from.width - 1, x + reach);

		    for (int s = std::max (0, x - reach); s <= end; s++) {
			target[x] = std::max (target[x], source[s]);
		    }
		}
	    }
	}

	return made;
    }

    // how far the next zero is, in the steps 1, 1.4 and 2.1969 of a 5 x 5 neighbourhood
    Plane steppedDistance (const Plane& mask) {
	struct Step {
	    int x, y;
	    float length;
	};
	constexpr std::array<Step, 8> steps { { { -1, 0, 1.0f },
						{ 0, -1, 1.0f },
						{ -1, -1, 1.4f },
						{ 1, -1, 1.4f },
						{ -2, -1, 2.1969f },
						{ 2, -1, 2.1969f },
						{ -1, -2, 2.1969f },
						{ 1, -2, 2.1969f } } };
	Plane made (mask.width, mask.height);
	const float far = static_cast<float> (mask.width + mask.height) * 2.0f;

	std::transform (mask.at.begin (), mask.at.end (), made.at.begin (), [far] (float value) {
	    return value > 0.0f ? far : 0.0f;
	});

	const auto pass = [&] (int direction) {
	    for (int n = 0; n < made.height; n++) {
		const int y = direction > 0 ? n : made.height - 1 - n;

		for (int m = 0; m < made.width; m++) {
		    const int x = direction > 0 ? m : made.width - 1 - m;
		    float& value = made.row (y)[x];

		    for (const auto& step : steps) {
			const int sx = x + step.x * direction, sy = y + step.y * direction;

			if (sx >= 0 && sx < made.width && sy >= 0 && sy < made.height) {
			    value = std::min (value, made.row (sy)[sx] + step.length);
			}
		    }
		}
	    }
	};

	pass (1);
	pass (-1);

	return made;
    }

    // one line of the squared distance: the lower envelope of the parabolas over `heights`
    void envelope (const std::vector<float>& heights, std::vector<float>& result) {
	const auto count = static_cast<int> (heights.size ());
	std::vector<int> centres (heights.size ());
	std::vector<float> borders (heights.size () + 1);
	int last = 0;
	const auto crossing = [&heights] (int right, int left) {
	    const auto at = [&heights] (int i) {
		return static_cast<double> (heights[static_cast<size_t> (i)]) + static_cast<double> (i) * i;
	    };

	    return static_cast<float> ((at (right) - at (left)) / (2.0 * (right - left)));
	};

	borders[0] = std::numeric_limits<float>::lowest ();
	borders[1] = std::numeric_limits<float>::max ();

	for (int i = 1; i < count; i++) {
	    float border = crossing (i, centres[static_cast<size_t> (last)]);

	    while (last > 0 && border <= borders[static_cast<size_t> (last)]) {
		last--;
		border = crossing (i, centres[static_cast<size_t> (last)]);
	    }

	    last++;
	    centres[static_cast<size_t> (last)] = i;
	    borders[static_cast<size_t> (last)] = border;
	    borders[static_cast<size_t> (last) + 1] = std::numeric_limits<float>::max ();
	}

	for (int i = 0, part = 0; i < count; i++) {
	    while (borders[static_cast<size_t> (part) + 1] < static_cast<float> (i)) {
		part++;
	    }

	    const auto away = static_cast<float> (i - centres[static_cast<size_t> (part)]);

	    result[static_cast<size_t> (i)]
		= away * away + heights[static_cast<size_t> (centres[static_cast<size_t> (part)])];
	}
    }

    Plane exactDistance (const Plane& mask) {
	constexpr float far = 1e12f;
	Plane made (mask.width, mask.height);
	std::vector<float> column (static_cast<size_t> (mask.height)), line (static_cast<size_t> (mask.width));
	auto result = column;

	for (int x = 0; x < mask.width; x++) {
	    for (int y = 0; y < mask.height; y++) {
		column[static_cast<size_t> (y)] = mask.row (y)[x] > 0.0f ? far : 0.0f;
	    }

	    envelope (column, result);

	    for (int y = 0; y < mask.height; y++) {
		made.row (y)[x] = result[static_cast<size_t> (y)];
	    }
	}

	for (int y = 0; y < mask.height; y++) {
	    std::copy_n (made.row (y), mask.width, line.begin ());

	    auto out = line;

	    envelope (line, out);
	    std::transform (out.begin (), out.end (), made.row (y), [] (float value) { return std::sqrt (value); });
	}

	return made;
    }

    Rect boundsOf (const Plane& mask) {
	int left = mask.width, top = mask.height, right = -1, bottom = -1;

	for (int y = 0; y < mask.height; y++) {
	    for (int x = 0; x < mask.width; x++) {
		if (mask.row (y)[x] > 0.0f) {
		    left = std::min (left, x);
		    right = std::max (right, x);
		    top = std::min (top, y);
		    bottom = y;
		}
	    }
	}

	return right < 0 ? Rect {} : Rect { left, top, right - left + 1, bottom - top + 1 };
    }

    Plane classMargin (const std::filesystem::path& assets, const Colors& colors, const std::set<int>& classes) {
	const int width = colors[0].width, height = colors[0].height;
	const float scale = static_cast<float> (ModelSize) / static_cast<float> (std::max (width, height));
	const int w = std::max (1, rounded (static_cast<float> (width) * scale));
	const int h = std::max (1, rounded (static_cast<float> (height) * scale));
	const Rect part { (ModelSize - w) / 2, (ModelSize - h) / 2, w, h };
	const Tensor scores = OnnxModel (assets / ClassModel)
				  .run (
				      { { "image",
					  normalized (
					      scaled (colors, w, h, Scaling::Cubic), ModelSize, ModelSize, part.x,
					      part.y, Input::Classes
					  ) } },
				      "logits"
				  );
	Plane chosen (w, h, 1, std::numeric_limits<float>::lowest ());
	Plane others = chosen;

	for (int64_t i = 0; i < scores.shape[1]; i++) {
	    const Plane one = cut (
		scaled (planeOf (scores, static_cast<size_t> (i)), ModelSize, ModelSize, Scaling::Cubic, false), part
	    );
	    Plane& best = classes.contains (static_cast<int> (i)) ? chosen : others;

	    std::transform (best.at.begin (), best.at.end (), one.at.begin (), best.at.begin (), [] (float a, float b) {
		return std::max (a, b);
	    });
	}

	std::transform (chosen.at.begin (), chosen.at.end (), others.at.begin (), chosen.at.begin (), std::minus<> ());

	return chosen;
    }

    Plane above (const Plane& from, float limit) {
	Plane made (from.width, from.height);

	std::transform (from.at.begin (), from.at.end (), made.at.begin (), [limit] (float value) {
	    return value > limit ? 255.0f : 0.0f;
	});

	return made;
    }

    Plane padded (const Plane& from, int x, int y) {
	Plane made (ModelSize, ModelSize);

	for (int line = 0; line < ModelSize; line++) {
	    const float* source = from.row (std::clamp (line - y, 0, from.height - 1));

	    for (int i = 0; i < ModelSize; i++) {
		made.row (line)[i] = source[std::clamp (i - x, 0, from.width - 1)];
	    }
	}

	return made;
    }

    Colors painted (const OnnxModel& model, const Colors& colors, const Plane& mask) {
	const int width = colors[0].width, height = colors[0].height;
	const float scale = static_cast<float> (ModelSize) / static_cast<float> (std::max (width, height));
	const int w = std::clamp (rounded (static_cast<float> (width) * scale), 1, ModelSize);
	const int h = std::clamp (rounded (static_cast<float> (height) * scale), 1, ModelSize);
	const Rect part { (ModelSize - w) / 2, (ModelSize - h) / 2, w, h };
	const auto scaling = scale >= 1.0f ? Scaling::Linear : Scaling::Area;
	const Colors small = scaled (colors, w, h, scaling);
	Tensor image { { 1, 3, ModelSize, ModelSize }, {} };
	Tensor holes { { 1, 1, ModelSize, ModelSize }, {} };

	for (const Plane& one : small) {
	    const Plane field = padded (one, part.x, part.y);

	    std::transform (field.at.begin (), field.at.end (), std::back_inserter (image.values), [] (float value) {
		return value / 255.0f;
	    });
	}

	const Plane field = padded (scaled (mask, w, h, scaling, true), part.x, part.y);

	std::transform (field.at.begin (), field.at.end (), std::back_inserter (holes.values), [] (float value) {
	    return value > 0.0f ? 1.0f : 0.0f;
	});

	const Tensor result = model.run ({ { "image", std::move (image) }, { "mask", std::move (holes) } }, "output");
	Colors made;

	for (size_t c = 0; c < made.size (); c++) {
	    Plane one = cut (planeOf (result, c), part);

	    std::ranges::transform (one.at, one.at.begin (), [] (float value) {
		return std::clamp (std::round (value), 0.0f, 255.0f);
	    });
	    made[c] = std::move (one);
	}

	return scaled (made, width, height, Scaling::Linear);
    }

    Plane turned (const Plane& from, int first) {
	Plane made (from.width, from.height);

	for (int y = 0; y < from.height; y++) {
	    std::rotate_copy (from.row (y), from.row (y) + first, from.row (y) + from.width, made.row (y));
	}

	return made;
    }

    void closeSides (const OnnxModel& model, Colors& colors) {
	const int width = colors[0].width, height = colors[0].height, half = width / 2;
	const int begin = static_cast<int> (std::floor (width * 0.4)), end = static_cast<int> (std::ceil (width * 0.6));
	Plane band (width, height);

	for (int y = 0; y < height; y++) {
	    std::fill (band.row (y) + begin, band.row (y) + end, 255.0f);
	}

	for (auto& one : colors) {
	    one = turned (one, width - half);
	}

	const Colors fresh = painted (model, colors, band);
	const float ramp = static_cast<float> (end - begin) * 0.25f;

	for (size_t c = 0; c < colors.size (); c++) {
	    for (int y = 0; y < height; y++) {
		float* line = colors[c].row (y);

		for (int x = begin; x < end; x++) {
		    const float edge
			= std::min (static_cast<float> (x - begin) + 0.5f, static_cast<float> (end - x) - 0.5f);
		    const float part = std::round (smoothstep (edge / ramp) * 255.0f) / 255.0f;

		    line[x] = byteOf (line[x] * (1.0f - part) + fresh[c].row (y)[x] * part);
		}
	    }

	    colors[c] = turned (colors[c], half);
	}
    }

    // the mean of what stays goes under the holes, the model is not to see what was there
    void coverHoles (Colors& colors, const Plane& keep) {
	for (auto& one : colors) {
	    double sum = 0.0, count = 0.0;

	    for (size_t i = 0; i < one.at.size (); i++) {
		if (keep.at[i] > 0.0f) {
		    sum += one.at[i];
		    count++;
		}
	    }

	    const float mean = byteOf (static_cast<float> (count > 0.0 ? sum / count : 0.0));

	    for (size_t i = 0; i < one.at.size (); i++) {
		if (keep.at[i] <= 0.0f) {
		    one.at[i] = mean;
		}
	    }
	}
    }

    Plane coverage (const Plane& margin, const Plane& alpha, const Rect& part) {
	const Plane full = scaled (
	    margin, alpha.width, alpha.height,
	    margin.width > alpha.width || margin.height > alpha.height ? Scaling::Area : Scaling::Linear, false
	);
	Plane made (alpha.width, alpha.height);

	for (int y = part.y; y < part.y + part.height; y++) {
	    const float* line = full.row (y);
	    const float* up = full.row (std::max (y - 1, 0));
	    const float* down = full.row (std::min (y + 1, full.height - 1));

	    for (int x = part.x; x < part.x + part.width; x++) {
		const float slope = (std::abs (down[x] - up[x])
				     + std::abs (line[std::min (x + 1, full.width - 1)] - line[std::max (x - 1, 0)]))
		    * 0.5f;
		const float inside = slope > 0.0f ? std::clamp (line[x] / slope + 0.5f, 0.0f, 1.0f)
		    : line[x] > 0.0f              ? 1.0f
						  : 0.0f;

		made.row (y)[x] = std::min (alpha.row (y)[x], std::round (inside * 255.0f));
	    }
	}

	return made;
    }
}

bool available (const std::filesystem::path& assets) {
    return std::ranges::all_of (
	       std::array { DepthModel, ClassModel, PaintModel },
	       [&assets] (const char* model) { return std::filesystem::is_regular_file (assets / model); }
	   )
	&& OnnxModel::available ();
}

namespace {
    Plane depthPlane (const std::filesystem::path& assets, const TextureImage& picture, float outline) {
	const Colors colors = colorsOf (picture);
	const float across = static_cast<float> (DepthSize) / static_cast<float> (picture.width);
	const float down = static_cast<float> (DepthSize) / static_cast<float> (picture.height);
	const float scale = std::abs (1.0f - across) < std::abs (1.0f - down) ? across : down;
	const auto blocks = [scale] (int size) {
	    return std::max (DepthBlock, rounded (static_cast<float> (size) * scale / DepthBlock) * DepthBlock);
	};
	Colors small = scaled (colors, blocks (picture.width), blocks (picture.height), Scaling::Cubic);

	// the original hands the picture over upside down (resourcecompiler64 and wallpaperui's own depth for character
	// sheets alike: probes/sheet_pack.py --depth, 2026-12-22)
	for (auto& one : small) {
	    one = ImageOps::flipped (one);
	}

	const Tensor result
	    = OnnxModel (assets / DepthModel)
		  .run (
		      { { "pixel_values", normalized (small, small[0].width, small[0].height, 0, 0, Input::Depth) } },
		      "predicted_depth"
		  );
	Plane depth = planeOf (result, 0);

	if (const int radius = static_cast<int> (outline); radius > 0) {
	    depth = dilated (depth, radius);
	}

	depth = scaled (depth, picture.width, picture.height, Scaling::Cubic, false);
	depth = ImageOps::flipped (depth);

	return depth;
    }

    // cv::normalize (NORM_MINMAX, 0 .. most): scale and shift in double, applied in float with one rounding
    void stretch (Plane& depth, double most) {
	const auto [low, high] = std::minmax_element (depth.at.begin (), depth.at.end ());
	const double scale = *high > *low ? most / (static_cast<double> (*high) - *low) : 0.0;
	const auto a = static_cast<float> (scale), b = static_cast<float> (-*low * scale);

	for (float& value : depth.at) {
	    value = std::fma (value, a, b);
	}
    }
}

TextureImage depthMap (const std::filesystem::path& assets, const TextureImage& picture, const DepthOptions& options) {
    Plane depth = depthPlane (assets, picture, options.outline);

    if (options.contrast) {
	stretch (depth, 255.0);
    }

    if (options.invert) {
	for (float& value : depth.at) {
	    value = 255.0f - byteOf (value);
	}
    }

    return pictureOf (depth);
}

ImageOps::Field depthField (const std::filesystem::path& assets, const TextureImage& picture) {
    Plane depth = depthPlane (assets, picture, 0.0f);

    stretch (depth, 1.0);

    return depth;
}

TextureImage classMask (
    const std::filesystem::path& assets, const TextureImage& picture, const std::set<int>& classes, float feather,
    float topStrength
) {
    Plane mask = above (classMargin (assets, colorsOf (picture), classes), 0.0f);

    if (feather > 0.0f) {
	const float reach = static_cast<float> (mask.height) * feather;

	mask = steppedDistance (mask);

	for (float& value : mask.at) {
	    value = std::round (smoothstep ((value - 0.5f) / reach) * 255.0f);
	}
    }

    if (mask.width > picture.width || mask.height > picture.height) {
	mask = scaled (mask, picture.width, picture.height, Scaling::Area, true);
    }

    const Rect bounds = boundsOf (mask);

    if (bounds.height == 0) {
	return {};
    }

    for (int y = 0; bounds.height > 1 && y < bounds.height; y++) {
	const float strength
	    = topStrength + (1.0f - topStrength) * static_cast<float> (y) / static_cast<float> (bounds.height - 1);
	float* line = mask.row (bounds.y + y);

	std::transform (line, line + mask.width, line, [strength] (float value) { return byteOf (value * strength); });
    }

    return pictureOf (mask);
}

Sky sky (
    const std::filesystem::path& assets, const TextureImage& picture, const std::set<int>& classes, float erosion
) {
    const Colors colors = colorsOf (picture);
    const Plane alpha = channel (picture, 3);
    const Plane margin = classMargin (assets, colors, classes);
    const bool larger = margin.width > picture.width || margin.height > picture.height;
    Plane mask
	= scaled (above (margin, 0.0f), picture.width, picture.height, larger ? Scaling::Area : Scaling::Linear, true);

    for (size_t i = 0; i < mask.at.size (); i++) {
	mask.at[i] = std::min (byteOf (mask.at[i] * 2.0f - 255.0f), alpha.at[i]);
    }

    const Rect part = boundsOf (mask);

    if (part.width == 0) {
	return {};
    }

    Plane keep = cut (
	erosion > 0.0f ? above (exactDistance (mask), static_cast<float> (picture.height) * erosion) : mask, part
    );
    // the original hands the colours over as blue, green, red, which the model answers differently
    Colors texture { cut (colors[2], part), cut (colors[1], part), cut (colors[0], part) };
    const bool holes = std::ranges::any_of (keep.at, [] (float value) { return value <= 0.0f; });

    if (holes || part.width > 2) {
	const OnnxModel model (assets / PaintModel);

	if (holes) {
	    Plane missing (part.width, part.height);

	    std::transform (keep.at.begin (), keep.at.end (), missing.at.begin (), [] (float value) {
		return value > 0.0f ? 0.0f : 255.0f;
	    });
	    coverHoles (texture, keep);

	    const Colors fresh = painted (model, texture, missing);

	    for (size_t c = 0; c < texture.size (); c++) {
		for (size_t i = 0; i < missing.at.size (); i++) {
		    if (missing.at[i] > 0.0f) {
			texture[c].at[i] = fresh[c].at[i];
		    }
		}
	    }
	}

	if (part.width > 2) {
	    closeSides (model, texture);
	}
    }

    return { pictureOf (coverage (margin, alpha, part)),
	     pictureOf (texture[2], texture[1], texture[0]),
	     { part.x, part.y, part.width, part.height } };
}
}
