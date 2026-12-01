#include "EffectBounds.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace WallpaperEngine::Render::Objects::Effects::EffectBounds {
namespace {
    constexpr std::array<Rule, 6> RULES { {
	// effects/shake, the opacity mask is g_Texture3, g_Texture1 is the flow map
	{ 0x0eb29c3d2882f1ebULL, 0x313f7f4033a6ded3ULL, 3, Reach::ShakeAmplitude, "AUDIOPROCESSING" },
	{ 0x964a8f60b6cec261ULL, 0x4681214dca542252ULL, 1, Reach::None, nullptr },
	// effects/foliagesway, MODE 1 moves the vertices instead
	{ 0x3a35a9f63a74fa48ULL, 0x00460ffe04476a75ULL, 1, Reach::None, "MODE" },
	{ 0x2c2b2e0522fadb37ULL, 0x9c3a538d07a24c30ULL, 1, Reach::None, nullptr },
	// workshop/2554230787 periodic_waterwaves
	{ 0x039a2573ed94efddULL, 0xdf8c8f4ccf720338ULL, 1, Reach::None, nullptr },
	// workshop/2973943998 iris_movement__
	{ 0xdc378482d745616fULL, 0x4a7d7754ddb5f8adULL, 1, Reach::None, nullptr },
    } };
}

const Rule* findRule (const uint64_t vertexDigest, const uint64_t fragmentDigest) {
    const auto it = std::ranges::find_if (RULES, [&] (const Rule& rule) {
	return rule.vertex == vertexDigest && rule.fragment == fragmentDigest;
    });

    return it == RULES.end () ? nullptr : &*it;
}

bool TileMap::empty () const {
    return std::ranges::none_of (this->occupied, [] (const uint8_t value) { return value != 0; });
}

TileMap scanMask (const std::span<const uint8_t> red, const int width, const int height, const int tile) {
    TileMap map;
    map.tile = std::max (tile, 1);
    map.tilesX = (std::max (width, 1) + map.tile - 1) / map.tile;
    map.tilesY = (std::max (height, 1) + map.tile - 1) / map.tile;
    map.occupied.assign (static_cast<size_t> (map.tilesX) * static_cast<size_t> (map.tilesY), 0);

    if (width <= 0 || height <= 0 || red.size () < static_cast<size_t> (width) * static_cast<size_t> (height)) {
	// nothing known about it, the whole texture counts
	std::ranges::fill (map.occupied, 1);
	return map;
    }

    for (int y = 0; y < height; y++) {
	const auto row
	    = red.subspan (static_cast<size_t> (y) * static_cast<size_t> (width), static_cast<size_t> (width));
	uint8_t* tiles = map.occupied.data () + static_cast<size_t> (y / map.tile) * static_cast<size_t> (map.tilesX);

	for (int x = 0; x < width; x++) {
	    if (row[static_cast<size_t> (x)] != 0) {
		tiles[x / map.tile] = 1;
		// the rest of this tile's row is of no interest
		x = (x / map.tile + 1) * map.tile - 1;
	    }
	}
    }

    return map;
}

float reachOf (const Reach reach, const float amplitude) {
    switch (reach) {
	case Reach::ShakeAmplitude:
	    return 1.01f * amplitude * amplitude;
	case Reach::None:
	default:
	    return 0.0f;
    }
}

namespace {
    // out[i] = 1 where one of the `n` elements within `reach` of it (around the ends too) is set in `in`, element i of
    // a line sits `stride` bytes after the one before
    void dilate (const uint8_t* in, uint8_t* out, const int n, const int reach, const size_t stride) {
	constexpr int NONE = std::numeric_limits<int>::max () / 2;
	int since = NONE;

	// two laps each way: the second one has seen the whole line before it reaches an element
	for (int i = 0; i < 2 * n; i++) {
	    const size_t at = static_cast<size_t> (i % n) * stride;
	    since = in[at] != 0 ? 0 : since + 1;

	    if (i >= n && since <= reach) {
		out[at] = 1;
	    }
	}

	since = NONE;

	for (int i = 2 * n - 1; i >= 0; i--) {
	    const size_t at = static_cast<size_t> (i % n) * stride;
	    since = in[at] != 0 ? 0 : since + 1;

	    if (i < n && since <= reach) {
		out[at] = 1;
	    }
	}
    }

