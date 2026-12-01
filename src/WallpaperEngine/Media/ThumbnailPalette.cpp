#include "ThumbnailPalette.h"

#include "CoverImage.h"
#include "WallpaperEngine/Maths.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <barrier>
#include <cmath>
#include <exception>
#include <filesystem>
#include <latch>
#include <mutex>
#include <thread>
#include <vector>

using namespace WallpaperEngine::Media;

namespace {
constexpr int HUES = 360;

// winrtutil64.exe sub_14002DB80: WCAG contrast of two colors (float math in the order the exe does it)
float luminance (const glm::vec3& color) {
    float linear[3];

    for (int i = 0; i < 3; i++) {
	const float channel = color[i];

	linear[i] = channel > 0.03928f ? std::pow ((channel + 0.055f) / 1.055f, 2.4f) : channel / 12.92f;
    }

    return (linear[1] * 0.7152f + linear[0] * 0.2126f) + linear[2] * 0.0722f;
}

float contrastRatio (const glm::vec3& a, const glm::vec3& b) {
    const float la = luminance (a);
    const float lb = luminance (b);

    return (std::max (la, lb) + 0.05f) / (std::min (la, lb) + 0.05f);
}

struct HueBins {
    std::array<float, HUES> saturation {};
    std::array<float, HUES> value {};
    std::array<int64_t, HUES> score {};
    std::array<int64_t, HUES> count {};
};

struct Pick {
    int bin = 0;
    float saturation = 0.0f;
    float value = 0.0f;
};

// sub_140063CC0, packed like the exe does it (red in the lowest byte, 0 to 255 truncated)
glm::vec3 pickedColor (const Pick& pick) {
    const auto rgb = WallpaperEngine::Maths::hsvToRgb (
	{ static_cast<float> (static_cast<double> (pick.bin) / 360.0), pick.saturation, pick.value }
    );

    const auto byte = [] (float component) {
	return static_cast<float> (std::clamp (static_cast<int> (component * 255.0f), 0, 255)) / 255.0f;
    };

    return { byte (rgb.r), byte (rgb.g), byte (rgb.b) };
}

float hueDistance (int a, int b) {
    const int difference = std::abs (a - b);

    return difference <= 180 ? static_cast<float> (difference) : 360.0f - static_cast<float> (difference);
}

Pick binPick (const HueBins& bins, int bin) {
    const auto count = static_cast<float> (bins.count[bin]);

    return { bin, bins.saturation[bin] / count, bins.value[bin] / count };
}

template <typename Weight> Pick pickWeighted (const HueBins& bins, Weight weight) {
    Pick pick;
    int best = 0;

    for (int bin = 0; bin < HUES; bin++) {
	const float weighted = weight (bin);

	if (weighted > static_cast<float> (best)) {
	    best = static_cast<int> (weighted);
	    pick = binPick (bins, bin);
	}
    }

    return pick;
}

constexpr size_t STRIP_COLUMNS = 128;

struct PixelBin {
    float saturation = 0.0f;
    float top = 0.0f;
    int score = 0;
    int bin = -1;
};

PixelBin binOf (const uint8_t* pixel) {
    if (pixel[3] < 0x10) {
	return {};
    }

    const auto hsv = WallpaperEngine::Maths::rgbToHsv (
	{ static_cast<float> (pixel[0]) / 255.0f, static_cast<float> (pixel[1]) / 255.0f,
	  static_cast<float> (pixel[2]) / 255.0f }
    );
    const int bin = std::max (std::min (static_cast<int> (hsv.x * 360.0f), HUES - 1), 0);

    return { hsv.y, hsv.z, static_cast<int> (hsv.z * hsv.y * 100.0f), bin };
}
}

