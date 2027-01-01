#include "TextureChannels.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <numeric>

namespace WallpaperEngine::Editor {
namespace {
    bool samePixel (const uint8_t* base, const uint8_t* channel) {
	if (base[3] != channel[3]) {
	    return false;
	}

	if (base[3] == 0) {
	    return true;
	}

	return std::abs (static_cast<int> (base[0]) - channel[0]) < 2
	    && std::abs (static_cast<int> (base[1]) - channel[1]) < 2
	    && std::abs (static_cast<int> (base[2]) - channel[2]) < 2;
    }

    struct DiffMap {
	int width = 0;
	int height = 0;
	std::vector<uint8_t> cells;

	[[nodiscard]] bool at (int x, int y) const { return cells[static_cast<size_t> (y) * width + x] != 0; }
    };

    bool sameSize (const TextureImage& base, const TextureImage& channel) {
	return base.width == channel.width && base.height == channel.height && base.width > 0 && base.height > 0
	    && base.rgba.size () == static_cast<size_t> (base.width) * base.height * 4
	    && channel.rgba.size () == base.rgba.size ();
    }

    DiffMap diffMap (const TextureImage& base, const TextureImage& channel) {
	DiffMap map { base.width, base.height,
		      std::vector<uint8_t> (static_cast<size_t> (base.width) * base.height, 0) };

	for (size_t i = 0; i < map.cells.size (); i++) {
	    map.cells[i] = samePixel (&base.rgba[i * 4], &channel.rgba[i * 4]) ? 0 : 1;
	}

	return map;
    }

    void growRight (const DiffMap& map, const ChannelRect& old, ChannelRect& rect) {
	if (old.x1 >= map.width) {
	    return;
	}

	for (int row = old.y0; row <= old.y1 && row < map.height; row++) {
	    if (map.at (old.x1, row)) {
		rect.x1 = old.x1 + 1;
		rect.y1 = std::max (rect.y1, row + 1);
	    }
	}
    }

    void growDown (const DiffMap& map, const ChannelRect& old, ChannelRect& rect) {
	if (old.y1 >= map.height) {
	    return;
	}

	for (int column = old.x1 - 1; column >= old.x0 - 1 && column >= 0; column--) {
	    if (map.at (column, old.y1)) {
		rect.y1 = old.y1 + 1;
		rect.x0 = std::min (rect.x0, column);
	    }
	}
    }

    void growLeft (const DiffMap& map, const ChannelRect& old, ChannelRect& rect) {
	if (old.x0 <= 0) {
	    return;
	}

	for (int row = old.y1 - 1; row >= old.y0 && row >= 0; row--) {
	    if (map.at (old.x0 - 1, row)) {
		rect.x0 = old.x0 - 1;
		rect.y1 = std::max (rect.y1, row + 1);
	    }
	}
    }

    ChannelRect cropAround (const DiffMap& map, int x, int y) {
	ChannelRect rect { x, y, x + 1, y + 1 };
	bool changed = true;

	while (changed) {
	    const ChannelRect old = rect;

	    growRight (map, old, rect);
	    growDown (map, old, rect);
	    growLeft (map, old, rect);

	    changed = rect.x0 != old.x0 || rect.x1 != old.x1 || rect.y1 != old.y1;
	}

	return rect;
    }

