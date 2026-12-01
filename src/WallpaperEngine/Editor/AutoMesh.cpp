#include "AutoMesh.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <limits>
#include <stdexcept>

// Parts of this file are ported from OpenCV 4.4.0 (modules/imgproc: contours.cpp, approx.cpp, geometry.cpp,
// subdivision2d.cpp, shapedescr.cpp, smooth.dispatch.cpp / smooth.simd.hpp), Apache License 2.0, Copyright (C)
// 2000-2020, Intel Corporation, Willow Garage Inc., Itseez Ltd. and the OpenCV contributors, with the data structures
// rewritten and the arithmetic kept the same.

namespace WallpaperEngine::Editor {
namespace AutoMeshParts {
    namespace {
#include "AutoMeshKernels.inc"
    }

    std::vector<uint8_t> gaussianBlur (const std::vector<uint8_t>& source, int width, int height, int n) {
	if (n < 3 || n > 401 || (n & 1) == 0) {
	    throw std::runtime_error ("gaussian blur: the kernel size has to be odd, 3 to 401");
	}

	const int half = n / 2;
	const auto start = static_cast<size_t> ((half - 1) * (half + 2) / 2);
	std::vector<uint32_t> taps (n);

	for (int i = 0; i <= half; i++) {
	    taps[i] = taps[n - 1 - i] = kGaussianHalf[start + i];
	}

	std::vector<uint16_t> rows (static_cast<size_t> (width) * height);

	for (int y = 0; y < height; y++) {
	    const uint8_t* line = source.data () + static_cast<size_t> (y) * width;
	    uint16_t* out = rows.data () + static_cast<size_t> (y) * width;

	    for (int x = 0; x < width; x++) {
		const int from = std::max (0, half - x);
		const int to = std::min (n, width - x + half);
		uint32_t sum = 0;

		for (int i = from; i < to; i++) {
		    sum += taps[i] * line[x + i - half];
		}

		out[x] = static_cast<uint16_t> (sum);
	    }
	}

	std::vector<uint8_t> result (source.size ());
	std::vector<uint32_t> sums (static_cast<size_t> (width));

	for (int y = 0; y < height; y++) {
	    const int from = std::max (0, half - y);
	    const int to = std::min (n, height - y + half);

	    std::ranges::fill (sums, 0u);

	    for (int i = from; i < to; i++) {
		const uint16_t* row = rows.data () + static_cast<size_t> (y + i - half) * width;
		const uint32_t tap = taps[i];

		for (int x = 0; x < width; x++) {
		    sums[x] += tap * row[x];
		}
	    }

	    uint8_t* out = result.data () + static_cast<size_t> (y) * width;

	    for (int x = 0; x < width; x++) {
		out[x] = static_cast<uint8_t> (std::min<uint32_t> ((sums[x] + 0x8000u) >> 16, 255u));
	    }
	}

	return result;
    }

    namespace {
	const int codeDeltaX[8] = { 1, 1, 0, -1, -1, -1, 0, 1 };
	const int codeDeltaY[8] = { 0, -1, -1, -1, 0, 1, 1, 1 };

	struct Chain {
	    Point origin;
	    std::vector<int> codes;
	};

	// the passes of OpenCV's TC89 approximation over the chain code, each one a method
	class ChainApproximator {
	public:
	    explicit ChainApproximator (const Chain& chain) :
		chain (chain), len (static_cast<int> (chain.codes.size ())), array (static_cast<size_t> (len) + 8) { }

	    std::vector<Point> run () {
		linkCurvePoints ();
		measureSupport ();
		suppressNonMaxima ();
		dropShortRegions ();
		if (!joinSurvivors ()) {
		    mergeRuns ();
		}

		return collect ();
	    }

	private:
	    struct PtInfo {
		Point pt;
		int k = 0;
		int s = 0;
		int next = -1;
	    };

	    const Chain& chain;
	    const int len;
	    std::vector<PtInfo> array;
	    PtInfo temp;

	    int& next (int index) { return index == -2 ? temp.next : array[index].next; }

	    void linkCurvePoints () {
		static const int absDiff[] = { 1, 2, 3, 4, 3, 2, 1, 0, 1, 2, 3, 4, 3, 2, 1 };
		const int count = len;
		int current = -2; // -2 is `temp`
		Point pt = chain.origin;

		for (int i = 0; i < count; i++) {
		    const int previousCode = i == 0 ? chain.codes[count - 1] : chain.codes[i - 1];
		    const int code = chain.codes[i];
		    const Point here = pt;

		    pt.x += codeDeltaX[code];
		    pt.y += codeDeltaY[code];

		    const int s = absDiff[code - previousCode + 7];

		    if (s != 0) {
			next (current) = i;
			current = i;
		    }

		    array[i].s = s;
		    array[i].pt = here;
		}

		next (current) = -1;
	    }

	    void measureSupport () {
		int current = temp.next;

		do {
		    int k, l = 0, dNum = 0;
		    const int i = current;
		    const Point pt0 = array[i].pt;

		    for (k = 1;; k++) {
			int i1 = i - k;
			i1 += i1 < 0 ? len : 0;
			int i2 = i + k;
			i2 -= i2 >= len ? len : 0;

			const int dx = array[i2].pt.x - array[i1].pt.x;
			const int dy = array[i2].pt.y - array[i1].pt.y;
			const int lk = dx * dx + dy * dy;
			const int dkNum = (pt0.x - array[i1].pt.x) * dy - (pt0.y - array[i1].pt.y) * dx;
			const auto f = static_cast<float> (
			    (static_cast<double> (dNum) * lk) - (static_cast<double> (dkNum) * l)
			);
			int32_t bits;

			std::memcpy (&bits, &f, sizeof (bits));

			if (k > 1 && (l >= lk || ((dNum > 0 && bits <= 0) || (dNum < 0 && bits >= 0)))) {
			    break;
			}

			dNum = dkNum;
			l = lk;
		    }

		    array[current].k = --k;
		    current = array[current].next;
		} while (current != -1);
	    }

	    void suppressNonMaxima () {
		int previous = -2;
		int current = temp.next;

		do {
		    const int k2 = array[current].k >> 1;
		    const int s = array[current].s;
		    const int i = current;
		    int j;

		    for (j = 1; j <= k2; j++) {
			int i2 = i - j;
			i2 += i2 < 0 ? len : 0;

			if (array[i2].s > s) {
			    break;
			}

			i2 = i + j;
			i2 -= i2 >= len ? len : 0;

			if (array[i2].s > s) {
			    break;
			}
		    }

		    if (j <= k2) {
			next (previous) = array[current].next;
			array[current].s = 0;
		    } else {
			previous = current;
		    }

		    current = array[current].next;
		} while (current != -1);
	    }

	    void dropShortRegions () {
		int current = temp.next;
		int previous = -2;

		do {
		    if (array[current].k == 1) {
			const int s = array[current].s;
			const int i = current;
			int i1 = i - 1;
			i1 += i1 < 0 ? len : 0;
			int i2 = i + 1;
			i2 -= i2 >= len ? len : 0;

			if (s <= array[i1].s || s <= array[i2].s) {
			    next (previous) = array[current].next;
			    array[current].s = 0;
			} else {
			    previous = current;
			}
		    } else {
			previous = current;
		    }

		    current = array[current].next;
		} while (current != -1);
	    }

