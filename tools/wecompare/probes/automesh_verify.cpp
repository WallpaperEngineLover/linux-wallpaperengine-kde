// Compares src/WallpaperEngine/Editor/AutoMesh.cpp (the port) with OpenCV 4.4.0 on random inputs, part by part:
//   g++ -O2 -std=c++20 -ffp-contract=off -I <opencv core/imgproc include dirs, build dir> -I src/WallpaperEngine/Editor automesh_verify.cpp
//       src/WallpaperEngine/Editor/AutoMesh.cpp -o automesh_verify <libopencv_imgproc.a libopencv_core.a libzlib.a> -lpthread -ldl
// (automesh_ref_build.sh <dir> leaves the OpenCV build in <dir>/build)
#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>
#include <cstdio>
#include <random>
#include "AutoMesh.h"

using namespace WallpaperEngine::Editor;
namespace P = WallpaperEngine::Editor::AutoMeshParts;

static std::mt19937 rng (12345);
static int uniform (int a, int b) { return std::uniform_int_distribution<int> (a, b) (rng); }
static float uniformF (float a, float b) { return std::uniform_real_distribution<float> (a, b) (rng); }

static cv::Mat randomMask (int w, int h, int kind) {
    cv::Mat m = cv::Mat::zeros (h, w, CV_8U);
    if (kind == 0) {
	int density = uniform (1, 5);
	for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) m.at<uchar> (y, x) = uniform (0, density) == 0 ? 255 : 0;
    } else {
	int shapes = uniform (1, 7);
	for (int i = 0; i < shapes; i++) {
	    int t = uniform (0, 2);
	    int cx = uniform (0, w - 1), cy = uniform (0, h - 1);
	    uchar value = uniform (0, 3) == 0 ? 0 : 255;
	    if (t == 0) cv::circle (m, { cx, cy }, uniform (1, std::max (2, std::min (w, h) / 2)), cv::Scalar (value), cv::FILLED);
	    else if (t == 1) cv::rectangle (m, { cx, cy }, { uniform (0, w - 1), uniform (0, h - 1) }, cv::Scalar (value), cv::FILLED);
	    else cv::ellipse (m, { cx, cy }, { uniform (1, w / 2 + 1), uniform (1, h / 3 + 1) }, uniform (0, 180), 0, 360, cv::Scalar (value), cv::FILLED);
	}
    }
    return m;
}