// winrtutil64.exe sub_140065590, the colors of a media cover: opaque enough pixels (16 of 255) go into 360 hue bins
// that add saturation, value and a score (value * saturation * 100, truncated); primary, secondary and tertiary are the
// best scoring hues weighted by their distance to the ones before; text and high contrast follow from them
// (sub_140046C20)
ThumbnailPalette
WallpaperEngine::Media::computeThumbnailPalette (const uint8_t* rgba, size_t width, size_t height, size_t workers) {
    ThumbnailPalette palette;

    if (rgba == nullptr || width == 0 || height == 0) {
	return palette;
    }

    HueBins bins;

    const auto add = [&bins] (const PixelBin& pixel) {
	if (pixel.bin < 0) {
	    return;
	}

	bins.saturation[pixel.bin] += pixel.saturation;
	bins.value[pixel.bin] += pixel.top;
	bins.score[pixel.bin] += pixel.score;
	bins.count[pixel.bin]++;
    };

    if (workers == 0) {
	workers = width * height < 1000 * 1000 ? 1 : std::clamp<size_t> (std::thread::hardware_concurrency (), 1, 8);
    }

    // the exe walks the columns in the outer loop, the sums are floats and the order shows in their last bits: a strip
    // of columns is binned by all workers at once, the barrier adds it up in column order before the next one starts
    std::vector<PixelBin> strip (std::min (STRIP_COLUMNS, width) * height);
    size_t first = 0;

    const auto addStrip = [&] {
	const size_t columns = std::min (STRIP_COLUMNS, width - first);

	for (size_t i = 0; i < columns * height; i++) {
	    add (strip[i]);
	}

	first += STRIP_COLUMNS;
    };

    // false when a thread could not be started: the others have not begun by then (they wait at `go`), nothing is
    // binned yet and the caller goes on with one worker
    const auto binWith = [&] (size_t count) {
	std::barrier sync (static_cast<std::ptrdiff_t> (count), addStrip);
	std::latch go (1);
	std::atomic<bool> cancelled = false;

	const auto work = [&] (size_t worker) {
	    while (first < width) {
		const size_t last = std::min (first + STRIP_COLUMNS, width);
		const size_t share = (last - first + count - 1) / count;
		const size_t begin = std::min (first + worker * share, last);
		const size_t stop = std::min (begin + share, last);

		for (size_t y = 0; y < height; y++) {
		    for (size_t x = begin; x < stop; x++) {
			strip[(x - first) * height + y] = binOf (rgba + (y * width + x) * 4);
		    }
		}

		sync.arrive_and_wait ();
	    }
	};

	std::vector<std::jthread> threads;

	try {
	    for (size_t worker = 1; worker < count; worker++) {
		threads.emplace_back ([&, worker] {
		    go.wait ();

		    if (!cancelled) {
			work (worker);
		    }
		});
	    }
	} catch (const std::exception&) {
	    cancelled = true;
	}

	go.count_down ();

	if (cancelled) {
	    return false;
	}

	work (0);

	return true;
    };

    if (!binWith (workers)) {
	binWith (1);
    }

    Pick primary;
    int64_t best = 0;

    for (int bin = 0; bin < HUES; bin++) {
	if (bins.score[bin] > best) {
	    best = static_cast<int> (bins.score[bin]);
	    primary = binPick (bins, bin);
	}
    }

    const Pick secondary = pickWeighted (bins, [&] (int bin) {
	return static_cast<float> (bins.score[bin])
	    * static_cast<float> (static_cast<double> (hueDistance (bin, primary.bin)) / 180.0);
    });

    const Pick tertiary = pickWeighted (bins, [&] (int bin) {
	const auto spread = static_cast<float> (
	    static_cast<double> (
		static_cast<float> (static_cast<double> (hueDistance (bin, primary.bin)) / 180.0)
		* hueDistance (bin, secondary.bin)
	    )
	    / 180.0
	);

	return static_cast<float> (bins.score[bin]) * (spread * spread);
    });

    palette.primary = pickedColor (primary);
    palette.secondary = pickedColor (secondary);
    palette.tertiary = pickedColor (tertiary);

    const glm::vec3 black (0.0f);
    const glm::vec3 white (1.0f);

    palette.text = contrastRatio (palette.primary, black) < 2.5f ? white : black;

    const float withSecondary = contrastRatio (palette.primary, palette.secondary);
    const float withTertiary = contrastRatio (palette.primary, palette.tertiary);

    if (withSecondary < 2.5f || withSecondary <= withTertiary) {
	palette.highContrast = withTertiary < 2.5f ? palette.text : palette.tertiary;
    } else {
	palette.highContrast = palette.secondary;
    }

    return palette;
}

ThumbnailPalette WallpaperEngine::Media::loadThumbnailPalette (const std::string& path) {
    // every output's web wallpaper and scene asks for the same cover when it changes: the last answer is kept, by
    // file (name, size and modification time)
    struct Known {
	std::string path;
	std::uintmax_t size = 0;
	std::filesystem::file_time_type time;
	ThumbnailPalette palette;
	bool valid = false;
    };
    static std::mutex guard;
    static Known known;

    std::error_code error;
    const auto size = std::filesystem::file_size (path, error);
    const auto time = error ? std::filesystem::file_time_type {} : std::filesystem::last_write_time (path, error);
    const bool identified = !error;

    if (identified) {
	std::lock_guard lock (guard);

	if (known.valid && known.path == path && known.size == size && known.time == time) {
	    return known.palette;
	}
    }

    const auto image = loadCoverImage (path);

    if (!image.has_value ()) {
	return {};
    }

    const ThumbnailPalette palette = computeThumbnailPalette (
	image->rgba.data (), static_cast<size_t> (image->width), static_cast<size_t> (image->height)
    );

    if (identified) {
	std::lock_guard lock (guard);

	known = { path, size, time, palette, true };
    }

    return palette;
}