	    bool joinSurvivors () {
		bool allSurvived = false;

		if (array[0].s != 0 && array[len - 1].s != 0) {
		    int i1, i2;

		    for (i1 = 1; i1 < len && array[i1].s != 0; i1++) {
			array[i1 - 1].s = 0;
		    }

		    if (i1 == len) {
			allSurvived = true;
		    } else {
			i1--;

			for (i2 = len - 2; i2 > 0 && array[i2].s != 0; i2--) {
			    array[i2].next = -1;
			    array[i2 + 1].s = 0;
			}

			i2++;

			if (i1 == 0 && i2 == len - 1) {
			    i1 = array[0].next;
			    array[len] = array[0];
			    array[len].next = -1;
			    array[len - 1].next = len;
			}

			temp.next = i1;
		    }
		}

		return allSurvived;
	    }

	    void mergeRuns () {
		int current = temp.next;
		int first = -2;
		int previous = -2;
		int run = 1;

		do {
		    if (array[current].next == -1 || array[current].next - current != 1) {
			if (run >= 2) {
			    if (run == 2) {
				const int s1 = previous == -2 ? temp.s : array[previous].s;
				const int s2 = array[current].s;
				const int k1 = previous == -2 ? temp.k : array[previous].k;

				if (s1 > s2 || (s1 == s2 && k1 <= array[current].k)) {
				    next (previous) = array[current].next;
				} else {
				    next (first) = current;
				}
			    } else {
				array[next (first)].next = current;
			    }
			}

			first = current;
			run = 1;
		    } else {
			run++;
		    }

		    previous = current;
		    current = array[current].next;
		} while (current != -1);
	    }

	    std::vector<Point> collect () {
		std::vector<Point> points;
		int current = temp.next;

		do {
		    points.push_back (array[current].pt);
		    current = array[current].next;
		} while (current != -1);

		return points;
	    }
	};

	// icvApproximateChainTC89 with method CV_CHAIN_APPROX_TC89_L1
	std::vector<Point> approximateChain (const Chain& chain) {
	    if (chain.codes.empty ()) {
		return { chain.origin };
	    }

	    return ChainApproximator (chain).run ();
	}

	struct ContourInfo {
	    int next = -1;
	    int parent = -1;
	    int node = -1;
	    bool isHole = false;
	    Point origin;
	    Rect rect;
	};

	struct Node {
	    std::vector<Point> points;
	    int hNext = -1, hPrevious = -1, vNext = -1, vPrevious = -1;
	};

	// the eight neighbours as index offsets in the order the contour tracer turns through them, twice so a turn
	// never wraps
	void neighbourDeltas (int step, int (&deltas)[16]) {
	    deltas[0] = 1;
	    deltas[1] = -step + 1;
	    deltas[2] = -step;
	    deltas[3] = -step - 1;
	    deltas[4] = -1;
	    deltas[5] = step - 1;
	    deltas[6] = step;
	    deltas[7] = step + 1;
	    std::memcpy (deltas + 8, deltas, 8 * sizeof (deltas[0]));
	}

	// icvFetchContour / icvFetchContourEx for the chain code method: follows the border from `start` (an index into
	// the image), marks it with nbd and returns the chain, the contour's rectangle in image coordinates
	Chain fetchContour (
	    std::vector<int8_t>& image, int step, int start, Point origin, bool isHole, int nbd, Rect* rectOut
	) {
	    int deltas[16];

	    neighbourDeltas (step, deltas);

	    Chain chain;
	    Point pt = origin;
	    int x0 = pt.x, y0 = pt.y, x1 = pt.x, y1 = pt.y;
	    const int i0 = start;
	    int i1, i3, i4 = 0;
	    int previousS = -1, s, sEnd;

	    chain.origin = origin;
	    sEnd = s = isHole ? 0 : 4;

	    do {
		s = (s - 1) & 7;
		i1 = i0 + deltas[s];
	    } while (image[i1] == 0 && s != sEnd);

	    if (s == sEnd) {
		image[i0] = static_cast<int8_t> (nbd | 0x80);
	    } else {
		i3 = i0;
		previousS = s ^ 4;

		for (;;) {
		    sEnd = s;
		    s = std::min (s, 15);

		    while (s < 15) {
			i4 = i3 + deltas[++s];

			if (image[i4] != 0) {
			    break;
			}
		    }

		    s &= 7;

		    if (static_cast<unsigned> (s - 1) < static_cast<unsigned> (sEnd)) {
			image[i3] = static_cast<int8_t> (nbd | 0x80);
		    } else if (image[i3] == 1) {
			image[i3] = static_cast<int8_t> (nbd);
		    }

		    chain.codes.push_back (s);

		    if (s != previousS) {
			if (pt.x < x0) {
			    x0 = pt.x;
			} else if (pt.x > x1) {
			    x1 = pt.x;
			}

			if (pt.y < y0) {
			    y0 = pt.y;
			} else if (pt.y > y1) {
			    y1 = pt.y;
			}
		    }

		    previousS = s;
		    pt.x += codeDeltaX[s];
		    pt.y += codeDeltaY[s];

		    if (i4 == i0 && i3 == i1) {
			break;
		    }

		    i3 = i4;
		    s = (s + 4) & 7;
		}
	    }

	    if (rectOut != nullptr) {
		rectOut->x = x0;
		rectOut->y = y0;
		rectOut->width = x1 - (x0 - 1);
		rectOut->height = y1 - (y0 - 1);
	    }

	    return chain;
	}

	// icvTraceContour: does the border starting at `start` run through `stop`
	bool traceContour (const std::vector<int8_t>& image, int step, int start, int stop, bool isHole) {
	    int deltas[16];

	    neighbourDeltas (step, deltas);

	    const int i0 = start;
	    int i1, i3, i4 = 0, s, sEnd;

	    sEnd = s = isHole ? 0 : 4;

	    do {
		s = (s - 1) & 7;
		i1 = i0 + deltas[s];
	    } while (image[i1] == 0 && s != sEnd);

	    i3 = i0;

	    if (s != sEnd) {
		for (;;) {
		    s = std::min (s, 15);

		    while (s < 15) {
			i4 = i3 + deltas[++s];

			if (image[i4] != 0) {
			    break;
			}
		    }

		    if (i3 == stop || (i4 == i0 && i3 == i1)) {
			break;
		    }

		    i3 = i4;
		    s = (s + 4) & 7;
		}
	    }

	    return i3 == stop;
	}
    }

