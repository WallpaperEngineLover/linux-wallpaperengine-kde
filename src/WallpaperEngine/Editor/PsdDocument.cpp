#include "PsdDocument.h"

#include <algorithm>
#include <set>
#include <span>
#include <stdexcept>
#include <string_view>

#include <nlohmann/json.hpp>
#include <zlib.h>

namespace WallpaperEngine::Editor {
namespace {
    constexpr int MaxSide = 30000;
    constexpr int64_t MaxPixels = 0x4000000;
    constexpr int MaxChannels = 56;
    // Photoshop itself stops at ten
    constexpr size_t MaxNesting = 100;
    constexpr int Alpha = -1;

    [[noreturn]] void refuse (const std::string& why) { throw std::runtime_error (why); }

    class Reader {
    public:
	Reader (std::span<const uint8_t> bytes, size_t begin, size_t end) : m_bytes (bytes), m_at (begin), m_end (end) {
	    if (begin > end || end > bytes.size ()) {
		refuse ("The PSD file is truncated.");
	    }
	}

	[[nodiscard]] size_t at () const { return m_at; }
	[[nodiscard]] size_t left () const { return m_end - m_at; }

	uint32_t number (size_t size) {
	    need (size);

	    uint32_t value = 0;

	    for (size_t i = 0; i < size; i++) {
		value = value << 8 | m_bytes[m_at++];
	    }

	    return value;
	}

	int32_t integer () { return static_cast<int32_t> (number (4)); }

	std::string_view text (size_t size) {
	    need (size);
	    m_at += size;

	    return { reinterpret_cast<const char*> (m_bytes.data ()) + m_at - size, size };
	}

	void skip (size_t size) {
	    need (size);
	    m_at += size;
	}

	Reader part (size_t size) {
	    need (size);
	    m_at += size;

	    return { m_bytes, m_at - size, m_at };
	}

    private:
	void need (size_t size) const {
	    if (size > m_end - m_at) {
		refuse ("The PSD file is truncated.");
	    }
	}

	std::span<const uint8_t> m_bytes;
	size_t m_at;
	size_t m_end;
    };

    void appendUtf8 (std::string& text, uint32_t code) {
	if (code < 0x80) {
	    text += static_cast<char> (code);
	} else if (code < 0x800) {
	    text += static_cast<char> (0xc0 | code >> 6);
	    text += static_cast<char> (0x80 | (code & 0x3f));
	} else if (code < 0x10000) {
	    text += static_cast<char> (0xe0 | code >> 12);
	    text += static_cast<char> (0x80 | (code >> 6 & 0x3f));
	    text += static_cast<char> (0x80 | (code & 0x3f));
	} else {
	    text += static_cast<char> (0xf0 | code >> 18);
	    text += static_cast<char> (0x80 | (code >> 12 & 0x3f));
	    text += static_cast<char> (0x80 | (code >> 6 & 0x3f));
	    text += static_cast<char> (0x80 | (code & 0x3f));
	}
    }

    std::string unicodeName (Reader in) {
	std::string name;

	for (uint32_t left = in.number (4); left > 0; left--) {
	    uint32_t code = in.number (2);

	    if (code >= 0xd800 && code < 0xdc00 && left > 1) {
		code = 0x10000 + ((code - 0xd800) << 10) + (in.number (2) - 0xdc00);
		left--;
	    }

	    if (code != 0) {
		appendUtf8 (name, code);
	    }
	}

	return name;
    }

    // a name without a Unicode record is in the code page of the program that wrote it, JSON takes only UTF-8
    std::string readableName (const std::string& name) {
	return nlohmann::json::parse (
		   nlohmann::json (name).dump (-1, ' ', false, nlohmann::json::error_handler_t::replace)
	)
	    .get<std::string> ();
    }

    bool isLive (std::string_view key) {
	static const std::set<std::string_view> keys { "TySh", "tySh", "SoLd", "SoLE", "PlLd", "plLd", "SoCo", "GdFl",
						       "PtFl", "levl", "curv", "brit", "CgEd", "expA", "vibA", "hue ",
						       "hue2", "blnc", "blwh", "phfl", "mixr", "clrL", "nvrt", "post",
						       "thrs", "grdm", "selc", "lfx2", "lrFX", "lmfx" };

	return keys.contains (key);
    }

    struct Parsed {
	PsdDocument::Layer layer;
	// 1 and 2 start a group, 3 ends one (the file goes from the bottom up, so the end comes first)
	uint32_t divider = 0;
    };

