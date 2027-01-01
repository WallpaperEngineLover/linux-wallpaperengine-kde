#include "FreeImagePng.h"

#include <array>
#include <cstdlib>
#include <limits>
#include <stdexcept>

// the vendored zlib 1.2.11 under its prefixed names (the system zlib keeps the plain ones)
#define Z_PREFIX
#include <zlib1211/zlib.h>

namespace WallpaperEngine::Editor {
namespace {
    void put32 (std::vector<uint8_t>& out, uint32_t value) {
	out.insert (
	    out.end (),
	    { static_cast<uint8_t> (value >> 24), static_cast<uint8_t> (value >> 16), static_cast<uint8_t> (value >> 8),
	      static_cast<uint8_t> (value) }
	);
    }

    void chunk (std::vector<uint8_t>& out, const char* type, const uint8_t* data, size_t size) {
	put32 (out, static_cast<uint32_t> (size));

	const size_t start = out.size ();

	out.insert (out.end (), type, type + 4);
	out.insert (out.end (), data, data + size);
	put32 (out, static_cast<uint32_t> (z_crc32 (0, out.data () + start, static_cast<uInt> (size + 4))));
    }

    size_t weight (uint8_t value) { return value < 128 ? value : 256u - value; }

    int paethOf (int a, int b, int c) {
	const int pa = std::abs (b - c), pb = std::abs (a - c), pc = std::abs (a + b - 2 * c);

	return pa <= pb && pa <= pc ? a : (pb <= pc ? b : c);
    }

    using Filters = std::array<bool, 5>;

    // FreeImage allows None, Sub and Paeth, all five for a grey picture; libpng leaves out what looks to the left in a
    // picture of one column and what looks up in one of a single row
    Filters filtersFor (const TextureImage& image, bool grey) {
	const bool left = image.width > 1, up = image.height > 1;

	return { true, left, grey && up, grey && left && up, left && up };
    }

    // libpng's choice: the smallest sum of the bytes read as signed, a later filter only when strictly smaller
    void filterRow (
	const uint8_t* row, const uint8_t* previous, size_t length, size_t bpp, const Filters& allowed,
	std::vector<uint8_t>& out, std::vector<uint8_t>& tried, std::vector<uint8_t>& chosen
    ) {
	size_t best = std::numeric_limits<size_t>::max ();
	uint8_t used = 0;

	for (uint8_t kind = 0; kind < 5; kind++) {
	    if (!allowed[kind]) {
		continue;
	    }

	    size_t sum = 0;

	    for (size_t i = 0; i < length; i++) {
		const int a = i >= bpp ? row[i - bpp] : 0;
		const int b = previous[i];
		const int c = i >= bpp ? previous[i - bpp] : 0;
		const std::array<int, 5> predicted { 0, a, b, (a + b) / 2, paethOf (a, b, c) };

		tried[i] = static_cast<uint8_t> (row[i] - predicted[kind]);
		sum += weight (tried[i]);
	    }

	    if (sum < best) {
		best = sum;
		used = kind;
		chosen.swap (tried);
	    }
	}

	out.push_back (used);
	out.insert (out.end (), chosen.begin (), chosen.end ());
    }

    // libpng 1.6 (png_deflate_claim): a small image deflates with the smallest window that still holds it, 8 bits
    // asked as 9
    int windowBits (size_t size) {
	int bits = 15;

	if (size <= 16384) {
	    size_t half = size_t { 1 } << (bits - 1);

	    while (size + 262 <= half) {
		half >>= 1;
		bits--;
	    }
	}

	return bits == 8 ? 9 : bits;
    }