    // cv::findContours (the chain code method with the TC89 L1 approximation): scans the padded image for borders,
    // follows each one, hangs it into the tree of contours
    class ContourFinder {
    public:
	ContourFinder (const std::vector<uint8_t>& mask, int width, int height, bool holes) :
	    // cv::findContours pads the image by one pixel and shifts the points back
	    paddedWidth (width + 2), paddedHeight (height + 2), step (paddedWidth), mode (holes ? 2 : 0),
	    imgWidth (paddedWidth - 1), imgHeight (paddedHeight - 1),
	    image (static_cast<size_t> (paddedWidth) * paddedHeight, 0), table (128, -1), nodes (1) {
	    for (int y = 0; y < height; y++) {
		for (int x = 0; x < width; x++) {
		    image[(static_cast<size_t> (y) + 1) * step + x + 1]
			= mask[static_cast<size_t> (y) * width + x] != 0 ? 1 : 0;
		}
	    }

	    infos.push_back ({});
	    infos[0].isHole = true;
	    infos[0].node = 0;
	    infos[0].rect = { 0, 0, paddedWidth, paddedHeight };
	}

	std::vector<Contour> run () {
	    scan ();

	    return treeOrder ();
	}

    private:
	const int paddedWidth;
	const int paddedHeight;
	const int step;
	const int mode;
	const int imgWidth;
	const int imgHeight;
	const Point offset { -1, -1 };
	std::vector<int8_t> image;
	std::deque<ContourInfo> infos;
	std::vector<int> table;
	std::vector<Node> nodes;
	Point lnbd { 0, 1 };
	int nbd = 2;
	int prev = 0;

	void scan () {
	    int y = 1, x = 1;

	    prev = image[static_cast<size_t> (y) * step + x - 1];

	    for (; y < imgHeight; y++) {
		for (; x < imgWidth; x++) {
		    int p = 0;

		    for (; x < imgWidth && (p = image[static_cast<size_t> (y) * step + x]) == prev; x++) { }

		    if (x >= imgWidth) {
			break;
		    }

		    if (!startsBorder (x, y, p)) {
			prev = p;

			if ((prev & -2) != 0) {
			    lnbd.x = x;
			}
		    }
		}

		lnbd.x = 0;
		lnbd.y = y + 1;
		x = 1;
		prev = 0;
	    }
	}

	// whether a border starts at the pixel (an outer one on a step up, a hole on a step down); if so it is followed
	// and added, and the scan goes on with the value the tracing left in the pixel
	bool startsBorder (int x, int y, int p) {
	    bool resume = false;
	    int isHole = 0;

	    if (!(prev == 0 && p == 1)) {
		if (p != 0 || prev < 1) {
		    resume = true;
		} else {
		    if ((prev & -2) != 0) {
			lnbd.x = x - 1;
		    }

		    isHole = 1;
		}
	    }

	    if (!resume && mode == 0 && (isHole != 0 || image[static_cast<size_t> (lnbd.y) * step + lnbd.x] > 0)) {
		resume = true;
	    }

	    if (resume) {
		return false;
	    }

	    const Point origin { x - isHole, y };
	    int parent = 0;

	    if (!(mode <= 1 || (isHole == 0 && mode == 2) || lnbd.x <= 0)) {
		parent = findParent (y, isHole);
	    }

	    lnbd.x = x - isHole;
	    addContour (x, y, isHole, origin, parent);
	    prev = image[static_cast<size_t> (y) * step + x];

	    return true;
	}

	// the contour that encloses the one starting here: the last one around the left neighbour that is not itself
	// around a later one
	int findParent (int y, int isHole) {
	    const int lval = static_cast<int> (image[static_cast<size_t> (lnbd.y) * step + lnbd.x]) & 0x7f;
	    int cur = table[lval];
	    int parent = -1;

	    while (cur >= 0) {
		const Rect& r = infos[cur].rect;

		if (static_cast<unsigned> (lnbd.x - r.x) < static_cast<unsigned> (r.width)
		    && static_cast<unsigned> (lnbd.y - r.y) < static_cast<unsigned> (r.height)) {
		    if (parent >= 0) {
			const ContourInfo& par = infos[parent];

			if (traceContour (
				image, step, par.origin.y * step + par.origin.x, y * step + lnbd.x, par.isHole
			    )) {
			    break;
			}
		    }

		    parent = cur;
		}

		cur = infos[cur].next;
	    }

	    if (parent < 0) {
		throw std::runtime_error ("findContours: a contour without a parent");
	    }

	    if ((infos[parent].isHole ? 1 : 0) == isHole) {
		parent = infos[parent].parent;

		if (parent < 0) {
		    parent = 0;
		}
	    }

	    return parent;
	}

	void addContour (int x, int y, int isHole, const Point& origin, int parent) {
	    ContourInfo info;
	    Rect rect;
	    Chain chain;
	    int self;

	    if (mode <= 1) {
		chain = fetchContour (
		    image, step, y * step + x - isHole, { origin.x + offset.x, origin.y + offset.y }, isHole != 0, 2,
		    nullptr
		);
		self = -1;
	    } else {
		const int lval = nbd;

		nbd = (nbd + 1) & 127;
		nbd += nbd == 0 ? 3 : 0;
		chain = fetchContour (
		    image, step, y * step + x - isHole, { origin.x + offset.x, origin.y + offset.y }, isHole != 0, lval,
		    &rect
		);
		rect.x -= offset.x;
		rect.y -= offset.y;
		info.rect = rect;
		info.next = table[lval];
		infos.push_back (info);
		self = static_cast<int> (infos.size ()) - 1;
		table[lval] = self;
	    }

	    const int node = static_cast<int> (nodes.size ());

	    nodes.emplace_back ();
	    nodes[node].points = approximateChain (chain);

	    const int parentNode = infos[parent].node;

	    // cvInsertNodeIntoTree at the head of the parent's children
	    nodes[node].vPrevious = parentNode != 0 ? parentNode : -1;
	    nodes[node].hNext = nodes[parentNode].vNext;

	    if (nodes[parentNode].vNext >= 0) {
		nodes[nodes[parentNode].vNext].hPrevious = node;
	    }

	    nodes[parentNode].vNext = node;

	    if (self >= 0) {
		infos[self].isHole = isHole != 0;
		infos[self].node = node;
		infos[self].origin = origin;
		infos[self].parent = parent;
	    }
	}

	// the tree in the order of cvTreeToNodeSeq (depth first, children before the next sibling)
	[[nodiscard]] std::vector<Contour> treeOrder () const {
	    std::vector<int> order;
	    std::vector<int> index (nodes.size (), -1);
	    int node = nodes[0].vNext;
	    int level = 0;

	    while (node >= 0) {
		index[node] = static_cast<int> (order.size ());
		order.push_back (node);

		if (nodes[node].vNext >= 0) {
		    node = nodes[node].vNext;
		    level++;
		} else {
		    while (nodes[node].hNext < 0) {
			node = nodes[node].vPrevious;

			if (--level < 0 || node < 0) {
			    node = -1;
			    break;
			}
		    }

		    node = node >= 0 ? nodes[node].hNext : -1;
		}
	    }

	    std::vector<Contour> result (order.size ());

	    for (size_t i = 0; i < order.size (); i++) {
		const Node& source = nodes[order[i]];
		Contour& out = result[i];

		out.points = source.points;
		out.next = source.hNext >= 0 ? index[source.hNext] : -1;
		out.previous = source.hPrevious >= 0 ? index[source.hPrevious] : -1;
		out.child = source.vNext >= 0 ? index[source.vNext] : -1;
		out.parent = source.vPrevious >= 0 ? index[source.vPrevious] : -1;
	    }

	    return result;
	}
    };

