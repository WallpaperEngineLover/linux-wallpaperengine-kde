#include "TextureCompiler.h"

#include "Bc7Encoder.h"
#include "DxtEncoder.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <system_error>
#include <thread>

#include <lz4.h>

#include "ByteOut.h"
#include "WallpaperEngine/Data/Utils/LowerCase.h"
#include "WallpaperEngine/Media/ThumbnailPalette.h"

namespace WallpaperEngine::Editor {
namespace {
    constexpr uint32_t FORMAT_ARGB8888 = 0;
    constexpr uint32_t FORMAT_BC7 = 12;
    constexpr uint32_t FORMAT_DXT5 = 4;
    constexpr uint32_t FORMAT_DXT3 = 6;
    constexpr uint32_t FORMAT_DXT1 = 7;
    constexpr uint32_t FORMAT_RG88 = 8;
    constexpr uint32_t FORMAT_R8 = 9;
    constexpr uint32_t FLAG_NO_INTERPOLATION = 1;
    constexpr uint32_t FLAG_CLAMP_UVS = 2;
    constexpr uint32_t FLAG_SPRITE_SHEET = 4;
    // mipmaps of more bytes than this are packed with LZ4 when that makes them smaller (a 16384 byte level yes, 8192
    // no, checked on 30 levels of the original's output)
    constexpr size_t COMPRESS_ABOVE_BYTES = 8192;

    struct Level {
	int width;
	int height;
	std::vector<uint8_t> rgba;
    };

    bool compressed (TextureEncoding encoding) {
	return encoding == TextureEncoding::Dxt5 || encoding == TextureEncoding::Dxt3
	    || encoding == TextureEncoding::Dxt1 || encoding == TextureEncoding::Bc7;
    }

    int powerOfTwoAbove (int value) {
	int result = 1;

	while (result < value) {
	    result *= 2;
	}

	return result;
    }

    int mipLevels (const TextureImage& image) {
	const int smaller = std::min (image.width, image.height);
	int halvings = 0;

	for (int side = smaller; side >= 8; side /= 2) {
	    halvings++;
	}

	return halvings + 1;
    }

    // the source sits in the top left corner, the new columns repeat the last column's colour with alpha 0 and the new
    // rows repeat the last row (corner included), as the compiler's DXT path pads
    Level padded (const TextureImage& image, int width, int height) {
	Level level { width, height, std::vector<uint8_t> (static_cast<size_t> (width) * height * 4) };

	for (int y = 0; y < height; y++) {
	    const int sourceRow = std::min (y, image.height - 1);

	    for (int x = 0; x < width; x++) {
		const int sourceColumn = std::min (x, image.width - 1);
		const uint8_t* from = &image.rgba[(static_cast<size_t> (sourceRow) * image.width + sourceColumn) * 4];
		uint8_t* to = &level.rgba[(static_cast<size_t> (y) * width + x) * 4];

		std::memcpy (to, from, 4);

		if (x >= image.width) {
		    to[3] = 0;
		}
	    }
	}

	return level;
    }