int main () {
    int bad = 0, total = 0;
    for (int n = 3; n <= 401; n += (n < 31 ? 2 : 38)) {
	for (int trial = 0; trial < 3; trial++) {
	    int w = uniform (std::max (3, n / 2), n + 20), h = uniform (std::max (3, n / 2), n + 20);
	    cv::Mat m = randomMask (w, h, trial % 2);
	    if (trial == 2) for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) m.at<uchar> (y, x) = uniform (0, 255);
	    cv::Mat ref;
	    cv::GaussianBlur (m, ref, { n, n }, 0, 0, cv::BORDER_CONSTANT);
	    std::vector<uint8_t> src (m.data, m.data + w * h);
	    auto mine = P::gaussianBlur (src, w, h, n);
	    total++;
	    if (std::memcmp (mine.data (), ref.data, w * h) != 0) { bad++; std::printf ("blur n=%d differs\n", n); }
	}
    }
    std::printf ("blur: %d cases, %d bad\n", total, bad);

    int cbad = 0, ctotal = 0, abad = 0, atotal = 0;
    for (int trial = 0; trial < 600; trial++) {
	int w = uniform (3, 70), h = uniform (3, 60);
	cv::Mat m = randomMask (w, h, trial % 3 == 0 ? 0 : 1);
	for (int holes = 0; holes < 2; holes++) {
	    std::vector<std::vector<cv::Point>> cs;
	    std::vector<cv::Vec4i> hier;
	    cv::findContours (m.clone (), cs, hier, holes ? cv::RETR_CCOMP : cv::RETR_EXTERNAL, cv::CHAIN_APPROX_TC89_L1);
	    std::vector<uint8_t> src (m.data, m.data + w * h);
	    auto mine = P::findContours (src, w, h, holes != 0);
	    ctotal++;
	    bool ok = mine.size () == cs.size ();
	    for (size_t i = 0; ok && i < cs.size (); i++) {
		ok = mine[i].points.size () == cs[i].size () && mine[i].next == hier[i][0] && mine[i].previous == hier[i][1] && mine[i].child == hier[i][2] && mine[i].parent == hier[i][3];
		for (size_t k = 0; ok && k < cs[i].size (); k++) ok = mine[i].points[k].x == cs[i][k].x && mine[i].points[k].y == cs[i][k].y;
	    }
	    if (!ok) { cbad++; if (cbad < 5) std::printf ("contours differ (%dx%d holes %d): %zu vs %zu\n", w, h, holes, mine.size (), cs.size ()); }
	    for (size_t i = 0; i < cs.size (); i++) {
		std::vector<cv::Point> ref;
		cv::approxPolyDP (cs[i], ref, 2.0, true);
		std::vector<P::Point> pts;
		for (auto& p : cs[i]) pts.push_back ({ p.x, p.y });
		auto got = P::approxPolyDP (pts, 2.0);
		atotal++;
		bool same = got.size () == ref.size ();
		for (size_t k = 0; same && k < ref.size (); k++) same = got[k].x == ref[k].x && got[k].y == ref[k].y;
		if (!same) abad++;
	    }
	}
    }
    std::printf ("findContours: %d cases, %d bad; approxPolyDP: %d contours, %d bad\n", ctotal, cbad, atotal, abad);

    int pbad = 0, ptotal = 0;
    for (int trial = 0; trial < 2000; trial++) {
	int n = uniform (3, 12);
	std::vector<cv::Point2f> ring;
	std::vector<P::PointF> mine;
	for (int i = 0; i < n; i++) { cv::Point2f p (uniform (0, 20) * (uniform (0, 2) ? 1.0f : 0.5f), uniform (0, 20) * 0.5f); ring.push_back (p); mine.push_back ({ p.x, p.y }); }
	cv::Point2f q (uniformF (-2, 22), uniformF (-2, 22));
	if (uniform (0, 2) == 0) q = ring[uniform (0, n - 1)];
	if (uniform (0, 3) == 0) q = cv::Point2f (std::floor (q.x), std::floor (q.y));
	ptotal++;
	if (cv::pointPolygonTest (ring, q, false) != P::pointPolygonTest (mine, { q.x, q.y })) pbad++;
    }
    std::printf ("pointPolygonTest: %d cases, %d bad\n", ptotal, pbad);

    int sbad = 0, stotal = 0;
    for (int trial = 0; trial < 400; trial++) {
	int n = uniform (1, 120);
	std::vector<cv::Point2f> pts;
	int kind = trial % 4;
	for (int i = 0; i < n; i++) {
	    if (kind == 0) pts.push_back ({ uniformF (0, 100), uniformF (0, 100) });
	    else if (kind == 1) pts.push_back ({ (float)uniform (0, 12) * 8, (float)uniform (0, 12) * 8 });
	    else if (kind == 2) pts.push_back ({ 50 + 40 * std::cos (i * 0.7f), 50 + 40 * std::sin (i * 0.7f) });
	    else pts.push_back ({ std::round (uniformF (0, 100) * 4) / 4, std::round (uniformF (0, 100) * 4) / 4 });
	}
	cv::Rect rect (-1000, -1000, 2200, 2200);
	cv::Subdiv2D sd (rect);
	P::Subdiv mine ({ rect.x, rect.y, rect.width, rect.height });
	for (auto& p : pts) { sd.insert (p); mine.insert ({ p.x, p.y }); }
	std::vector<cv::Vec4f> e;
	std::vector<cv::Vec6f> t;
	sd.getEdgeList (e);
	sd.getTriangleList (t);
	auto me = mine.edgeList ();
	auto mt = mine.triangleList ();
	stotal++;
	bool ok = e.size () == me.size () && t.size () == mt.size ();
	for (size_t i = 0; ok && i < e.size (); i++) for (int k = 0; k < 4; k++) ok = ok && e[i][k] == me[i][k];
	for (size_t i = 0; ok && i < t.size (); i++) for (int k = 0; k < 6; k++) ok = ok && t[i][k] == mt[i][k];
	if (!ok) sbad++;
    }
    std::printf ("Subdiv2D: %d cases, %d bad\n", stotal, sbad);
    return (bad + cbad + abad + pbad + sbad) != 0;
}