    std::vector<Contour> findContours (const std::vector<uint8_t>& mask, int width, int height, bool holes) {
	return ContourFinder (mask, width, height, holes).run ();
    }

    // -------------------------------------------------------------------------------------------------------------------------------
    // approxPolyDP (Ramer-Douglas-Peucker), closed int contours
    // -------------------------------------------------------------------------------------------------------------------------------
    std::vector<Point> approxPolyDP (const std::vector<Point>& curve, double epsilon) {
	const int count0 = static_cast<int> (curve.size ());

	if (count0 == 0) {
	    return {};
	}

	struct Range {
	    int start, end;
	};

	std::vector<Point> destination (count0);
	std::vector<Range> stack;
	const Point* src = curve.data ();
	Point* dst = destination.data ();
	int initIterations = 3;
	Range slice { 0, 0 }, rightSlice { 0, 0 };
	Point startPoint { -1000000, -1000000 }, endPoint { 0, 0 }, pt { 0, 0 };
	int i = 0, j, pos = 0, writePos, count = count0, newCount = 0;
	bool leEps = false;
	double eps = epsilon * epsilon;

	const auto readPoint = [&] (Point& out, int& at) {
	    out = src[at];

	    if (++at >= count) {
		at = 0;
	    }
	};

	(void)initIterations;

	// 1. the two farthest points, approximately
	rightSlice.start = 0;

	for (i = 0; i < 3; i++) {
	    double dist, maxDist = 0;

	    pos = (pos + rightSlice.start) % count;
	    readPoint (startPoint, pos);

	    for (j = 1; j < count; j++) {
		readPoint (pt, pos);

		const double dx = pt.x - startPoint.x;
		const double dy = pt.y - startPoint.y;

		dist = dx * dx + dy * dy;

		if (dist > maxDist) {
		    maxDist = dist;
		    rightSlice.start = j;
		}
	    }

	    leEps = maxDist <= eps;
	}

	// 2. the stack
	if (!leEps) {
	    rightSlice.end = slice.start = pos % count;
	    slice.end = rightSlice.start = (rightSlice.start + slice.start) % count;
	    stack.push_back (rightSlice);
	    stack.push_back (slice);
	} else {
	    dst[newCount++] = startPoint;
	}

	// 3. the recursive part
	while (!stack.empty ()) {
	    slice = stack.back ();
	    stack.pop_back ();
	    endPoint = src[slice.end];
	    pos = slice.start;
	    readPoint (startPoint, pos);

	    if (pos != slice.end) {
		double maxDist = 0;
		const double dx = endPoint.x - startPoint.x;
		const double dy = endPoint.y - startPoint.y;

		while (pos != slice.end) {
		    readPoint (pt, pos);

		    const double dist = std::fabs ((pt.y - startPoint.y) * dx - (pt.x - startPoint.x) * dy);

		    if (dist > maxDist) {
			maxDist = dist;
			rightSlice.start = (pos + count - 1) % count;
		    }
		}

		leEps = maxDist * maxDist <= eps * (dx * dx + dy * dy);
	    } else {
		leEps = true;
		startPoint = src[slice.start];
	    }

	    if (leEps) {
		dst[newCount++] = startPoint;
	    } else {
		rightSlice.end = slice.end;
		slice.end = rightSlice.start;
		stack.push_back (rightSlice);
		stack.push_back (slice);
	    }
	}

	// the clean up of points on straight lines
	count = newCount;
	pos = count - 1;

	const auto readDestination = [&] (Point& out, int& at) {
	    out = dst[at];

	    if (++at >= count) {
		at = 0;
	    }
	};

	readDestination (startPoint, pos);
	writePos = pos;
	readDestination (pt, pos);

	for (i = 0; i < count && newCount > 2; i++) {
	    readDestination (endPoint, pos);

	    const double dx = endPoint.x - startPoint.x;
	    const double dy = endPoint.y - startPoint.y;
	    const double dist = std::fabs ((pt.x - startPoint.x) * dy - (pt.y - startPoint.y) * dx);
	    const double successive = static_cast<double> (pt.x - startPoint.x) * (endPoint.x - pt.x)
		+ static_cast<double> (pt.y - startPoint.y) * (endPoint.y - pt.y);

	    if (dist * dist <= 0.5 * eps * (dx * dx + dy * dy) && dx != 0 && dy != 0 && successive >= 0) {
		newCount--;
		dst[writePos] = startPoint = endPoint;

		if (++writePos >= count) {
		    writePos = 0;
		}

		readDestination (pt, pos);
		i++;
		continue;
	    }

	    dst[writePos] = startPoint = pt;

	    if (++writePos >= count) {
		writePos = 0;
	    }

	    pt = endPoint;
	}

	destination.resize (newCount);

	return destination;
    }

    // -------------------------------------------------------------------------------------------------------------------------------
    // pointPolygonTest for a float contour without the distance
    // -------------------------------------------------------------------------------------------------------------------------------
    double pointPolygonTest (const std::vector<PointF>& contour, PointF pt) {
	const int total = static_cast<int> (contour.size ());
	int counter = 0;

	if (total == 0) {
	    return -1;
	}

	PointF v0, v = contour[total - 1];

	for (int i = 0; i < total; i++) {
	    v0 = v;
	    v = contour[i];

	    if ((v0.y <= pt.y && v.y <= pt.y) || (v0.y > pt.y && v.y > pt.y) || (v0.x < pt.x && v.x < pt.x)) {
		if (pt.y == v.y
		    && (pt.x == v.x
			|| (pt.y == v0.y && ((v0.x <= pt.x && pt.x <= v.x) || (v.x <= pt.x && pt.x <= v0.x))))) {
		    return 0;
		}

		continue;
	    }

	    double dist
		= static_cast<double> (pt.y - v0.y) * (v.x - v0.x) - static_cast<double> (pt.x - v0.x) * (v.y - v0.y);

	    if (dist == 0) {
		return 0;
	    }

	    if (v.y < v0.y) {
		dist = -dist;
	    }

	    counter += dist > 0;
	}

	return counter % 2 == 0 ? -1 : 1;
    }

    Rect boundingRect (const std::vector<PointF>& points) {
	if (points.empty ()) {
	    return {};
	}

	float minX = points[0].x, maxX = points[0].x, minY = points[0].y, maxY = points[0].y;

	for (const PointF& p : points) {
	    minX = std::min (minX, p.x);
	    maxX = std::max (maxX, p.x);
	    minY = std::min (minY, p.y);
	    maxY = std::max (maxY, p.y);
	}

	const int xmin = static_cast<int> (std::floor (minX)), ymin = static_cast<int> (std::floor (minY));
	const int xmax = static_cast<int> (std::floor (maxX)), ymax = static_cast<int> (std::floor (maxY));

	return { xmin, ymin, xmax - xmin + 1, ymax - ymin + 1 };
    }