    // 2x2 box on colour, alpha pushed through a 1.333 power curve (sub_140059AD0)
    Level nextLevel (const Level& from) {
	// the mip's alpha for the sum of the four source alphas (0 to 1020): the alpha is averaged and raised to 1.333
	static const std::vector<uint8_t> alphaOfSum = [] {
	    std::vector<uint8_t> table (4 * 255 + 1);

	    for (size_t sum = 0; sum < table.size (); sum++) {
		const float alpha = static_cast<float> (static_cast<int> (sum)) * 0.25f / 255.0f;

		table[sum] = static_cast<uint8_t> (std::clamp (std::pow (alpha, 1.333f) * 255.0f, 0.0f, 255.0f));
	    }

	    return table;
	}();
	const int width = static_cast<int> (static_cast<float> (from.width) / 2.0f);
	const int height = static_cast<int> (static_cast<float> (from.height) / 2.0f);
	Level level { width, height, std::vector<uint8_t> (static_cast<size_t> (width) * height * 4) };

	for (int y = 0; y < height; y++) {
	    for (int x = 0; x < width; x++) {
		const auto pixel = [&] (int dx, int dy, int channel) {
		    return static_cast<int> (
			from.rgba[((2 * static_cast<size_t> (y) + dy) * from.width + 2 * x + dx) * 4 + channel]
		    );
		};
		uint8_t* to = &level.rgba[(static_cast<size_t> (y) * width + x) * 4];

		for (int channel = 0; channel < 3; channel++) {
		    const float average = static_cast<float> (
					      pixel (0, 0, channel) + pixel (1, 0, channel) + pixel (0, 1, channel)
					      + pixel (1, 1, channel)
					  )
			* 0.25f;

		    to[channel] = static_cast<uint8_t> (std::clamp (average, 0.0f, 255.0f));
		}

		to[3] = alphaOfSum[pixel (0, 0, 3) + pixel (1, 0, 3) + pixel (0, 1, 3) + pixel (1, 1, 3)];
	    }
	}

	return level;
    }

    void putString (std::vector<uint8_t>& out, const char* text) {
	out.insert (out.end (), text, text + std::strlen (text) + 1);
    }

    void encodeBlock (const Level& level, TextureEncoding encoding, const int bx, const int by, uint8_t* out) {
	uint8_t pixels[16][4];

	for (int i = 0; i < 16; i++) {
	    std::memcpy (
		pixels[i], &level.rgba[((static_cast<size_t> (by) * 4 + i / 4) * level.width + bx * 4 + i % 4) * 4], 4
	    );
	}

	if (encoding == TextureEncoding::Bc7) {
	    const auto block = Bc7::compressBlock (pixels);

	    std::copy (block.begin (), block.end (), out);
	    return;
	}

	std::array<uint32_t, 16> words {};

	for (size_t i = 0; i < 16; i++) {
	    words[i] = static_cast<uint32_t> (pixels[i][3]) << 24 | static_cast<uint32_t> (pixels[i][0]) << 16
		| static_cast<uint32_t> (pixels[i][1]) << 8 | pixels[i][2];
	}

	if (encoding == TextureEncoding::Dxt5) {
	    const auto block = Dxt::compressDxt5 (words);

	    std::copy (block.begin (), block.end (), out);
	} else if (encoding == TextureEncoding::Dxt3) {
	    const auto block = Dxt::compressDxt3 (words);

	    std::copy (block.begin (), block.end (), out);
	} else {
	    const auto block = Dxt::compressDxt1 (words);

	    std::copy (block.begin (), block.end (), out);
	}
    }

    // the blocks do not depend on each other: rows of them go to as many threads as the machine has cores
    std::vector<uint8_t> encodeBlocks (const Level& level, TextureEncoding encoding) {
	const int rows = level.height / 4;
	const int columns = level.width / 4;
	const size_t blockSize = encoding == TextureEncoding::Dxt1 ? 8 : 16;
	std::vector<uint8_t> out (static_cast<size_t> (rows) * static_cast<size_t> (columns) * blockSize);
	std::atomic<int> nextRow = 0;

	const auto work = [&] {
	    for (int by = nextRow++; by < rows; by = nextRow++) {
		for (int bx = 0; bx < columns; bx++) {
		    encodeBlock (level, encoding, bx, by, &out[(static_cast<size_t> (by) * columns + bx) * blockSize]);
		}
	    }
	};
	const int workers
	    = std::clamp (static_cast<int> (std::thread::hardware_concurrency ()), 1, std::max (1, rows / 4));
	std::vector<std::thread> threads;

	try {
	    for (int i = 1; i < workers; i++) {
		threads.emplace_back (work);
	    }
	} catch (const std::system_error&) {
	    // no more threads: the ones running and this one take the rows that are left
	}

	work ();

	for (std::thread& thread : threads) {
	    thread.join ();
	}

	return out;
    }

