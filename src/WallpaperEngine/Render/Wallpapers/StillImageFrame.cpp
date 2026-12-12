#include "StillImageFrame.h"

#include <algorithm>
#include <cmath>

namespace WallpaperEngine::Render::Wallpapers::StillImageFrame {
namespace {
    struct Margins {
	float left = 0.0f;
	float right = 0.0f;
	float bottom = 0.0f;
	float top = 0.0f;
    };

    Margins margins (
	const float w, const float h, const float W, const float H, const int mode,
	const std::array<float, 4>& alignment
    ) {
	const float pictureAspect = w / h;
	const float windowAspect = W / H;
	const float position = alignment[3];
	Margins m;

	switch (mode) {
	    case 1:
		if (windowAspect > pictureAspect) {
		    const float half = (w - (h / H) * W) * 0.5f;
		    m.right = ((1.0f - position) + (1.0f - position)) * half;
		    m.left = (position * half) + (position * half);
		    return m;
		}
		break;
	    case 2:
		return m;
	    case 3:
		{
		    const float wider = w - W;
		    m.left = wider * alignment[0];
		    m.right = (1.0f - alignment[0]) * wider;
		    m.bottom = (1.0f - alignment[1]) * (h - H);
		    m.top = (h - H) * alignment[1];
		    return m;
		}
	    case 4:
		{
		    const float x = alignment[0];
		    const float y = alignment[1];
		    const float left = w - (x * (w + W));
		    const float right = w - ((1.0f - x) * (w + W));
		    const float bottom = h - ((1.0f - y) * (h + H));
		    const float top = h - (y * (h + H));
		    const auto zoom
			= static_cast<float> (std::pow (static_cast<double> ((1.0f - alignment[2]) + 1.0f), 4.0));
		    const float grow = std::max (-0.99f, zoom - 1.0f);
		    const float growY = ((h - top) - bottom) * grow;
		    const float growX = ((w - right) - left) * grow;
		    m.top = top - (y * growY);
		    m.left = left - (x * growX);
		    m.bottom = bottom - (growY * (1.0f - y));
		    m.right = right - (growX * (1.0f - x));
		    return m;
		}
	    default:
		if (pictureAspect > windowAspect) {
		    const float half = (w - (h / H) * W) * 0.5f;
		    m.left = ((1.0f - position) + (1.0f - position)) * half;
		    m.right = (position * half) + (position * half);
		    return m;
		}
		break;
	}

	const float half = (h - (w / W) * H) * 0.5f;
	m.bottom = ((1.0f - position) + (1.0f - position)) * half;
	m.top = (position * half) + (position * half);
	return m;
    }