    // marks the pixels a crop covers (its edges included, as the crops are tested), so a pixel is looked up in one
    // read instead of against every crop
    void markCovered (std::vector<uint8_t>& covered, int width, int height, const ChannelRect& r) {
	for (int y = std::max (r.y0, 0); y <= std::min (r.y1, height - 1); y++) {
	    for (int x = std::max (r.x0, 0); x <= std::min (r.x1, width - 1); x++) {
		covered[static_cast<size_t> (y) * width + x] = 1;
	    }
	}
    }
}

std::vector<ChannelRect> channelCrops (const TextureImage& base, const TextureImage& channel) {
    std::vector<ChannelRect> crops;

    if (!sameSize (base, channel)) {
	return crops;
    }

    const DiffMap map = diffMap (base, channel);
    std::vector<uint8_t> covered (static_cast<size_t> (map.width) * map.height, 0);

    for (int y = 0; y < map.height; y++) {
	for (int x = 0; x < map.width; x++) {
	    if (map.at (x, y) && covered[static_cast<size_t> (y) * map.width + x] == 0) {
		crops.push_back (cropAround (map, x, y));
		markCovered (covered, map.width, map.height, crops.back ());
	    }
	}
    }

    return crops;
}

std::optional<ChannelAtlas> buildChannelAtlas (
    const TextureImage& base, const std::vector<TextureImage>& channels, bool alphaWriting, std::string* error
) {
    const auto fail = [&] (const std::string& text) -> std::optional<ChannelAtlas> {
	if (error != nullptr) {
	    *error = text;
	}

	return std::nullopt;
    };

    struct Piece {
	size_t channel = 0;
	ChannelRect rect;
	int atlasX = 0;
	int atlasY = 0;
    };

    std::vector<Piece> pieces;

    for (size_t channel = 0; channel < channels.size (); channel++) {
	if (channels[channel].width != base.width || channels[channel].height != base.height) {
	    return fail ("a texture channel must have the same resolution as the puppet");
	}

	for (const ChannelRect& rect : channelCrops (base, channels[channel])) {
	    pieces.push_back ({ channel, rect });
	}
    }

    ChannelAtlas atlas;

    atlas.elements.resize (channels.size ());

    if (pieces.empty ()) {
	return atlas;
    }

    // shelves: tallest pieces first, rows as wide as the widest piece or the square root of the area
    std::vector<size_t> order (pieces.size ());

    std::iota (order.begin (), order.end (), size_t { 0 });
    std::stable_sort (order.begin (), order.end (), [&pieces] (size_t a, size_t b) {
	return pieces[a].rect.y1 - pieces[a].rect.y0 > pieces[b].rect.y1 - pieces[b].rect.y0;
    });

    long long area = 0;
    int widest = 0;

    for (const Piece& piece : pieces) {
	area += static_cast<long long> (piece.rect.x1 - piece.rect.x0) * (piece.rect.y1 - piece.rect.y0);
	widest = std::max (widest, piece.rect.x1 - piece.rect.x0);
    }

    const int rowWidth = std::max (widest, static_cast<int> (std::ceil (std::sqrt (static_cast<double> (area)))));
    int x = 0;
    int y = 0;
    int rowHeight = 0;
    int width = 0;

    for (const size_t index : order) {
	Piece& piece = pieces[index];
	const int pieceWidth = piece.rect.x1 - piece.rect.x0;
	const int pieceHeight = piece.rect.y1 - piece.rect.y0;

	if (x > 0 && x + pieceWidth > rowWidth) {
	    y += rowHeight;
	    x = 0;
	    rowHeight = 0;
	}

	piece.atlasX = x;
	piece.atlasY = y;
	x += pieceWidth;
	rowHeight = std::max (rowHeight, pieceHeight);
	width = std::max (width, x);
    }

    const int height = y + rowHeight;

    if (width > 8192 || height > 8192) {
	return fail ("the texture channels do not fit in one picture");
    }

    atlas.image = { width, height, std::vector<uint8_t> (static_cast<size_t> (width) * height * 4, 0) };

    for (const Piece& piece : pieces) {
	const TextureImage& source = channels[piece.channel];

	for (int row = piece.rect.y0; row < piece.rect.y1; row++) {
	    for (int column = piece.rect.x0; column < piece.rect.x1; column++) {
		const size_t from = (static_cast<size_t> (row) * base.width + column) * 4;
		const size_t to = (static_cast<size_t> (piece.atlasY + row - piece.rect.y0) * width + piece.atlasX
				   + column - piece.rect.x0)
		    * 4;

		std::copy_n (
		    source.rgba.begin () + static_cast<std::ptrdiff_t> (from), 4,
		    atlas.image.rgba.begin () + static_cast<std::ptrdiff_t> (to)
		);

		if (!alphaWriting && std::equal (&source.rgba[from], &source.rgba[from] + 3, &base.rgba[from])) {
		    atlas.image.rgba[to + 3] = 0;
		}
	    }
	}

	ChannelElement element;
	const auto pieceWidth = static_cast<float> (piece.rect.x1 - piece.rect.x0);
	const auto pieceHeight = static_cast<float> (piece.rect.y1 - piece.rect.y0);

	element.posX0 = static_cast<float> (piece.rect.x0);
	element.posY0 = static_cast<float> (base.height - piece.rect.y0);
	element.posX1 = static_cast<float> (piece.rect.x1);
	element.posY1 = static_cast<float> (base.height - piece.rect.y1);
	element.uvX0 = static_cast<float> (piece.atlasX) / static_cast<float> (width);
	element.uvY0 = 1.0f - static_cast<float> (piece.atlasY) / static_cast<float> (height);
	element.uvX1 = (static_cast<float> (piece.atlasX) + pieceWidth) / static_cast<float> (width);
	element.uvY1 = 1.0f - (static_cast<float> (piece.atlasY) + pieceHeight) / static_cast<float> (height);
	atlas.elements[piece.channel].push_back (element);
    }

    return atlas;
}

TextureImage channelPicture (
    const TextureImage& base, const TextureImage& atlas, const std::vector<ChannelElement>& elements, bool alphaWriting
) {
    TextureImage picture = base;
    // a damaged element can lie anywhere, only what is on the picture is walked through
    const auto pixels = [] (float value, int scale) {
	return static_cast<int> (std::lround (std::clamp (value * static_cast<float> (scale), -1e6f, 1e6f)));
    };

    for (const ChannelElement& element : elements) {
	const int left = pixels (element.posX0, 1), top = base.height - pixels (element.posY0, 1);
	const int right = std::min (pixels (element.posX1, 1), base.width);
	const int bottom = std::min (base.height - pixels (element.posY1, 1), base.height);
	const int u = pixels (element.uvX0, atlas.width), v = pixels (1.0f - element.uvY0, atlas.height);

	for (int toY = std::max (top, 0); toY < bottom; toY++) {
	    for (int toX = std::max (left, 0); toX < right; toX++) {
		const int x = toX - left, y = toY - top;
		const int fromX = u + (element.flipped ? y : x), fromY = v + (element.flipped ? x : y);

		if (fromX < 0 || fromY < 0 || fromX >= atlas.width || fromY >= atlas.height) {
		    continue;
		}

		const uint8_t* from = &atlas.rgba[(static_cast<size_t> (fromY) * atlas.width + fromX) * 4];
		uint8_t* to = &picture.rgba[(static_cast<size_t> (toY) * base.width + toX) * 4];

		if (alphaWriting) {
		    std::copy_n (from, 4, to);
		} else if (from[3] != 0) {
		    std::copy_n (from, 3, to);
		}
	    }
	}
    }

    return picture;
}
}