    std::vector<uint8_t> encodeLevel (const Level& level, TextureEncoding encoding) {
	if (compressed (encoding)) {
	    return encodeBlocks (level, encoding);
	}

	if (encoding == TextureEncoding::Rgba8888) {
	    return level.rgba;
	}

	const size_t channels = encoding == TextureEncoding::R8 ? 1 : 2;
	std::vector<uint8_t> out;

	out.reserve (static_cast<size_t> (level.width) * level.height * channels);

	for (size_t i = 0; i < static_cast<size_t> (level.width) * level.height; i++) {
	    for (size_t c = 0; c < channels; c++) {
		out.push_back (level.rgba[i * 4 + c]);
	    }
	}

	return out;
    }

    uint32_t formatOf (TextureEncoding encoding) {
	switch (encoding) {
	    case TextureEncoding::Dxt5:
		return FORMAT_DXT5;
	    case TextureEncoding::Dxt3:
		return FORMAT_DXT3;
	    case TextureEncoding::Dxt1:
		return FORMAT_DXT1;
	    case TextureEncoding::Bc7:
		return FORMAT_BC7;
	    case TextureEncoding::Rg88:
		return FORMAT_RG88;
	    case TextureEncoding::R8:
		return FORMAT_R8;
	    case TextureEncoding::Rgba8888:
		break;
	}

	return FORMAT_ARGB8888;
    }
}

namespace {
    void writeVariantPatch (
	std::vector<uint8_t>& out, uint32_t group, uint32_t key, const Level& base, const Level& variant,
	TextureEncoding encoding
    ) {
	int minX = base.width, minY = base.height, maxX = -1, maxY = -1;

	for (int y = 0; y < base.height; y++) {
	    for (int x = 0; x < base.width; x++) {
		const size_t at = (static_cast<size_t> (y) * base.width + x) * 4;

		if (std::memcmp (&base.rgba[at], &variant.rgba[at], 4) != 0) {
		    minX = std::min (minX, x);
		    maxX = std::max (maxX, x);
		    minY = std::min (minY, y);
		    maxY = std::max (maxY, y);
		}
	    }
	}

	int x0 = 0, y0 = 0, w = 0, h = 0;

	if (maxX >= 0) {
	    x0 = minX / 4 * 4;
	    y0 = minY / 4 * 4;
	    w = std::min ((maxX + 3) / 4 * 4, base.width) - x0;
	    h = std::min ((maxY + 3) / 4 * 4, base.height) - y0;
	}

	std::vector<uint8_t> data;

	if (w > 0 && h > 0) {
	    Level region { w, h, {} };

	    region.rgba.reserve (static_cast<size_t> (w) * h * 4);

	    for (int y = 0; y < h; y++) {
		const size_t from = ((static_cast<size_t> (y0) + y) * variant.width + x0) * 4;

		region.rgba.insert (
		    region.rgba.end (), variant.rgba.begin () + from,
		    variant.rgba.begin () + from + static_cast<size_t> (w) * 4
		);
	    }

	    data = encodeLevel (region, encoding);
	}

	put32 (out, group);
	put32 (out, key);
	put32 (out, static_cast<uint32_t> (x0));
	put32 (out, static_cast<uint32_t> (y0));
	put32 (out, static_cast<uint32_t> (w));
	put32 (out, static_cast<uint32_t> (h));
	put32 (out, 13);
	put32 (out, static_cast<uint32_t> (data.size ()));
	out.insert (out.end (), data.begin (), data.end ());
    }
}

namespace {
    struct Sheet {
	int frameWidth = 0;
	int frameHeight = 0;
	int columns = 0;
	int count = 0;
	float duration = 0.0f;
    };

    struct Padding {
	int width;
	int height;
	int headerWidth;
	int headerHeight;
    };