    // -------------------------------------------------------------------------------------------------------------------------------
    // Subdiv2D
    // -------------------------------------------------------------------------------------------------------------------------------
    namespace {
	enum {
	    NEXT_AROUND_ORG = 0x00,
	    NEXT_AROUND_DST = 0x22,
	    PREV_AROUND_ORG = 0x11,
	    PREV_AROUND_DST = 0x33,
	    NEXT_AROUND_LEFT = 0x13,
	    NEXT_AROUND_RIGHT = 0x31,
	    PREV_AROUND_LEFT = 0x20,
	    PREV_AROUND_RIGHT = 0x02
	};
	enum { PTLOC_ERROR = -2, PTLOC_OUTSIDE_RECT = -1, PTLOC_INSIDE = 0, PTLOC_VERTEX = 1, PTLOC_ON_EDGE = 2 };

	double triangleArea (PointF a, PointF b, PointF c) {
	    return (static_cast<double> (b.x) - a.x) * (static_cast<double> (c.y) - a.y)
		- (static_cast<double> (b.y) - a.y) * (static_cast<double> (c.x) - a.x);
	}

	int isPtInCircle3 (PointF pt, PointF a, PointF b, PointF c) {
	    const double eps = FLT_EPSILON * 0.125;
	    double val = (static_cast<double> (a.x) * a.x + static_cast<double> (a.y) * a.y) * triangleArea (b, c, pt);

	    val -= (static_cast<double> (b.x) * b.x + static_cast<double> (b.y) * b.y) * triangleArea (a, c, pt);
	    val += (static_cast<double> (c.x) * c.x + static_cast<double> (c.y) * c.y) * triangleArea (a, b, pt);
	    val -= (static_cast<double> (pt.x) * pt.x + static_cast<double> (pt.y) * pt.y) * triangleArea (a, b, c);

	    return val > eps ? 1 : val < -eps ? -1 : 0;
	}
    }

    int Subdiv::nextEdge (int edge) const { return quadEdges[edge >> 2].next[edge & 3]; }

    int Subdiv::rotateEdge (int edge, int rotate) { return (edge & ~3) + ((edge + rotate) & 3); }

    int Subdiv::symEdge (int edge) { return edge ^ 2; }

    int Subdiv::getEdge (int edge, int nextEdgeType) const {
	edge = quadEdges[edge >> 2].next[(edge + nextEdgeType) & 3];

	return (edge & ~3) + ((edge + (nextEdgeType >> 4)) & 3);
    }

    int Subdiv::edgeOrg (int edge, PointF* point) const {
	const int vertex = quadEdges[edge >> 2].point[edge & 3];

	if (point != nullptr) {
	    *point = vertices[vertex].point;
	}

	return vertex;
    }

    int Subdiv::edgeDst (int edge, PointF* point) const {
	const int vertex = quadEdges[edge >> 2].point[(edge + 2) & 3];

	if (point != nullptr) {
	    *point = vertices[vertex].point;
	}

	return vertex;
    }

    void Subdiv::splice (int edgeA, int edgeB) {
	int& aNext = quadEdges[edgeA >> 2].next[edgeA & 3];
	int& bNext = quadEdges[edgeB >> 2].next[edgeB & 3];
	const int aRot = rotateEdge (aNext, 1);
	const int bRot = rotateEdge (bNext, 1);
	int& aRotNext = quadEdges[aRot >> 2].next[aRot & 3];
	int& bRotNext = quadEdges[bRot >> 2].next[bRot & 3];

	std::swap (aNext, bNext);
	std::swap (aRotNext, bRotNext);
    }

    void Subdiv::setEdgePoints (int edge, int org, int dst) {
	quadEdges[edge >> 2].point[edge & 3] = org;
	quadEdges[edge >> 2].point[(edge + 2) & 3] = dst;
	vertices[org].firstEdge = edge;
	vertices[dst].firstEdge = edge ^ 2;
    }

    int Subdiv::connectEdges (int edgeA, int edgeB) {
	const int edge = newEdge ();

	splice (edge, getEdge (edgeA, NEXT_AROUND_LEFT));
	splice (symEdge (edge), edgeB);
	setEdgePoints (edge, edgeDst (edgeA), edgeOrg (edgeB));

	return edge;
    }

    void Subdiv::swapEdges (int edge) {
	const int sedge = symEdge (edge);
	const int a = getEdge (edge, PREV_AROUND_ORG);
	const int b = getEdge (sedge, PREV_AROUND_ORG);

	splice (edge, a);
	splice (sedge, b);
	setEdgePoints (edge, edgeDst (a), edgeDst (b));
	splice (edge, getEdge (a, NEXT_AROUND_LEFT));
	splice (sedge, getEdge (b, NEXT_AROUND_LEFT));
    }

    int Subdiv::isRightOf (PointF pt, int edge) const {
	PointF org, dst;

	edgeOrg (edge, &org);
	edgeDst (edge, &dst);

	const double cwArea = triangleArea (pt, dst, org);

	return (cwArea > 0) - (cwArea < 0);
    }

    int Subdiv::newEdge () {
	if (freeQuadEdge <= 0) {
	    quadEdges.emplace_back ();
	    freeQuadEdge = static_cast<int> (quadEdges.size () - 1);
	}

	const int edge = freeQuadEdge * 4;

	freeQuadEdge = quadEdges[edge >> 2].next[1];

	QuadEdge fresh;

	fresh.next[0] = edge;
	fresh.next[1] = edge + 3;
	fresh.next[2] = edge + 2;
	fresh.next[3] = edge + 1;
	quadEdges[edge >> 2] = fresh;

	return edge;
    }

    void Subdiv::deleteEdge (int edge) {
	splice (edge, getEdge (edge, PREV_AROUND_ORG));

	const int sedge = symEdge (edge);

	splice (sedge, getEdge (sedge, PREV_AROUND_ORG));

	edge >>= 2;
	quadEdges[edge].next[0] = 0;
	quadEdges[edge].next[1] = freeQuadEdge;
	freeQuadEdge = edge;
    }

    int Subdiv::newPoint (PointF pt, bool isVirtual, int firstEdge) {
	if (freePoint == 0) {
	    vertices.emplace_back ();
	    freePoint = static_cast<int> (vertices.size () - 1);
	}

	const int index = freePoint;

	freePoint = vertices[index].firstEdge;
	vertices[index].firstEdge = firstEdge;
	vertices[index].type = static_cast<int> (isVirtual);
	vertices[index].point = pt;

	return index;
    }

    Subdiv::Subdiv (Rect rect) {
	const float bigCoord = 3.f * static_cast<float> (std::max (rect.width, rect.height));
	const auto rx = static_cast<float> (rect.x);
	const auto ry = static_cast<float> (rect.y);

	topLeft = { rx, ry };
	bottomRight = { rx + rect.width, ry + rect.height };

	const PointF ppA { rx + bigCoord, ry };
	const PointF ppB { rx, ry + bigCoord };
	const PointF ppC { rx - bigCoord, ry - bigCoord };

	vertices.emplace_back ();
	quadEdges.emplace_back ();

	freeQuadEdge = 0;
	freePoint = 0;

	const int pA = newPoint (ppA, false);
	const int pB = newPoint (ppB, false);
	const int pC = newPoint (ppC, false);
	const int edgeAB = newEdge ();
	const int edgeBC = newEdge ();
	const int edgeCA = newEdge ();

	setEdgePoints (edgeAB, pA, pB);
	setEdgePoints (edgeBC, pB, pC);
	setEdgePoints (edgeCA, pC, pA);
	splice (edgeAB, symEdge (edgeCA));
	splice (edgeBC, symEdge (edgeAB));
	splice (edgeCA, symEdge (edgeBC));

	recentEdge = edgeAB;
    }