    void widen (int& low, int& high, const int limit) {
	if (high != low) {
	    return;
	}

	low = std::max (low - 1, 0);
	high = std::min (high + 1, limit);
    }
}

Placement place (
    const int windowWidth, const int windowHeight, const int pictureWidth, const int pictureHeight, const int mode,
    const std::array<float, 4>& alignment
) {
    Placement p { { 0, 0, pictureWidth, pictureHeight }, { 0, 0, windowWidth, windowHeight } };
    const Margins m = margins (
	static_cast<float> (pictureWidth), static_cast<float> (pictureHeight), static_cast<float> (windowWidth),
	static_cast<float> (windowHeight), mode, alignment
    );
    const auto crop = [] (int& edge, const float margin, const int sign) {
	if (margin > 0.0f) {
	    edge = static_cast<int> (static_cast<float> (edge) + sign * margin);
	}
    };
    crop (p.source.x0, m.left, 1);
    crop (p.source.y0, m.bottom, 1);
    crop (p.source.x1, m.right, -1);
    crop (p.source.y1, m.top, -1);
    const int padLeft = m.left < 0.0f ? static_cast<int> (m.left + 0.0f) : 0;
    const int padBottom = m.bottom < 0.0f ? static_cast<int> (m.bottom + 0.0f) : 0;
    const int padRight = m.right < 0.0f ? static_cast<int> (0.0f - m.right) : 0;
    const int padTop = m.top < 0.0f ? static_cast<int> (0.0f - m.top) : 0;
    const auto padX = static_cast<float> (padRight - padLeft);
    const auto padY = static_cast<float> (padTop - padBottom);

    if (padX > 0.0f) {
	const float perPixel
	    = static_cast<float> (windowWidth) / (static_cast<float> (p.source.x1 - p.source.x0) + padX);
	p.destination.x0
	    = static_cast<int> (static_cast<float> (p.destination.x0) - static_cast<float> (padLeft) * perPixel);
	p.destination.x1
	    = static_cast<int> (static_cast<float> (p.destination.x1) - static_cast<float> (padRight) * perPixel);
    }

    if (padY > 0.0f) {
	const float perPixel
	    = static_cast<float> (windowHeight) / (static_cast<float> (p.source.y1 - p.source.y0) + padY);
	p.destination.y0
	    = static_cast<int> (static_cast<float> (p.destination.y0) - static_cast<float> (padBottom) * perPixel);
	p.destination.y1
	    = static_cast<int> (static_cast<float> (p.destination.y1) - static_cast<float> (padTop) * perPixel);
    }

    widen (p.source.x0, p.source.x1, pictureWidth);
    widen (p.source.y0, p.source.y1, pictureHeight);
    return p;
}

namespace {
    // corner aligned bilinear: output pixel i reads the source at (size - 1) * i / count, the weights cut to bytes
    void bilinear (
	const uint8_t* source, const int stride, const int x0, const int y0, const int width, const int height,
	uint8_t* out, const int outStride, const Rect& to
    ) {
	const int toWidth = to.x1 - to.x0;
	const int toHeight = to.y1 - to.y0;
	const auto spanX = static_cast<float> (width - 1);
	const auto spanY = static_cast<float> (height - 1);
	// the original reads one pixel past a one pixel wide or high source, this stays inside it
	const int lastX = width - 1;
	const int lastY = height - 1;

	for (int row = 0; row < toHeight; row++) {
	    const float fy = spanY * (static_cast<float> (row) / static_cast<float> (toHeight));
	    const int iy = static_cast<int> (std::floor (fy));
	    const float wy = fy - static_cast<float> (iy);
	    const float wy1 = 1.0f - wy;
	    const uint8_t* rowA = source + 4 * (x0 + stride * (y0 + iy));
	    const uint8_t* rowB = source + 4 * (x0 + stride * (y0 + std::min (iy + 1, lastY)));
	    uint8_t* dest = out + 4 * (to.x0 + outStride * (to.y0 + row));

	    for (int column = 0; column < toWidth; column++) {
		const float fx = spanX * (static_cast<float> (column) / static_cast<float> (toWidth));
		const int ix = static_cast<int> (std::floor (fx));
		const float wx = fx - static_cast<float> (ix);
		const float wx1 = 1.0f - wx;
		const int a = 4 * ix;
		const int b = 4 * std::min (ix + 1, lastX);

		for (int c = 0; c < 3; c++) {
		    const auto p00 = static_cast<float> (rowA[a + c]);
		    const auto p01 = static_cast<float> (rowA[b + c]);
		    const auto p10 = static_cast<float> (rowB[a + c]);
		    const auto p11 = static_cast<float> (rowB[b + c]);
		    dest[4 * column + c] = static_cast<uint8_t> (
			static_cast<int> (((wx1 * p00) + (p01 * wx)) * wy1 + ((wx1 * p10) + (p11 * wx)) * wy)
		    );
		}

		dest[4 * column + 3] = 255;
	    }
	}
    }
}

void scale (
    const uint8_t* source, const int sourceStride, const Rect& from, uint8_t* out, const int outStride, const Rect& to
) {
    const int fromWidth = from.x1 - from.x0;
    const int fromHeight = from.y1 - from.y0;
    const int toWidth = to.x1 - to.x0;
    const int toHeight = to.y1 - to.y0;

    if (fromWidth <= 0 || fromHeight <= 0 || toWidth <= 0 || toHeight <= 0) {
	return;
    }

    if (fromWidth == toWidth && fromHeight == toHeight) {
	for (int row = 0; row < toHeight; row++) {
	    for (int column = 0; column < toWidth; column++) {
		const uint8_t* s = source + 4 * (column + from.x0 + sourceStride * (row + from.y0));
		uint8_t* d = out + 4 * (column + to.x0 + outStride * (row + to.y0));
		std::copy_n (s, 3, d);
		d[3] = 255;
	    }
	}
	return;
    }

    if (toHeight <= 4 || toWidth <= 4 || fromHeight <= 4 || fromWidth <= 4 || 2 * toHeight >= fromHeight
	|| 2 * toWidth >= fromWidth) {
	bilinear (source, sourceStride, from.x0, from.y0, fromWidth, fromHeight, out, outStride, to);
	return;
    }

    // more than twice as big on both axes: halve with a 2x2 box (odd last rows and columns dropped) until it no
    // longer is, then the bilinear pass
    std::vector<uint8_t> halved;
    const uint8_t* level = source;
    int stride = sourceStride;
    int x0 = from.x0;
    int y0 = from.y0;
    int width = fromWidth;
    int height = fromHeight;

    while (2 * toWidth < width && 2 * toHeight < height) {
	width /= 2;
	height /= 2;
	std::vector<uint8_t> next (static_cast<size_t> (4) * width * height, 0);

	for (int row = 0; row < 2 * height; row += 2) {
	    const uint8_t* top = level + 4 * (x0 + stride * (row + y0));
	    const uint8_t* bottom = level + 4 * (x0 + stride * (row + y0 + 1));
	    uint8_t* dest = next.data () + 4 * width * (row >> 1);

	    for (int column = 0; column < 2 * width; column += 2) {
		for (int c = 0; c < 3; c++) {
		    const int sum = top[4 * column + c] + top[4 * column + 4 + c] + bottom[4 * column + 4 + c]
			+ bottom[4 * column + c];
		    dest[4 * (column >> 1) + c]
			= static_cast<uint8_t> (static_cast<int> (static_cast<float> (sum) * 0.25f));
		}
	    }
	}

	halved.swap (next);
	level = halved.data ();
	stride = width;
	x0 = 0;
	y0 = 0;
    }

    bilinear (level, stride, x0, y0, width, height, out, outStride, to);
}

std::vector<uint8_t> paint (
    const std::vector<uint8_t>& pictureBottomUp, const int pictureWidth, const int pictureHeight, const int windowWidth,
    const int windowHeight, const int mode, const std::array<float, 4>& alignment, const std::array<uint8_t, 3>& fill
) {
    std::vector<uint8_t> window (static_cast<size_t> (4) * windowWidth * windowHeight, 0);

    // WE leaves the background unpainted in cover and stretch (nothing of it shows there)
    for (size_t i = 0; i < window.size (); i += 4) {
	window[i] = fill[0];
	window[i + 1] = fill[1];
	window[i + 2] = fill[2];
	window[i + 3] = 255;
    }

    const Placement p = place (windowWidth, windowHeight, pictureWidth, pictureHeight, mode, alignment);
    const Rect& to = p.destination;

    // a picture that would reach outside the window is not drawn
    if (to.x0 >= 0 && to.y0 >= 0 && to.x1 <= windowWidth && to.y1 <= windowHeight) {
	scale (pictureBottomUp.data (), pictureWidth, p.source, window.data (), windowWidth, to);
    }

    return window;
}

namespace {
    uint32_t readBig (const std::string& data, const size_t at, const int bytes) {
	uint32_t value = 0;

	for (int i = 0; i < bytes; i++) {
	    value = (value << 8) | static_cast<uint8_t> (data[at + i]);
	}

	return value;
    }
}

uint32_t pngFileGamma (const std::string& file) {
    static const std::string signature ("\x89PNG\r\n\x1a\n", 8);

    if (file.compare (0, 8, signature) != 0) {
	return 0;
    }

    uint32_t gamma = 0;

    for (size_t at = 8; at + 8 <= file.size ();) {
	const uint32_t length = readBig (file, at, 4);
	const std::string type = file.substr (at + 4, 4);

	if (type == "IDAT" || type == "IEND") {
	    break;
	}

	// libpng takes an sRGB chunk as gamma 1 / 2.2, which leaves the pixels alone
	if (type == "sRGB") {
	    return 0;
	}

	if (type == "gAMA" && length == 4 && at + 12 <= file.size ()) {
	    gamma = readBig (file, at + 8, 4);
	}

	at += 12 + static_cast<size_t> (length);
    }

    return gamma;
}

void correctGamma (std::vector<uint8_t>& pixels, const uint32_t fileGamma) {
    // libpng 1.6 in fixed point (1.0 = 100000): png_set_gamma (2.2, file gamma), corrected only when
    // png_product2 (file, screen) is off 1 by more than PNG_GAMMA_THRESHOLD (0.05)
    constexpr double screen = 220000.0;

    if (fileGamma == 0) {
	return;
    }

    double product = static_cast<double> (fileGamma) * 1E-5;
    product *= screen;
    product = std::floor (product + .5);

    if (product >= 95000.0 && product <= 105000.0) {
	return;
    }

    double reciprocal = 1E15 / static_cast<double> (fileGamma);
    reciprocal /= screen;
    const double exponent = std::floor (reciprocal + .5) * .00001;
    std::array<uint8_t, 256> table {};

    for (int value = 0; value < 256; value++) {
	table[value] = value > 0 && value < 255
	    ? static_cast<uint8_t> (std::floor (255 * std::pow (value / 255., exponent) + .5))
	    : static_cast<uint8_t> (value);
    }

    for (size_t i = 0; i < pixels.size (); i += 4) {
	pixels[i] = table[pixels[i]];
	pixels[i + 1] = table[pixels[i + 1]];
	pixels[i + 2] = table[pixels[i + 2]];
    }
}
}