    Padding paddedSize (const TextureImage& image, const TextureOptions& options, const Sheet* sheet) {
	// block compressed textures are padded to powers of two, the others keep the source size (unless mipmaps are
	// off the same size is kept for both)
	int width = image.width;
	int height = image.height;

	if (compressed (options.encoding) && options.mipmaps) {
	    width = sheet != nullptr ? (width + 15) / 16 * 16 : powerOfTwoAbove (width);
	    height = sheet != nullptr ? (height + 15) / 16 * 16 : powerOfTwoAbove (height);
	}

	if (compressed (options.encoding)) {
	    width = std::max (width, 4);
	    height = std::max (height, 4);
	}

	// without mipmaps a block format still needs whole blocks: the image is padded to a multiple of four
	if (compressed (options.encoding) && !options.mipmaps) {
	    width = (width + 3) / 4 * 4;
	    height = (height + 3) / 4 * 4;
	}

	const bool keepSize = compressed (options.encoding) && !options.mipmaps && sheet == nullptr;

	return { width, height, keepSize ? image.width : width, keepSize ? image.height : height };
    }

    std::vector<Level> mipChain (const TextureImage& image, int width, int height, int count) {
	std::vector<Level> levels;

	levels.push_back (padded (image, width, height));

	for (int i = 1; i < count; i++) {
	    levels.push_back (nextLevel (levels.back ()));
	}

	return levels;
    }

    // vectors: every level is made from the picture's own (not yet normalised) levels, then normalised
    void normalizeLevels (std::vector<Level>& levels) {
	for (Level& level : levels) {
	    for (size_t i = 0; i + 3 < level.rgba.size (); i += 4) {
		const float x = level.rgba[i] * 2.0f / 255.0f - 1.0f;
		const float y = level.rgba[i + 1] * 2.0f / 255.0f - 1.0f;
		const float z = level.rgba[i + 2] * 2.0f / 255.0f - 1.0f;
		const float length = std::sqrt (x * x + y * y + z * z);
		const float inverse = length > 0.0f ? 1.0f / length : 0.0f;

		level.rgba[i]
		    = static_cast<uint8_t> (std::clamp ((x * inverse * 0.5f + 0.5f) * 255.0f + 0.5f, 0.0f, 255.0f));
		level.rgba[i + 1]
		    = static_cast<uint8_t> (std::clamp ((y * inverse * 0.5f + 0.5f) * 255.0f + 0.5f, 0.0f, 255.0f));
	    }
	}
    }

    std::vector<std::vector<Level>>
    variantChains (const TextureImage& image, const TextureOptions& options, const Padding& size, int count) {
	std::vector<std::vector<Level>> chains;

	for (const auto& group : options.variants) {
	    for (const TextureVariant& variant : group) {
		if (variant.image.width != image.width || variant.image.height != image.height
		    || variant.image.rgba.size () != image.rgba.size ()) {
		    throw std::runtime_error ("a texture variant has to be the size of the texture");
		}

		chains.push_back (mipChain (variant.image, size.width, size.height, count));
	    }
	}

	return chains;
    }

    // the colour word is taken from the picture without its alpha (a transparent black stays black, which dims the
    // colour)
    uint32_t colourWord (const TextureImage& colorSource) {
	const std::vector<uint8_t>* pixels = &colorSource.rgba;
	std::vector<uint8_t> opaque;
	bool translucent = false;

	for (size_t i = 3; i < colorSource.rgba.size () && !translucent; i += 4) {
	    translucent = colorSource.rgba[i] != 255;
	}

	if (translucent) {
	    opaque = colorSource.rgba;

	    for (size_t i = 3; i < opaque.size (); i += 4) {
		opaque[i] = 255;
	    }

	    pixels = &opaque;
	}

	const auto palette = Media::computeThumbnailPalette (pixels->data (), colorSource.width, colorSource.height);
	const auto channel
	    = [&] (float value) { return static_cast<uint32_t> (std::clamp (value, 0.0f, 1.0f) * 255.0f + 0.5f); };

	return 0xff000000u | channel (palette.primary.b) << 16 | channel (palette.primary.g) << 8
	    | channel (palette.primary.r);
    }