    // libpng's optimize_cmf: the zlib header of a small image names the smallest window it needs
    void optimizeHeader (std::vector<uint8_t>& data, size_t size) {
	if (size > 16384 || data.size () < 2) {
	    return;
	}

	unsigned cmf = data[0];

	if ((cmf & 0x0f) != 8 || (cmf & 0xf0) > 0x70) {
	    return;
	}

	unsigned info = cmf >> 4;
	size_t half = size_t { 1 } << (info + 7);

	if (size > half) {
	    return;
	}

	do {
	    half >>= 1;
	    info--;
	} while (info > 0 && size <= half);

	cmf = (cmf & 0x0f) | (info << 4);
	data[0] = static_cast<uint8_t> (cmf);

	unsigned check = data[1] & 0xe0;

	check += 0x1f - ((cmf << 8) + check) % 0x1f;
	data[1] = static_cast<uint8_t> (check);
    }

    std::vector<uint8_t> deflated (const std::vector<uint8_t>& raw, const PngSave& save) {
	z_stream stream {};

	const int level = save.fast ? 1 : 6;
	const int strategy = save.grey ? Z_DEFAULT_STRATEGY : Z_FILTERED;

	if (deflateInit2 (&stream, level, Z_DEFLATED, windowBits (raw.size ()), 8, strategy) != Z_OK) {
	    throw std::runtime_error ("png: zlib refused its settings");
	}

	std::vector<uint8_t> out (deflateBound (&stream, static_cast<uLong> (raw.size ())) + 64);

	stream.next_in = const_cast<Bytef*> (raw.data ());
	stream.avail_in = static_cast<uInt> (raw.size ());
	stream.next_out = out.data ();
	stream.avail_out = static_cast<uInt> (out.size ());

	const int result = deflate (&stream, Z_FINISH);

	out.resize (stream.total_out);
	deflateEnd (&stream);

	if (result != Z_STREAM_END) {
	    throw std::runtime_error ("png: deflate did not finish");
	}

	optimizeHeader (out, raw.size ());

	return out;
    }
}

std::vector<uint8_t> freeImagePng (const TextureImage& image, PngSave save) {
    if (image.width <= 0 || image.height <= 0
	|| image.rgba.size () != static_cast<size_t> (image.width) * static_cast<size_t> (image.height) * 4) {
	throw std::runtime_error ("png: the picture has no pixels or the wrong size");
    }

    bool alpha = false;

    for (size_t i = 3; i < image.rgba.size () && !alpha; i += 4) {
	alpha = image.rgba[i] != 255;
    }

    const size_t bpp = save.grey ? 1 : alpha ? 4 : 3;
    const size_t length = static_cast<size_t> (image.width) * bpp;
    const Filters filters = filtersFor (image, save.grey);
    std::vector<uint8_t> row (length), previous (length, 0), tried (length), chosen (length), raw;

    raw.reserve ((length + 1) * static_cast<size_t> (image.height));

    for (int y = 0; y < image.height; y++) {
	const uint8_t* source = &image.rgba[static_cast<size_t> (y) * image.width * 4];

	for (int x = 0; x < image.width; x++) {
	    for (size_t c = 0; c < bpp; c++) {
		row[static_cast<size_t> (x) * bpp + c] = source[static_cast<size_t> (x) * 4 + c];
	    }
	}

	filterRow (row.data (), previous.data (), length, bpp, filters, raw, tried, chosen);
	previous.swap (row);
    }

    const std::vector<uint8_t> packed = deflated (raw, save);
    std::vector<uint8_t> out = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n' };
    std::vector<uint8_t> header;

    put32 (header, static_cast<uint32_t> (image.width));
    put32 (header, static_cast<uint32_t> (image.height));
    header.insert (header.end (), { 8, static_cast<uint8_t> (save.grey ? 0 : alpha ? 6 : 2), 0, 0, 0 });
    chunk (out, "IHDR", header.data (), header.size ());

    // FreeImage's default resolution, 72 dpi as 2835 dots a metre
    const std::array<uint8_t, 9> density = { 0, 0, 0x0b, 0x13, 0, 0, 0x0b, 0x13, 1 };

    chunk (out, "pHYs", density.data (), density.size ());

    for (size_t at = 0; at < packed.size (); at += 8192) {
	chunk (out, "IDAT", packed.data () + at, std::min<size_t> (8192, packed.size () - at));
    }

    chunk (out, "IEND", nullptr, 0);

    return out;
}
}
