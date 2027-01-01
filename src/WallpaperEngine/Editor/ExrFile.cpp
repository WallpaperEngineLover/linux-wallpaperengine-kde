#include "ExrFile.h"

#include <cmath>
#include <cstring>
#include <string>

#include <zlib.h>

#include "ByteOut.h"

namespace WallpaperEngine::Editor::ExrFile {
namespace {
    constexpr int ZipRows = 16;

    void attribute (
	std::vector<uint8_t>& out, const std::string& name, const std::string& type, const std::vector<uint8_t>& value
    ) {
	putText (out, name);
	putText (out, type);
	put32 (out, static_cast<uint32_t> (value.size ()));
	out.insert (out.end (), value.begin (), value.end ());
    }

    // the byte interleave and delta predictor of ZIP compression
    std::vector<uint8_t> predict (const std::vector<uint8_t>& raw) {
	const size_t n = raw.size ();
	std::vector<uint8_t> t (n);
	size_t a = 0, b = (n + 1) / 2;

	for (size_t i = 0; i < n; i++) {
	    t[i % 2 == 0 ? a++ : b++] = raw[i];
	}

	for (size_t i = n; i-- > 1;) {
	    t[i] = static_cast<uint8_t> (static_cast<int> (t[i]) - static_cast<int> (t[i - 1]) + 128 + 256);
	}

	return t;
    }

    std::vector<uint8_t> unpredict (std::vector<uint8_t> t) {
	const size_t n = t.size ();

	for (size_t i = 1; i < n; i++) {
	    t[i] = static_cast<uint8_t> (static_cast<int> (t[i - 1]) + static_cast<int> (t[i]) - 128);
	}

	std::vector<uint8_t> raw (n);
	size_t a = 0, b = (n + 1) / 2;

	for (size_t i = 0; i < n; i++) {
	    raw[i] = t[i % 2 == 0 ? a++ : b++];
	}

	return raw;
    }

    struct Reader {
	const std::vector<uint8_t>& bytes;
	size_t at = 0;

	[[nodiscard]] bool has (size_t n) const { return at <= bytes.size () && n <= bytes.size () - at; }

	std::optional<uint32_t> u32 () {
	    if (!has (4)) {
		return std::nullopt;
	    }

	    uint32_t v = 0;

	    for (int i = 0; i < 4; i++) {
		v |= static_cast<uint32_t> (bytes[at++]) << (8 * i);
	    }

	    return v;
	}

	std::optional<uint64_t> u64 () {
	    const auto low = u32 ();
	    const auto high = u32 ();

	    if (!low || !high) {
		return std::nullopt;
	    }

	    return static_cast<uint64_t> (*high) << 32 | *low;
	}

	std::optional<std::string> text () {
	    std::string made;

	    while (at < bytes.size () && bytes[at] != 0) {
		made.push_back (static_cast<char> (bytes[at++]));
	    }

	    if (at >= bytes.size ()) {
		return std::nullopt;
	    }

	    at++;

	    return made;
	}
    };