    int Subdiv::locate (PointF pt, int& outEdge, int& outVertex) {
	int vertex = 0;
	const int maxEdges = static_cast<int> (quadEdges.size () * 4);

	if (quadEdges.size () < 4) {
	    throw std::runtime_error ("Subdiv2D: the subdivision is empty");
	}

	if (pt.x < topLeft.x || pt.y < topLeft.y || pt.x >= bottomRight.x || pt.y >= bottomRight.y) {
	    throw std::runtime_error ("Subdiv2D: a point outside the rectangle");
	}

	int edge = recentEdge;
	int location = PTLOC_ERROR;
	int rightOfCurr = isRightOf (pt, edge);

	if (rightOfCurr > 0) {
	    edge = symEdge (edge);
	    rightOfCurr = -rightOfCurr;
	}

	for (int i = 0; i < maxEdges; i++) {
	    const int onextEdge = nextEdge (edge);
	    const int dprevEdge = getEdge (edge, PREV_AROUND_DST);
	    const int rightOfOnext = isRightOf (pt, onextEdge);
	    const int rightOfDprev = isRightOf (pt, dprevEdge);

	    if (rightOfDprev > 0) {
		if (rightOfOnext > 0 || (rightOfOnext == 0 && rightOfCurr == 0)) {
		    location = PTLOC_INSIDE;
		    break;
		} else {
		    rightOfCurr = rightOfOnext;
		    edge = onextEdge;
		}
	    } else {
		if (rightOfOnext > 0) {
		    if (rightOfDprev == 0 && rightOfCurr == 0) {
			location = PTLOC_INSIDE;
			break;
		    } else {
			rightOfCurr = rightOfDprev;
			edge = dprevEdge;
		    }
		} else if (rightOfCurr == 0 && isRightOf (vertices[edgeDst (onextEdge)].point, edge) >= 0) {
		    edge = symEdge (edge);
		} else {
		    rightOfCurr = rightOfOnext;
		    edge = onextEdge;
		}
	    }
	}

	recentEdge = edge;

	if (location == PTLOC_INSIDE) {
	    PointF orgPt, dstPt;

	    edgeOrg (edge, &orgPt);
	    edgeDst (edge, &dstPt);

	    double t1 = std::fabs (pt.x - orgPt.x);

	    t1 += std::fabs (pt.y - orgPt.y);

	    double t2 = std::fabs (pt.x - dstPt.x);

	    t2 += std::fabs (pt.y - dstPt.y);

	    double t3 = std::fabs (orgPt.x - dstPt.x);

	    t3 += std::fabs (orgPt.y - dstPt.y);

	    if (t1 < FLT_EPSILON) {
		location = PTLOC_VERTEX;
		vertex = edgeOrg (edge);
		edge = 0;
	    } else if (t2 < FLT_EPSILON) {
		location = PTLOC_VERTEX;
		vertex = edgeDst (edge);
		edge = 0;
	    } else if ((t1 < t3 || t2 < t3) && std::fabs (triangleArea (pt, orgPt, dstPt)) < FLT_EPSILON) {
		location = PTLOC_ON_EDGE;
		vertex = 0;
	    }
	}

	if (location == PTLOC_ERROR) {
	    edge = 0;
	    vertex = 0;
	}

	outEdge = edge;
	outVertex = vertex;

	return location;
    }

    int Subdiv::insert (PointF pt) {
	int currPoint = 0, currEdge = 0, deletedEdge = 0;
	const int location = locate (pt, currEdge, currPoint);

	if (location == PTLOC_ERROR) {
	    throw std::runtime_error ("Subdiv2D: a point that cannot be located");
	}

	if (location == PTLOC_VERTEX) {
	    return currPoint;
	}

	if (location == PTLOC_ON_EDGE) {
	    deletedEdge = currEdge;
	    recentEdge = currEdge = getEdge (currEdge, PREV_AROUND_ORG);
	    deleteEdge (deletedEdge);
	}

	currPoint = newPoint (pt, false);

	int baseEdge = newEdge ();
	const int firstPoint = edgeOrg (currEdge);

	setEdgePoints (baseEdge, firstPoint, currPoint);
	splice (baseEdge, currEdge);

	do {
	    baseEdge = connectEdges (currEdge, symEdge (baseEdge));
	    currEdge = getEdge (baseEdge, PREV_AROUND_ORG);
	} while (edgeDst (currEdge) != firstPoint);

	currEdge = getEdge (baseEdge, PREV_AROUND_ORG);

	const int maxEdges = static_cast<int> (quadEdges.size () * 4);

	for (int i = 0; i < maxEdges; i++) {
	    const int tempEdge = getEdge (currEdge, PREV_AROUND_ORG);
	    const int tempDst = edgeDst (tempEdge);
	    const int currOrg = edgeOrg (currEdge);
	    const int currDst = edgeDst (currEdge);

	    if (isRightOf (vertices[tempDst].point, currEdge) > 0
		&& isPtInCircle3 (
		       vertices[currOrg].point, vertices[tempDst].point, vertices[currDst].point,
		       vertices[currPoint].point
		   ) < 0) {
		swapEdges (currEdge);
		currEdge = getEdge (currEdge, PREV_AROUND_ORG);
	    } else if (currOrg == firstPoint) {
		break;
	    } else {
		currEdge = getEdge (nextEdge (currEdge), PREV_AROUND_LEFT);
	    }
	}

	return currPoint;
    }

    std::vector<std::array<float, 4>> Subdiv::edgeList () const {
	std::vector<std::array<float, 4>> list;

	for (size_t i = 4; i < quadEdges.size (); i++) {
	    if (quadEdges[i].next[0] <= 0) {
		continue;
	    }

	    if (quadEdges[i].point[0] > 0 && quadEdges[i].point[2] > 0) {
		const PointF org = vertices[quadEdges[i].point[0]].point;
		const PointF dst = vertices[quadEdges[i].point[2]].point;

		list.push_back ({ org.x, org.y, dst.x, dst.y });
	    }
	}

	return list;
    }

    std::vector<std::array<float, 6>> Subdiv::triangleList () const {
	std::vector<std::array<float, 6>> list;
	const int total = static_cast<int> (quadEdges.size () * 4);
	std::vector<bool> edgeMask (total, false);
	const float rx = topLeft.x, ry = topLeft.y, rw = bottomRight.x - topLeft.x, rh = bottomRight.y - topLeft.y;

	const auto contains = [&] (PointF p) { return rx <= p.x && p.x < rx + rw && ry <= p.y && p.y < ry + rh; };

	for (int i = 4; i < total; i += 2) {
	    if (edgeMask[i]) {
		continue;
	    }

	    PointF a, b, c;
	    const int edgeA = i;

	    edgeOrg (edgeA, &a);

	    if (!contains (a)) {
		continue;
	    }

	    const int edgeB = getEdge (edgeA, NEXT_AROUND_LEFT);

	    edgeOrg (edgeB, &b);

	    if (!contains (b)) {
		continue;
	    }

	    const int edgeC = getEdge (edgeB, NEXT_AROUND_LEFT);

	    edgeOrg (edgeC, &c);

	    if (!contains (c)) {
		continue;
	    }

	    edgeMask[edgeA] = true;
	    edgeMask[edgeB] = true;
	    edgeMask[edgeC] = true;
	    list.push_back ({ a.x, a.y, b.x, b.y, c.x, c.y });
	}

	return list;
    }
}

// -------------------------------------------------------------------------------------------------------------------------------
// the compiler's mesh (sub_140009F90)
// -------------------------------------------------------------------------------------------------------------------------------
namespace {
    using AutoMeshParts::PointF;
    using Ring = std::vector<PointF>;