    void writeHeader (
	std::vector<uint8_t>& out, const TextureImage& image, const TextureOptions& options, const Padding& size,
	const Sheet* sheet, uint32_t color, size_t conditionCount
    ) {
	uint32_t flags = sheet != nullptr ? FLAG_SPRITE_SHEET : 0;

	if (options.pointFilter) {
	    flags |= FLAG_NO_INTERPOLATION;
	}

	if (options.clampUvs) {
	    flags |= FLAG_CLAMP_UVS;
	}

	putString (out, "TEXV0005");
	putString (out, "TEXI0001");
	put32 (out, formatOf (options.encoding));
	put32 (out, flags);
	put32 (out, static_cast<uint32_t> (size.headerWidth));
	put32 (out, static_cast<uint32_t> (size.headerHeight));
	put32 (out, static_cast<uint32_t> (sheet != nullptr ? size.headerWidth : image.width));
	put32 (out, static_cast<uint32_t> (sheet != nullptr ? size.headerHeight : image.height));
	put32 (out, color);
	putString (out, "TEXB0004");
	put32 (out, 1);
	put32 (out, 0xffffffffu);
	put32 (out, static_cast<uint32_t> (conditionCount));

	uint32_t key = 0;

	for (size_t group = 0; group < options.variants.size (); group++) {
	    for (const TextureVariant& variant : options.variants[group]) {
		put32 (out, static_cast<uint32_t> (group + 1));
		put32 (out, ++key);
		put32 (out, variant.blend && options.encoding == TextureEncoding::Rgba8888 ? 1u : 0u);
		putString (out, variant.conditionJson.c_str ());
	    }
	}
    }

    void writeLevel (
	std::vector<uint8_t>& out, const Level& level, size_t levelIndex, const TextureOptions& options,
	const std::vector<std::vector<Level>>& variantLevels
    ) {
	std::vector<uint8_t> converted;

	if (options.encoding != TextureEncoding::Rgba8888) {
	    converted = encodeLevel (level, options.encoding);
	}

	const std::vector<uint8_t>& data = options.encoding == TextureEncoding::Rgba8888 ? level.rgba : converted;
	std::vector<uint8_t> packed;

	if (data.size () > COMPRESS_ABOVE_BYTES) {
	    packed.resize (static_cast<size_t> (LZ4_compressBound (static_cast<int> (data.size ()))));

	    const int size = LZ4_compress_default (
		reinterpret_cast<const char*> (data.data ()), reinterpret_cast<char*> (packed.data ()),
		static_cast<int> (data.size ()), static_cast<int> (packed.size ())
	    );

	    packed.resize (size > 0 ? static_cast<size_t> (size) : 0);
	}

	const bool useLz4 = !packed.empty () && packed.size () < data.size ();

	put32 (out, static_cast<uint32_t> (level.width));
	put32 (out, static_cast<uint32_t> (level.height));
	put32 (out, useLz4 ? 1 : 0);
	put32 (out, static_cast<uint32_t> (data.size ()));
	put32 (out, static_cast<uint32_t> (useLz4 ? packed.size () : data.size ()));
	out.insert (out.end (), useLz4 ? packed.begin () : data.begin (), useLz4 ? packed.end () : data.end ());

	if (variantLevels.empty ()) {
	    return;
	}

	put32 (out, static_cast<uint32_t> (options.variants.size ()));

	size_t flat = 0;
	uint32_t key = 0;

	for (size_t group = 0; group < options.variants.size (); group++) {
	    put32 (out, static_cast<uint32_t> (options.variants[group].size ()));

	    for (size_t option = 0; option < options.variants[group].size (); option++, flat++) {
		writeVariantPatch (
		    out, static_cast<uint32_t> (group + 1), ++key, level, variantLevels[flat][levelIndex],
		    options.encoding
		);
	    }
	}
    }