    void readExtra (Reader in, Parsed& parsed) {
	PsdDocument::Layer& layer = parsed.layer;

	// some programs write the record of a mask for every layer, a mask has pixels of its own too
	const size_t mask = in.number (4);

	in.skip (mask);
	layer.mask = mask > 0 && std::ranges::any_of (layer.channels, [] (const PsdDocument::Channel& channel) {
			 return channel.id < Alpha;
		     });

	Reader ranges = in.part (in.number (4));

	while (ranges.left () >= 4) {
	    layer.mixing |= ranges.number (4) != 0x0000ffff;
	}

	const uint32_t length = in.number (1);

	layer.name = in.text (length);
	in.skip (std::min<size_t> (in.left (), 3 - length % 4));

	while (in.left () >= 12) {
	    in.skip (4);

	    const std::string_view key = in.text (4);
	    const uint32_t size = in.number (4);
	    Reader data = in.part (size);

	    if (size % 2 != 0 && in.left () > 0) {
		in.skip (1);
	    }

	    if (key == "luni") {
		layer.name = unicodeName (data);
	    } else if (key == "lyid") {
		layer.id = data.number (4);
	    } else if (key == "lsct" || key == "lsdk") {
		parsed.divider = data.number (4);

		if (data.left () >= 8) {
		    data.skip (4);

		    const std::string_view blend = data.text (4);

		    std::ranges::copy (blend, layer.blend.begin ());
		}
	    } else if (key == "vmsk" || key == "vsms" || key == "vogk" || key == "vscg") {
		layer.vector = true;
	    } else if (key == "knko") {
		layer.mixing |= data.number (1) != 0;
	    } else if (key == "iOpa") {
		layer.mixing |= data.number (1) != 255;
	    } else if (isLive (key)) {
		layer.live = true;
	    }
	}

	layer.name = readableName (layer.name);
    }

    Parsed readLayer (Reader& in) {
	Parsed parsed;
	PsdDocument::Layer& layer = parsed.layer;

	layer.top = in.integer ();
	layer.left = in.integer ();
	layer.bottom = in.integer ();
	layer.right = in.integer ();

	const uint32_t channels = in.number (2);

	if (channels > MaxChannels) {
	    refuse ("The PSD layer has an invalid pixel channel.");
	}

	for (uint32_t i = 0; i < channels; i++) {
	    const int id = static_cast<int16_t> (in.number (2));

	    layer.channels.push_back ({ id, 0, in.number (4) });
	}

	if (in.text (4) != "8BIM") {
	    refuse ("Could not read the PSD layers.");
	}

	std::ranges::copy (in.text (4), layer.blend.begin ());
	layer.opacity = static_cast<uint8_t> (in.number (1));
	layer.clipping = in.number (1) != 0;
	layer.visible = (in.number (1) & 2) == 0;
	in.skip (1);
	readExtra (in.part (in.number (4)), parsed);

	return parsed;
    }

    void unpackRow (Reader packed, std::span<uint8_t> row) {
	size_t at = 0;

	while (packed.left () > 0 && at < row.size ()) {
	    const int count = static_cast<int8_t> (packed.number (1));

	    if (count >= 0) {
		for (int i = 0; i <= count; i++) {
		    const auto value = static_cast<uint8_t> (packed.number (1));

		    if (at < row.size ()) {
			row[at++] = value;
		    }
		}
	    } else if (count != -128) {
		const auto value = static_cast<uint8_t> (packed.number (1));
		const size_t end = std::min (row.size (), at + static_cast<size_t> (1 - count));

		std::fill (
		    row.begin () + static_cast<std::ptrdiff_t> (at), row.begin () + static_cast<std::ptrdiff_t> (end),
		    value
		);
		at = end;
	    }
	}

	if (at < row.size ()) {
	    refuse ("The PSD layer channel is truncated.");
	}
    }