    const float TOLERANCE = 0.001f;

    bool edgePresent (const std::vector<std::array<float, 4>>& edges, float ax, float ay, float bx, float by) {
	bool present = false;

	for (const auto& e : edges) {
	    present = present
		|| (TOLERANCE > std::fabs (ax - e[0]) && TOLERANCE > std::fabs (ay - e[1])
		    && TOLERANCE > std::fabs (bx - e[2]) && TOLERANCE > std::fabs (by - e[3]))
		|| (TOLERANCE > std::fabs (bx - e[0]) && TOLERANCE > std::fabs (by - e[1])
		    && TOLERANCE > std::fabs (ax - e[2]) && TOLERANCE > std::fabs (ay - e[3]));

	    if (present) {
		return true;
	    }
	}

	if (!(TOLERANCE <= std::fabs (ax - bx))) {
	    if (TOLERANCE > std::fabs (ay - by)) {
		present = true;
	    }
	}

	return present;
    }

    Ring withMidpoints (const Ring& ring, const std::vector<std::array<float, 4>>& edges) {
	Ring out;
	const size_t n = ring.size ();

	for (size_t i = 0; i < n; i++) {
	    const float ax = ring[i].x, ay = ring[i].y;
	    const PointF& q = ring[i + 1 < n ? i + 1 : 0];
	    const float bx = q.x, by = q.y;

	    out.push_back ({ ax, ay });

	    if (!edgePresent (edges, ax, ay, bx, by)) {
		const float dx = bx - ax;

		if (std::fabs (dx) > TOLERANCE) {
		    const float dy = by - ay;

		    if (std::fabs (dy) > TOLERANCE) {
			out.push_back ({ static_cast<float> (dx * 0.5) + ax, static_cast<float> (dy * 0.5) + ay });
		    }
		}
	    }
	}

	return out;
    }
}

namespace {
    using namespace AutoMeshParts;

    using Triangle = std::array<float, 6>;

    // what one outer contour is turned into: its ring and its holes, the points added to them, the triangles kept
    struct ContourMesh {
	Ring outer;
	std::vector<Ring> holes;
	Ring extra;
	int counter = 0;
	std::vector<Triangle> kept;
    };

    // the vertically flipped alpha in a frame of zeros, cut to a mask, blurred, cut again
    std::vector<uint8_t> alphaMask (const uint8_t* alpha, int w, int h, int kernel, int border) {
	const int maskWidth = w + 2 * border;
	const int maskHeight = h + 2 * border;
	std::vector<uint8_t> mask (static_cast<size_t> (maskWidth) * maskHeight, 0);

	for (int y = 0; y < h; y++) {
	    const uint8_t* line = alpha + static_cast<size_t> (h - 1 - y) * w;
	    uint8_t* out = mask.data () + (static_cast<size_t> (y) + border) * maskWidth + border;

	    for (int x = 0; x < w; x++) {
		out[x] = line[x] > 8 ? 255 : 0;
	    }
	}

	if (kernel > 0) {
	    mask = gaussianBlur (mask, maskWidth, maskHeight, kernel);
	}

	for (uint8_t& value : mask) {
	    value = value > 8 ? 255 : 0;
	}

	return mask;
    }

    Ring ringOf (const std::vector<Point>& points) {
	Ring ring;

	for (const Point& p : points) {
	    ring.push_back ({ static_cast<float> (p.x), static_cast<float> (p.y) });
	}

	return ring;
    }

    // extra points on the edges (0,1) .. (n-2,n-1), not on the closing one
    void addEdgePoints (Ring& outer, float stepLength) {
	for (size_t i = 1; i < outer.size ();) {
	    const float x0 = outer[i - 1].x, y0 = outer[i - 1].y;
	    const float dy = outer[i].y - y0, dx = outer[i].x - x0;
	    const float length = std::sqrt (static_cast<float> ((dy * dy) + (dx * dx)));
	    const int k = static_cast<int> (std::floor (length / stepLength));

	    for (int j = 1; j <= k; j++) {
		const float t = static_cast<float> (j) / static_cast<float> (k + 1);

		outer.insert (
		    outer.begin () + static_cast<std::ptrdiff_t> (i), PointF { (dx * t) + x0, (dy * t) + y0 }
		);
		i++;
	    }

	    i++;
	}
    }

    std::vector<Ring> holeRingsOf (const std::vector<Contour>& contours, size_t ci) {
	std::vector<Ring> holeRings;

	for (int c = contours[ci].child; c >= 0; c = contours[c].next) {
	    const std::vector<Point> holePoints = approxPolyDP (contours[c].points, 2.0);

	    if (holePoints.size () >= 3) {
		holeRings.push_back (ringOf (holePoints));
	    }
	}

	return holeRings;
    }

    // the triangles of the subdivision whose middle lies in the contour and in none of the holes
    // a point above, below or to the right of a ring's bounding box is outside it for pointPolygonTest (it counts no
    // edge and cannot lie on one), so the test is left out for it
    struct RingBox {
	float minX, maxX, minY, maxY;

	explicit RingBox (const std::vector<PointF>& ring) :
	    minX (std::numeric_limits<float>::max ()), maxX (std::numeric_limits<float>::lowest ()),
	    minY (std::numeric_limits<float>::max ()), maxY (std::numeric_limits<float>::lowest ()) {
	    for (const PointF& p : ring) {
		minX = std::min (minX, p.x);
		maxX = std::max (maxX, p.x);
		minY = std::min (minY, p.y);
		maxY = std::max (maxY, p.y);
	    }
	}

	[[nodiscard]] bool clearlyOutside (const PointF& p) const { return p.y < minY || p.y > maxY || p.x > maxX; }
    };