    float halfToFloat (uint16_t h) {
	const int sign = h >> 15, exponent = (h >> 10) & 0x1F, mantissa = h & 0x3FF;
	float value;

	if (exponent == 0) {
	    value = std::ldexp (static_cast<float> (mantissa), -24);
	} else if (exponent == 31) {
	    value = mantissa != 0 ? NAN : INFINITY;
	} else {
	    value = std::ldexp (static_cast<float> (mantissa | 0x400), exponent - 25);
	}

	return sign != 0 ? -value : value;
    }
}

std::vector<uint8_t> encode (const ImageOps::Field& plane) {
    const int width = plane.width, height = plane.height;
    std::vector<uint8_t> out { 0x76, 0x2f, 0x31, 0x01 };

    put32 (out, 2);

    std::vector<uint8_t> channels;

    putText (channels, "Y");
    put32 (channels, 2);
    channels.insert (channels.end (), { 0, 0, 0, 0 });
    put32 (channels, 1);
    put32 (channels, 1);
    channels.push_back (0);

    std::vector<uint8_t> window;

    put32 (window, 0);
    put32 (window, 0);
    put32 (window, static_cast<uint32_t> (width - 1));
    put32 (window, static_cast<uint32_t> (height - 1));

    std::vector<uint8_t> one, centre;

    putFloat (one, 1.0f);
    putFloat (centre, 0.0f);
    putFloat (centre, 0.0f);

    attribute (out, "channels", "chlist", channels);
    attribute (out, "compression", "compression", { 3 });
    attribute (out, "dataWindow", "box2i", window);
    attribute (out, "displayWindow", "box2i", window);
    attribute (out, "lineOrder", "lineOrder", { 0 });
    attribute (out, "pixelAspectRatio", "float", one);
    attribute (out, "screenWindowCenter", "v2f", centre);
    attribute (out, "screenWindowWidth", "float", one);
    out.push_back (0);

    const int blocks = (height + ZipRows - 1) / ZipRows;
    const size_t table = out.size ();

    out.resize (table + static_cast<size_t> (blocks) * 8);

    for (int block = 0; block < blocks; block++) {
	const int first = block * ZipRows, rows = std::min (ZipRows, height - first);
	std::vector<uint8_t> raw (static_cast<size_t> (rows) * width * 4);

	std::memcpy (raw.data (), plane.row (first), raw.size ());

	const std::vector<uint8_t> predicted = predict (raw);
	uLongf packedSize = compressBound (static_cast<uLong> (predicted.size ()));
	std::vector<uint8_t> packed (packedSize);

	compress2 (packed.data (), &packedSize, predicted.data (), static_cast<uLong> (predicted.size ()), 6);
	packed.resize (packedSize);

	const std::vector<uint8_t>& data = packed.size () < raw.size () ? packed : raw;
	const uint64_t offset = out.size ();

	for (int i = 0; i < 8; i++) {
	    out[table + static_cast<size_t> (block) * 8 + i] = static_cast<uint8_t> (offset >> (8 * i));
	}

	put32 (out, static_cast<uint32_t> (first));
	put32 (out, static_cast<uint32_t> (data.size ()));
	out.insert (out.end (), data.begin (), data.end ());
    }

    return out;
}

std::optional<ImageOps::Field> decode (const std::vector<uint8_t>& bytes) {
    Reader in { bytes };
    const auto magic = in.u32 ();
    const auto version = in.u32 ();

    if (!magic || *magic != 0x01312f76 || !version || (*version & 0xFF) != 2 || (*version & 0x200) != 0) {
	return std::nullopt;
    }

    std::vector<std::pair<std::string, int>> channels;
    int compression = -1;
    int32_t window[4] = { 0, 0, -1, -1 };

    for (;;) {
	const auto name = in.text ();

	if (!name) {
	    return std::nullopt;
	}

	if (name->empty ()) {
	    break;
	}

	const auto type = in.text ();
	const auto size = in.u32 ();

	if (!type || !size || !in.has (*size)) {
	    return std::nullopt;
	}

	const size_t end = in.at + *size;

	if (*name == "channels") {
	    while (in.at < end) {
		const auto channel = in.text ();

		if (!channel || channel->empty ()) {
		    break;
		}

		const auto pixel = in.u32 ();

		in.at += 12;

		if (!pixel) {
		    return std::nullopt;
		}

		channels.emplace_back (*channel, static_cast<int> (*pixel));
	    }
	} else if (*name == "compression" && *size == 1) {
	    compression = bytes[in.at];
	} else if (*name == "dataWindow" && *size == 16) {
	    for (int& v : window) {
		v = static_cast<int32_t> (*in.u32 ());
	    }
	}

	in.at = end;
    }

    const int64_t columns = int64_t { window[2] } - window[0] + 1, lines = int64_t { window[3] } - window[1] + 1;

    if (channels.empty () || columns <= 0 || lines <= 0 || columns > 0x8000 || lines > 0x8000
	|| (compression != 0 && compression != 2 && compression != 3)) {
	return std::nullopt;
    }

    const int width = static_cast<int> (columns), height = static_cast<int> (lines);

    std::vector<size_t> sizes;
    size_t line = 0;

    for (const auto& [name, pixel] : channels) {
	if (pixel != 1 && pixel != 2) {
	    return std::nullopt;
	}

	sizes.push_back (pixel == 2 ? 4 : 2);
	line += sizes.back () * width;
    }

    // deflate packs a byte into a thousandth of one at the best
    if (line * static_cast<size_t> (height) / 1040 > bytes.size ()) {
	return std::nullopt;
    }

    // channels are stored sorted by name; the first one is read
    const int rowsPerBlock = compression == 3 ? ZipRows : 1;
    const int blocks = (height + rowsPerBlock - 1) / rowsPerBlock;
    std::vector<uint64_t> offsets;

    for (int i = 0; i < blocks; i++) {
	const auto offset = in.u64 ();

	if (!offset) {
	    return std::nullopt;
	}

	offsets.push_back (*offset);
    }

    ImageOps::Field made (width, height);

    for (const uint64_t offset : offsets) {
	Reader block { bytes, static_cast<size_t> (offset) };
	const auto y = block.u32 ();
	const auto size = block.u32 ();

	if (!y || !size || !block.has (*size)) {
	    return std::nullopt;
	}

	const int64_t place = int64_t { static_cast<int32_t> (*y) } - window[1];

	if (place < 0 || place >= height) {
	    return std::nullopt;
	}

	const int first = static_cast<int> (place), rows = std::min (rowsPerBlock, height - first);

	const size_t expected = line * rows;
	std::vector<uint8_t> raw (
	    bytes.begin () + static_cast<ptrdiff_t> (block.at),
	    bytes.begin () + static_cast<ptrdiff_t> (block.at + *size)
	);

	if (compression != 0 && raw.size () < expected) {
	    std::vector<uint8_t> unpacked (expected);
	    auto length = static_cast<uLongf> (expected);

	    if (uncompress (unpacked.data (), &length, raw.data (), static_cast<uLong> (raw.size ())) != Z_OK
		|| length != expected) {
		return std::nullopt;
	    }

	    raw = unpredict (std::move (unpacked));
	}

	if (raw.size () != expected) {
	    return std::nullopt;
	}

	for (int r = 0; r < rows; r++) {
	    const uint8_t* source = raw.data () + line * r;
	    float* target = made.row (first + r);

	    for (int x = 0; x < width; x++) {
		if (sizes[0] == 4) {
		    std::memcpy (&target[x], source + static_cast<size_t> (x) * 4, 4);
		} else {
		    uint16_t h;

		    std::memcpy (&h, source + static_cast<size_t> (x) * 2, 2);
		    target[x] = halfToFloat (h);
		}
	    }
	}
    }

    return made;
}
}