    void writeSheet (std::vector<uint8_t>& out, const Sheet& sheet) {
	putString (out, "TEXS0003");
	put32 (out, static_cast<uint32_t> (sheet.count));
	put32 (out, static_cast<uint32_t> (sheet.frameWidth));
	put32 (out, static_cast<uint32_t> (sheet.frameHeight));

	const auto put32f = [&out] (const float value) { putFloat (out, value); };

	for (int i = 0; i < sheet.count; i++) {
	    put32 (out, 0);
	    put32f (sheet.duration);
	    put32f (static_cast<float> (i % sheet.columns * sheet.frameWidth));
	    put32f (static_cast<float> (i / sheet.columns * sheet.frameHeight));
	    put32f (static_cast<float> (sheet.frameWidth));
	    put32f (0.0f);
	    put32f (0.0f);
	    put32f (static_cast<float> (sheet.frameHeight));
	}
    }

    std::vector<uint8_t> assemble (
	const TextureImage& image, const TextureOptions& options, const TextureImage& colorSource, const Sheet* sheet
    ) {
	if (image.width <= 0 || image.height <= 0
	    || image.rgba.size () != static_cast<size_t> (image.width) * static_cast<size_t> (image.height) * 4) {
	    throw std::runtime_error ("texture image has no pixels or the wrong size");
	}

	const Padding size = paddedSize (image, options, sheet);
	int count = options.mipmaps ? mipLevels (image) : 1;

	if (options.halfMipmaps) {
	    count = std::min (count, 2);
	}

	std::vector<Level> levels = mipChain (image, size.width, size.height, count);

	if (options.normalizeVectors) {
	    normalizeLevels (levels);
	}

	const auto variantLevels = variantChains (image, options, size, count);
	const uint32_t color = colourWord (colorSource);
	std::vector<uint8_t> out;

	writeHeader (out, image, options, size, sheet, color, variantLevels.size ());
	put32 (out, static_cast<uint32_t> (levels.size ()));

	for (size_t levelIndex = 0; levelIndex < levels.size (); levelIndex++) {
	    writeLevel (out, levels[levelIndex], levelIndex, options, variantLevels);
	}

	if (sheet != nullptr) {
	    writeSheet (out, *sheet);
	}

	return out;
    }
}

TextureImage bilateralFiltered (const TextureImage& image, int kernel, float strength) {
    if (kernel < 2 || strength <= 0.0f || image.width <= 0 || image.height <= 0
	|| image.rgba.size () != static_cast<size_t> (image.width) * image.height * 4) {
	return image;
    }

    const int radius = kernel / 2;
    const double sigmaSpace = kernel / 5.0;
    // the colour distance is the length of the difference of the three channels, 255 * sqrt (3) at the most, and the
    // strength divides that range
    const double sigmaColour = 255.0 * std::sqrt (3.0) / strength;
    const double spaceCoefficient = -0.5 / (sigmaSpace * sigmaSpace);
    const double colourCoefficient = -0.5 / (sigmaColour * sigmaColour);
    const int window = 2 * radius + 1;
    std::vector<double> space (static_cast<size_t> (window) * window);

    for (int dy = -radius; dy <= radius; dy++) {
	for (int dx = -radius; dx <= radius; dx++) {
	    space[(static_cast<size_t> (dy) + radius) * window + dx + radius]
		= std::exp ((dx * dx + dy * dy) * spaceCoefficient);
	}
    }

    // the colour weight of every squared distance a pixel pair can have (the same exp, once per value); the frames of
    // a sprite sheet share one strength, so the last table is kept
    thread_local double tableCoefficient = 0.0;
    thread_local std::vector<double> colourWeight;

    if (colourWeight.empty () || tableCoefficient != colourCoefficient) {
	colourWeight.resize (3 * 255 * 255 + 1);
	tableCoefficient = colourCoefficient;

	for (size_t distance = 0; distance < colourWeight.size (); distance++) {
	    colourWeight[distance] = std::exp (static_cast<double> (distance) * colourCoefficient);
	}
    }

    const auto clampTo = [] (int v, int size) { return std::clamp (v, 0, size - 1); };
    TextureImage out = image;

    for (int y = 0; y < image.height; y++) {
	for (int x = 0; x < image.width; x++) {
	    const uint8_t* centre = &image.rgba[(static_cast<size_t> (y) * image.width + x) * 4];
	    double sum[3] = { 0, 0, 0 };
	    double total = 0;

	    for (int dy = -radius; dy <= radius; dy++) {
		const int ny = clampTo (y + dy, image.height);

		for (int dx = -radius; dx <= radius; dx++) {
		    const int nx = clampTo (x + dx, image.width);
		    const uint8_t* at = &image.rgba[(static_cast<size_t> (ny) * image.width + nx) * 4];
		    const int d0 = at[0] - centre[0];
		    const int d1 = at[1] - centre[1];
		    const int d2 = at[2] - centre[2];
		    const double weight = space[(static_cast<size_t> (dy) + radius) * window + dx + radius]
			* colourWeight[static_cast<size_t> (d0) * d0 + static_cast<size_t> (d1) * d1
				       + static_cast<size_t> (d2) * d2];

		    sum[0] += weight * at[0];
		    sum[1] += weight * at[1];
		    sum[2] += weight * at[2];
		    total += weight;
		}
	    }

	    uint8_t* to = &out.rgba[(static_cast<size_t> (y) * image.width + x) * 4];

	    for (int c = 0; c < 3; c++) {
		to[c] = static_cast<uint8_t> (std::clamp (std::floor (sum[c] / total), 0.0, 255.0));
	    }
	}
    }

    return out;
}

namespace {
    bool bilateralOn (const TextureOptions& options) {
	return options.bilateralKernel >= 2 && options.bilateralStrength > 0.0f;
    }