    std::vector<Triangle> keptTriangles (const Subdiv& subdiv, const ContourMesh& mesh, int kernel, int w, int h) {
	std::vector<Triangle> kept;
	const auto low = static_cast<float> (-kernel);
	const RingBox outerBox (mesh.outer);
	std::vector<RingBox> holeBoxes;

	holeBoxes.reserve (mesh.holes.size ());
	for (const Ring& ring : mesh.holes) {
	    holeBoxes.emplace_back (ring);
	}

	for (const auto& t : subdiv.triangleList ()) {
	    const auto cx = static_cast<float> (static_cast<double> ((t[0] + t[2]) + t[4]) / 3.0);
	    const auto cy = static_cast<float> (static_cast<double> ((t[1] + t[3]) + t[5]) / 3.0);

	    if (low <= cx && cx < static_cast<float> (kernel) + static_cast<float> (w) && low <= cy
		&& cy < static_cast<float> (kernel) + static_cast<float> (h)) {
		const PointF centre { cx, cy };

		if (!mesh.outer.empty () && outerBox.clearlyOutside (centre)) {
		    continue;
		}

		if (pointPolygonTest (mesh.outer, centre) >= 0) {
		    bool inHole = false;

		    for (size_t i = 0; i < mesh.holes.size () && !inHole; i++) {
			inHole = !holeBoxes[i].clearlyOutside (centre) && pointPolygonTest (mesh.holes[i], centre) > 0;
		    }

		    if (!inHole) {
			kept.push_back (t);
		    }
		}
	    }
	}

	return kept;
    }

    // Delaunay triangulates the points; the rings get the midpoints of the edges the triangulation cut through, which
    // starts it over (up to 200 times in all), then the triangles are kept
    void triangulate (ContourMesh& mesh, const Rect& rect, int kernel, int w, int h) {
	for (;;) {
	    Subdiv subdiv (rect);

	    for (const PointF& p : mesh.outer) {
		subdiv.insert (p);
	    }

	    for (const PointF& p : mesh.extra) {
		subdiv.insert (p);
	    }

	    for (const Ring& ring : mesh.holes) {
		for (const PointF& p : ring) {
		    subdiv.insert (p);
		}
	    }

	    const auto edges = subdiv.edgeList ();
	    const Ring newOuter = withMidpoints (mesh.outer, edges);
	    bool ok;

	    if (newOuter.size () <= mesh.outer.size ()) {
		ok = true;
	    } else {
		mesh.outer = newOuter;
		mesh.counter++;
		ok = mesh.counter > 200;
	    }

	    if (!ok) {
		continue;
	    }

	    bool restart = false;

	    for (size_t r = 0; r < mesh.holes.size (); r++) {
		const Ring grown = withMidpoints (mesh.holes[r], edges);

		if (grown.size () > mesh.holes[r].size ()) {
		    mesh.holes[r] = grown;
		    mesh.counter++;

		    if (mesh.counter <= 200) {
			restart = true;
			break;
		    }
		}
	    }

	    if (restart) {
		continue;
	    }

	    mesh.kept = keptTriangles (subdiv, mesh, kernel, w, h);

	    return;
	}
    }

    // the points for the next round: the middle of a triangle that is large enough, three points inside the biggest
    void addSteinerPoints (ContourMesh& mesh, int round, int w, int h) {
	const auto& kept = mesh.kept;
	std::vector<float> areas (kept.size ());
	float lo = 3.4028235e38f, hi = 0.0f;

	for (size_t i = 0; i < kept.size (); i++) {
	    const auto& t = kept[i];
	    float a = static_cast<float> (((t[5] - t[1]) * t[2]) + ((t[3] - t[5]) * t[0])) + ((t[1] - t[3]) * t[4]);

	    a = std::fabs (a) * 0.5f;

	    if (std::isinf (a) || std::isnan (a)) {
		a = 0.0f;
	    }

	    areas[i] = a;
	    lo = std::fmin (a, lo);
	    hi = std::fmax (a, hi);
	}

	const float range = hi - lo;
	float bigThreshold = (range * 0.5f) + lo;
	const float floorThreshold = static_cast<float> (h * w) * 0.005f;

	if (bigThreshold <= floorThreshold) {
	    bigThreshold = floorThreshold;
	}

	const float lowThreshold = ((round != 0 ? 0.1f : 0.001f) * range) + lo;

	for (size_t i = 0; i < kept.size (); i++) {
	    const float a = areas[i];

	    if (a >= 1.0f && lowThreshold <= a) {
		const auto& t = kept[i];
		const float cx = static_cast<float> ((t[0] + t[2]) + t[4]) / 3.0f;
		const float cy = static_cast<float> ((t[1] + t[3]) + t[5]) / 3.0f;

		if (bigThreshold <= a) {
		    for (int v = 0; v < 3; v++) {
			const float px = t[v * 2], py = t[v * 2 + 1];

			mesh.extra.push_back ({ ((cx - px) * 0.666f) + px, ((cy - py) * 0.666f) + py });
		    }
		} else {
		    mesh.extra.push_back ({ cx, cy });
		}
	    }
	}
    }

    // the triangles of one outer contour (nothing when it has fewer than three points)
    std::vector<Triangle> triangulateContour (
	const std::vector<Contour>& contours, size_t ci, const AutoMeshOptions& options, int w, int h, int kernel,
	float stepLength, float corner
    ) {
	ContourMesh mesh;

	mesh.outer = ringOf (approxPolyDP (contours[ci].points, 2.0));

	if (mesh.outer.size () < 3) {
	    return {};
	}

	addEdgePoints (mesh.outer, stepLength);

	if (options.holes) {
	    mesh.holes = holeRingsOf (contours, ci);
	}

	Ring forRect = mesh.outer;

	forRect.push_back ({ -corner, -corner });
	forRect.push_back ({ static_cast<float> (w) + corner, -corner });
	forRect.push_back ({ static_cast<float> (w) + corner, static_cast<float> (h) + corner });
	forRect.push_back ({ -corner, static_cast<float> (h) + corner });

	const Rect rect = boundingRect (forRect);

	for (int round = 0;; round++) {
	    triangulate (mesh, rect, kernel, w, h);

	    if (round >= options.subdivision) {
		break;
	    }

	    addSteinerPoints (mesh, round, w, h);
	}

	return mesh.kept;
    }
}

std::vector<AutoMeshTriangle> autoMeshTriangles (const uint8_t* alpha, int w, int h, const AutoMeshOptions& options) {
    AutoMeshOptions limited = options;

    limited.subdivision = std::max (0, std::min (4, options.subdivision));

    const int padding = std::max (0, std::min (200, options.padding));
    const int kernel = padding > 0 ? ((2 * padding) | 1) : 0;
    const int border = kernel / 2 + 1;
    const int maskWidth = w + 2 * border;
    const int maskHeight = h + 2 * border;
    const std::vector<uint8_t> mask = alphaMask (alpha, w, h, kernel, border);
    const float v18 = static_cast<float> (h) * static_cast<float> (h) + static_cast<float> (w) * static_cast<float> (w);
    const float diagonal = std::sqrt (v18);
    const float stepLength = diagonal / 10.0f;
    const float corner = static_cast<float> (kernel) + 1000.0f;
    const std::vector<Contour> contours = findContours (mask, maskWidth, maskHeight, options.holes);
    std::vector<AutoMeshTriangle> output;

    for (size_t ci = 0; ci < contours.size (); ci++) {
	if (contours[ci].parent >= 0) {
	    continue;
	}

	for (const auto& t : triangulateContour (contours, ci, limited, w, h, kernel, stepLength, corner)) {
	    AutoMeshTriangle triangle;

	    for (int v = 0; v < 6; v++) {
		triangle[v] = t[v] - static_cast<float> (border);
	    }

	    output.push_back (triangle);
	}
    }

    return output;
}
}
