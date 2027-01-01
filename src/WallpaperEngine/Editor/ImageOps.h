#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace WallpaperEngine::Editor::ImageOps {
// The few OpenCV 4.4 operations Wallpaper Engine's resourcecompiler64 runs on masks and pictures, with OpenCV's
// rounding where it decides a mask pixel: its tables for area and linear scaling, the 5x5 chamfer distance, the 8u
// median and morphology with the default border, the midpoint circle
template <typename T> struct Plane {
    int width = 0;
    int height = 0;
    int channels = 1;
    std::vector<T> at;

    Plane () = default;
    Plane (int w, int h, int c = 1, T value = T {}) :
	width (w), height (h), channels (c), at (static_cast<size_t> (w) * h * c, value) { }

    T* row (int y) { return at.data () + static_cast<size_t> (y) * width * channels; }
    [[nodiscard]] const T* row (int y) const { return at.data () + static_cast<size_t> (y) * width * channels; }
    T& operator() (int x, int y, int c = 0) { return row (y)[x * channels + c]; }
    [[nodiscard]] const T& operator() (int x, int y, int c = 0) const { return row (y)[x * channels + c]; }
    [[nodiscard]] bool empty () const { return at.empty (); }
};

using Gray = Plane<uint8_t>;
using Field = Plane<float>;

struct Rect {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
};

// BORDER_REFLECT_101
inline int reflect101 (int at, int size) {
    if (size == 1) {
	return 0;
    }

    while (at < 0 || at >= size) {
	at = at < 0 ? -at : 2 * size - 2 - at;
    }

    return at;
}

// `from` with `by` more pixels on every side, as far as the picture goes
Rect grown (const Rect& from, int by, int width, int height);

Gray resizeArea (const Gray& from, int width, int height);
Field resizeArea (const Field& from, int width, int height);
Plane<uint8_t> resizeLinear (const Plane<uint8_t>& from, int width, int height);
Field resizeLinear (const Field& from, int width, int height);
Plane<uint8_t> resizeCubic (const Plane<uint8_t>& from, int width, int height);
Field resizeCubic (const Field& from, int width, int height);
Gray resizeNearest (const Gray& from, int width, int height);

template <typename T> Plane<T> flipped (const Plane<T>& from);
template <typename T> Plane<T> cut (const Plane<T>& from, const Rect& part);
template <typename T> void paste (Plane<T>& into, const Plane<T>& part, int x, int y);

// DIST_L2 with the 5x5 mask: 0 on zero pixels, the chamfer distance to the nearest zero elsewhere (the outside of the
// image counts as far)
Field distance (const Gray& mask);
// 8-connected components of the non-zero pixels, numbered from 1 in the order their first pixel is met; returns the
// count with the background
int components (const Gray& mask, Plane<int32_t>& labels);

struct PolyEdge {
    int y0 = 0;
    int y1 = 0;
    int64_t x = 0;
    int64_t dx = 0;
    PolyEdge* next = nullptr;
};

// FillEdgeCollection of OpenCV 4.4, x with 16 fraction bits
void fillEdges (Gray& img, std::vector<PolyEdge>& edges, uint8_t colour);

Gray median (const Gray& from, int size);
Gray ellipse (int size);
Gray square (int size);
Gray dilate (const Gray& from, const Gray& kernel);
Gray erode (const Gray& from, const Gray& kernel);
// OpenCV's GaussianBlur with sigma 0 and BORDER_REFLECT_101, on every channel
Plane<uint8_t> gaussian (const Plane<uint8_t>& from, int size);
Field sobel (const Field& from, bool alongX);

Rect bounds (const Gray& mask);
Plane<uint8_t> padReplicate (const Plane<uint8_t>& from, int top, int bottom, int left, int right);
Gray padConstant (const Gray& from, int top, int bottom, int left, int right, uint8_t value);
void fillCircle (Field& into, int cx, int cy, int radius, float value);
float largest (const Field& from, int& x, int& y);
int count (const Gray& mask);
// COLOR_BGR2Lab of an 8 bit picture whose channels are taken in the order given
Plane<uint8_t> lab (const Plane<uint8_t>& from);

uint8_t saturate (float value);

// inpaint (INPAINT_TELEA) of an 8 bit picture with 1 or 3 channels over the non-zero pixels of `mask`, `radius` as
// OpenCV rounds it (1 to 100)
Plane<uint8_t> inpaintTelea (const Plane<uint8_t>& from, const Gray& mask, double radius);

// findContours (RETR_CCOMP, CHAIN_APPROX_SIMPLE) of the non-zero pixels drawn back with drawContours (255, FILLED,
// LINE_AA): the shape with an anti-aliased rim
Gray redrawContoursAA (const Gray& mask);

// distanceTransform (DIST_L2, DIST_LABEL_PIXEL): the 5x5 chamfer distance and, per pixel, the label of the zero pixel
// it came from (zero pixels numbered from 1 in rows from the top)
Field distanceLabelled (const Gray& mask, Plane<int32_t>& labels);
// distanceTransform (DIST_L2, DIST_MASK_3)
Field distance3 (const Gray& mask);
// pyrDown of a float plane, BORDER_REFLECT_101, half size rounded up
Field pyrDown (const Field& from);
// GaussianBlur 5 x 5, sigma 0, BORDER_REPLICATE, of a float plane
Field gaussian5 (const Field& from);
}