    std::vector<uint8_t> unpackChannel (Reader in, size_t width, size_t height) {
	std::vector<uint8_t> made (width * height);
	const uint32_t compression = in.number (2);

	if (compression == 0) {
	    std::ranges::copy (in.text (made.size ()), made.begin ());
	} else if (compression == 1) {
	    std::vector<uint32_t> sizes (height);

	    for (uint32_t& size : sizes) {
		size = in.number (2);
	    }

	    for (size_t y = 0; y < height; y++) {
		unpackRow (in.part (sizes[y]), std::span (made).subspan (y * width, width));
	    }
	} else if (compression == 2 || compression == 3) {
	    const std::string_view packed = in.text (in.left ());
	    uLongf size = made.size ();

	    if (uncompress (
		    made.data (), &size, reinterpret_cast<const Bytef*> (packed.data ()),
		    static_cast<uLong> (packed.size ())
		) != Z_OK
		|| size != made.size ()) {
		refuse ("Could not decode the PSD layer pixels.");
	    }

	    for (size_t i = 0; compression == 3 && i < made.size (); i++) {
		if (i % width != 0) {
		    made[i] = static_cast<uint8_t> (made[i] + made[i - 1]);
		}
	    }
	} else {
	    refuse ("Could not read the PSD layer compression type.");
	}

	return made;
    }
}

PsdDocument PsdDocument::read (std::vector<uint8_t> bytes) {
    PsdDocument document;

    document.m_bytes = std::move (bytes);

    Reader in (document.m_bytes, 0, document.m_bytes.size ());

    if (in.left () < 26 || in.text (4) != "8BPS") {
	refuse ("This is not a PSD file.");
    }

    if (in.number (2) != 1) {
	refuse ("Large documents (PSB) are not supported, save it as PSD.");
    }

    in.skip (6);

    const uint32_t channels = in.number (2), height = in.number (4), width = in.number (4);
    const uint32_t depth = in.number (2), mode = in.number (2);

    if (channels == 0 || channels > MaxChannels || width == 0 || height == 0 || width > MaxSide || height > MaxSide) {
	refuse ("The PSD document dimensions or channel count are invalid.");
    }

    if (depth != 8 || (mode != 1 && mode != 3)) {
	refuse ("puppet artwork currently requires an 8-bit RGB or grayscale PSD");
    }

    document.width = static_cast<int> (width);
    document.height = static_cast<int> (height);
    document.grey = mode == 1;
    in.skip (in.number (4));
    in.skip (in.number (4));

    Reader section = in.part (in.number (4));

    if (section.left () < 4) {
	return document;
    }

    Reader info = section.part (section.number (4));

    if (info.left () < 2) {
	return document;
    }

    // a negative count only says that the first alpha channel is the transparency of the whole picture
    const int count = std::abs (static_cast<int> (static_cast<int16_t> (info.number (2))));
    std::vector<Parsed> parsed;

    parsed.reserve (count);
    for (int i = 0; i < count; i++) {
	parsed.push_back (readLayer (info));
    }

    for (auto& one : parsed) {
	for (auto& channel : one.layer.channels) {
	    channel.offset = info.at ();
	    info.skip (channel.size);
	}
    }

    // from the bottom up a group's end comes before its layers and its head after them
    std::vector<std::vector<size_t>> open (1);

    for (auto& one : parsed) {
	if (one.divider == 3) {
	    if (open.size () > MaxNesting) {
		refuse ("The PSD nests its layer groups too deep.");
	    }

	    open.emplace_back ();

	    continue;
	}

	const size_t index = document.layers.size ();

	if (one.divider == 1 || one.divider == 2) {
	    if (open.size () < 2) {
		refuse ("The PSD layer hierarchy contains an invalid parent.");
	    }

	    one.layer.group = true;
	    one.layer.children.assign (open.back ().rbegin (), open.back ().rend ());
	    open.pop_back ();
	}

	open.back ().push_back (index);
	document.layers.push_back (std::move (one.layer));
    }

    if (open.size () != 1) {
	refuse ("The PSD layer hierarchy contains an invalid parent.");
    }

    document.top.assign (open.front ().rbegin (), open.front ().rend ());

    return document;
}

TextureImage PsdDocument::pixels (const Layer& layer) const {
    if (!layer.hasPixels ()) {
	refuse ("This PSD layer has no stored raster pixels.");
    }

    const int64_t columns = int64_t { layer.right } - layer.left, rows = int64_t { layer.bottom } - layer.top;

    if (columns > MaxPixels || rows > MaxPixels / columns) {
	refuse ("The PSD layer is too large to decode.");
    }

    TextureImage image { static_cast<int> (columns), static_cast<int> (rows),
			 std::vector<uint8_t> (static_cast<size_t> (columns * rows * 4), 255) };
    size_t colours = 0;

    for (const auto& channel : layer.channels) {
	if (channel.id < Alpha || channel.id > 2 || (grey && channel.id > 0)) {
	    continue;
	}

	const auto plane = unpackChannel (
	    Reader (m_bytes, channel.offset, channel.offset + channel.size), static_cast<size_t> (columns),
	    static_cast<size_t> (rows)
	);
	const size_t first = channel.id == Alpha ? 3 : static_cast<size_t> (channel.id);
	const size_t last = grey && channel.id == 0 ? 2 : first;

	for (size_t to = first; to <= last; to++) {
	    for (size_t i = 0; i < plane.size (); i++) {
		image.rgba[i * 4 + to] = plane[i];
	    }
	}

	colours += channel.id != Alpha ? last - first + 1 : 0;
    }

    if (colours != 3) {
	refuse ("The PSD layer is missing its color channels.");
    }

    return image;
}
}