    // every tile within `reachX` x `reachY` tiles of an occupied one, around the edges too
    std::vector<uint8_t> grow (const TileMap& map, const int reachX, const int reachY) {
	const int nx = map.tilesX;
	const int ny = map.tilesY;
	std::vector<uint8_t> across (map.occupied.size (), 0);
	std::vector<uint8_t> grown (map.occupied.size (), 0);

	for (int y = 0; y < ny; y++) {
	    const size_t row = static_cast<size_t> (y) * static_cast<size_t> (nx);
	    dilate (map.occupied.data () + row, across.data () + row, nx, reachX, 1);
	}

	for (int x = 0; x < nx; x++) {
	    dilate (across.data () + x, grown.data () + x, ny, reachY, static_cast<size_t> (nx));
	}

	return grown;
    }

    int pixelsFloor (const int texel, const float maskSize, const int target) {
	return std::clamp (
	    static_cast<int> (std::floor (static_cast<float> (texel) / maskSize * static_cast<float> (target))), 0,
	    target
	);
    }

    int pixelsCeil (const int texel, const float maskSize, const int target) {
	return std::clamp (
	    static_cast<int> (std::ceil (static_cast<float> (texel) / maskSize * static_cast<float> (target))) + 1, 0,
	    target
	);
    }
}

std::vector<Rect>
regionsFor (const TileMap& map, const glm::vec2 maskSize, const float reach, const glm::ivec2 target) {
    if (map.empty () || maskSize.x <= 0.0f || maskSize.y <= 0.0f || map.tile <= 0) {
	return {};
    }

    // a bilinear read reaches a texel away, the interpolated uv is rounded by another one
    const int reachX = std::min (
	static_cast<int> (std::ceil ((2.0f + reach * maskSize.x) / static_cast<float> (map.tile))), map.tilesX
    );
    const int reachY = std::min (
	static_cast<int> (std::ceil ((2.0f + reach * maskSize.y) / static_cast<float> (map.tile))), map.tilesY
    );
    const auto active = grow (map, reachX, reachY);
    const int nx = map.tilesX;
    const int ny = map.tilesY;

    // per tile row the runs of active tiles, rows with the same runs make one rectangle
    using Run = std::pair<int, int>;
    std::vector<Rect> rects;
    std::vector<Run> previous;
    int blockStart = 0;
    int activeTiles = 0;

    const auto flush = [&] (const int endRow) {
	for (const auto& [first, last] : previous) {
	    const int x0 = pixelsFloor (first * map.tile, maskSize.x, target.x);
	    const int x1 = pixelsCeil (last * map.tile, maskSize.x, target.x);
	    const int y0 = pixelsFloor (blockStart * map.tile, maskSize.y, target.y);
	    const int y1 = pixelsCeil (endRow * map.tile, maskSize.y, target.y);

	    rects.push_back ({ x0, y0, std::max (x1 - x0, 0), std::max (y1 - y0, 0) });
	}
    };

    std::vector<Run> runs;

    for (int y = 0; y <= ny; y++) {
	runs.clear ();

	for (int x = 0; y < ny && x < nx; x++) {
	    if (active[static_cast<size_t> (y * nx + x)] == 0) {
		continue;
	    }

	    int end = x;

	    while (end + 1 < nx && active[static_cast<size_t> (y * nx + end + 1)] != 0) {
		end++;
	    }

	    runs.emplace_back (x, end + 1);
	    activeTiles += end + 1 - x;
	    x = end;
	}

	if (y == 0 || runs != previous) {
	    if (y > 0) {
		flush (y);
	    }

	    std::swap (previous, runs);
	    blockStart = y;
	}
    }

    // most of the layer: one pass over all of it is cheaper than the pieces and their copies
    if (activeTiles * 10 > nx * ny * 7) {
	return { { 0, 0, target.x, target.y } };
    }

    return rects;
}
}