    TextureOptions withoutBilateral (TextureOptions options) {
	options.bilateralKernel = 0;

	return options;
    }
}

std::vector<uint8_t> compileTexture (const TextureImage& image, const TextureOptions& options) {
    if (bilateralOn (options)) {
	return assemble (
	    bilateralFiltered (image, options.bilateralKernel, options.bilateralStrength), withoutBilateral (options),
	    image, nullptr
	);
    }

    return assemble (image, options, image, nullptr);
}

namespace {
    // the grid the compiler picks for the frames that do not fill a whole sheet (sub_140063150; probes/sheet_layout.py)
    int sheetColumns (int count, int frameWidth, int frameHeight) {
	constexpr int LIMIT = 0x2000;
	const int maxColumns = LIMIT / frameWidth;
	const int maxRows = LIMIT / frameHeight;
	const int start = static_cast<int> (std::floor (std::sqrt (static_cast<double> (count)) + 0.5) - 1.0);
	const int v = start > 0 ? start : 0;
	int best = 2147483647;
	int columns = maxColumns;

	for (int k = 0; k < maxColumns; k++) {
	    const int c = (v + k) % maxColumns + 1;
	    const int remainder = count % c;
	    const int rows = (remainder != 0 ? 1 : 0) + count / c;

	    if (rows > maxRows) {
		continue;
	    }

	    const int waste = remainder != 0 ? c - remainder : 0;

	    if (waste < best) {
		columns = c;

		if (waste == 0) {
		    break;
		}

		best = waste;
	    }
	}

	return columns;
    }
}

std::vector<uint8_t>
compileSpriteSheet (const std::vector<TextureImage>& frames, float frameDuration, const TextureOptions& options) {
    if (frames.empty ()) {
	throw std::runtime_error ("an image sequence needs frames");
    }

    if (bilateralOn (options)) {
	std::vector<TextureImage> filtered;

	filtered.reserve (frames.size ());
	for (const TextureImage& frame : frames) {
	    filtered.push_back (bilateralFiltered (frame, options.bilateralKernel, options.bilateralStrength));
	}

	return compileSpriteSheet (filtered, frameDuration, withoutBilateral (options));
    }

    if (frames.size () == 1) {
	return compileTexture (frames[0], options);
    }

    const int frameWidth = frames[0].width;
    const int frameHeight = frames[0].height;

    for (const auto& frame : frames) {
	if (frame.width != frameWidth || frame.height != frameHeight
	    || frame.rgba.size () != static_cast<size_t> (frameWidth) * frameHeight * 4) {
	    throw std::runtime_error ("the frames of an image sequence have to be the same size");
	}
    }

    const int count = static_cast<int> (frames.size ());

    if (frameWidth <= 0 || frameHeight <= 0 || frameWidth > 8192 || frameHeight > 8192
	|| static_cast<long long> (count) > static_cast<long long> (8192 / frameWidth) * (8192 / frameHeight)) {
	throw std::runtime_error ("the frames do not fit one 8192 x 8192 sheet");
    }

    const int columns = sheetColumns (count, frameWidth, frameHeight);
    const int rows = (count + columns - 1) / columns;
    TextureImage sheetImage { columns * frameWidth, rows * frameHeight, {} };

    sheetImage.rgba.assign (static_cast<size_t> (sheetImage.width) * sheetImage.height * 4, 0);

    for (int i = 0; i < count; i++) {
	for (int y = 0; y < frameHeight; y++) {
	    std::memcpy (
		&sheetImage.rgba
		     [((static_cast<size_t> (i / columns) * frameHeight + y) * sheetImage.width
		       + i % columns * frameWidth)
		      * 4],
		&frames[i].rgba[static_cast<size_t> (y) * frameWidth * 4], static_cast<size_t> (frameWidth) * 4
	    );
	}
    }

    Sheet sheet;

    sheet.frameWidth = frameWidth;
    sheet.frameHeight = frameHeight;
    sheet.columns = columns;
    sheet.count = count;
    sheet.duration = frameDuration;

    return assemble (sheetImage, options, frames[0], &sheet);
}

TextureEncoding textureEncodingFromName (std::string name) {
    name = Data::Utils::lowerCase (std::move (name));

    if (name.starts_with ("dxt5")) {
	return TextureEncoding::Dxt5;
    }

    if (name.starts_with ("dxt3")) {
	return TextureEncoding::Dxt3;
    }

    if (name.starts_with ("dxt1")) {
	return TextureEncoding::Dxt1;
    }

    if (name == "rg88" || name == "rg88n") {
	return TextureEncoding::Rg88;
    }

    if (name == "r8") {
	return TextureEncoding::R8;
    }

    if (name.starts_with ("bc7")) {
	return TextureEncoding::Bc7;
    }

    // the original's table falls back to ARGB8888 for every other name
    return TextureEncoding::Rgba8888;
}

TextureOptions textureOptionsFromJson (const nlohmann::json& settings) {
    TextureOptions options;

    options.encoding = textureEncodingFromName (settings.value ("format", std::string ("dxt5")));
    options.mipmaps = !settings.value ("nomip", false);
    options.halfMipmaps = settings.value ("halfmip", false);
    options.normalizeVectors = Data::Utils::lowerCase (settings.value ("format", std::string ())) == "rg88n";
    options.clampUvs = settings.value ("clampuvs", false);
    options.pointFilter = settings.value ("nointerpolation", false);
    options.bilateralKernel = settings.value ("bilateralfilterkernel", 0);
    options.bilateralStrength = settings.value ("bilateralfilterstrength", 0.0f);

    return options;
}
}
