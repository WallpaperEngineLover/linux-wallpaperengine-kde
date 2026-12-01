// OpenCV 4.4.0 reference for resourcecompiler64's automatic mesh, written from the decompile of sub_140009F90 / sub_14000BEA0.
// automesh_ref <alpha.pgm> <subdivision> <padding> <holes 0|1>   prints one triangle per line: x0 y0 x1 y1 x2 y2 (output coordinates)
#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <fstream>
#include <vector>

using namespace cv;
typedef std::vector<Point2f> Ring;

static Mat readPgm(const char* path) {
    std::ifstream f(path, std::ios::binary);
    std::string magic;
    int w, h, mx;
    f >> magic >> w >> h >> mx;
    f.get();
    Mat m(h, w, CV_8UC1);
    f.read((char*)m.data, w * h);
    Mat flipped;
    flip(m, flipped, 0);
    return flipped;
}

static const float TOL = 0.001f;

static bool edgePresent(const std::vector<Vec4f>& edges, float ax, float ay, float bx, float by) {
    bool present = false;
    for (const auto& e : edges) {
        present = present
            || (TOL > std::fabs(ax - e[0]) && TOL > std::fabs(ay - e[1]) && TOL > std::fabs(bx - e[2]) && TOL > std::fabs(by - e[3]))
            || (TOL > std::fabs(bx - e[0]) && TOL > std::fabs(by - e[1]) && TOL > std::fabs(ax - e[2]) && TOL > std::fabs(ay - e[3]));
    }
    if (!(TOL <= std::fabs(ax - bx))) {
        if (TOL > std::fabs(ay - by)) present = true;
    }
    return present;
}

// returns the ring with the missing edges' midpoints inserted (the compiler's loop of sub_14000BEA0 and the hole rings)
static Ring withMidpoints(const Ring& ring, const std::vector<Vec4f>& edges) {
    Ring out;
    size_t n = ring.size();
    for (size_t i = 0; i < n; i++) {
        float ax = ring[i].x, ay = ring[i].y;
        const Point2f& q = ring[i + 1 < n ? i + 1 : 0];
        float bx = q.x, by = q.y;
        out.push_back(Point2f(ax, ay));
        if (!edgePresent(edges, ax, ay, bx, by)) {
            float dx = bx - ax;
            if (std::fabs(dx) > TOL) {
                float dy = by - ay;
                if (std::fabs(dy) > TOL) out.push_back(Point2f((float)(dx * 0.5) + ax, (float)(dy * 0.5) + ay));
            }
        }
    }
    return out;
}

int main(int argc, char** argv) {
    Mat alpha = readPgm(argv[1]);
    int subdivision = std::max(0, std::min(4, atoi(argv[2])));
    int padding = std::max(0, std::min(200, atoi(argv[3])));
    bool holes = atoi(argv[4]) != 0;
    int w = alpha.cols, h = alpha.rows;
    int kernel = padding > 0 ? ((2 * padding) | 1) : 0;
    int border = kernel / 2 + 1;
    Mat m;
    copyMakeBorder(alpha, m, border, border, border, border, BORDER_CONSTANT, Scalar(0));
    threshold(m, m, 8, 255, THRESH_BINARY);
    if (kernel > 0) GaussianBlur(m, m, Size(kernel, kernel), 0);
    threshold(m, m, 8, 255, THRESH_BINARY);
    float diag;
    {
        float v18 = (float)h * (float)h + (float)w * (float)w;
        diag = std::sqrt(v18);
    }
    std::vector<std::vector<Point>> cs;
    std::vector<Vec4i> hier;
    findContours(m, cs, hier, holes ? RETR_CCOMP : RETR_EXTERNAL, CHAIN_APPROX_TC89_L1);
    std::vector<float> output;
    float stepLen = diag / 10.0f;
    float corner = (float)kernel + 1000.0f;

    for (size_t ci = 0; ci < cs.size(); ci++) {
        if (hier[ci][3] >= 0) continue;
        std::vector<Point> ap;
        approxPolyDP(cs[ci], ap, 2.0, true);
        Ring outer;
        for (auto& p : ap) outer.push_back(Point2f((float)p.x, (float)p.y));
        if (outer.size() < 3) continue;
        // extra points on the edges (0,1), (1,2) ... without the closing edge, as the decompile loops
        {
            size_t i = 1;
            while (i < outer.size()) {
                float x0 = outer[i - 1].x, y0 = outer[i - 1].y;
                float dy = outer[i].y - y0, dx = outer[i].x - x0;
                float len = std::sqrt((float)((dy * dy) + (dx * dx)));
                int k = (int)std::floor(len / stepLen);
                if (k > 0) {
                    for (int j = 1; j <= k; j++) {
                        float t = (float)j / (float)(k + 1);
                        Point2f np((dx * t) + x0, (dy * t) + y0);
                        outer.insert(outer.begin() + i, np);
                        i++;
                    }
                }
                i++;
            }
        }
        std::vector<Ring> holeRings;
        if (holes) {
            for (int c = hier[ci][2]; c >= 0; c = hier[c][0]) {
                std::vector<Point> hp;
                approxPolyDP(cs[c], hp, 2.0, true);
                if (hp.size() >= 3) {
                    Ring r;
                    for (auto& p : hp) r.push_back(Point2f((float)p.x, (float)p.y));
                    holeRings.push_back(r);
                }
            }
        }
        Ring forRect = outer;
        forRect.push_back(Point2f(-corner, -corner));
        forRect.push_back(Point2f((float)w + corner, -corner));
        forRect.push_back(Point2f((float)w + corner, (float)h + corner));
        forRect.push_back(Point2f(-corner, (float)h + corner));
        Rect rect = boundingRect(forRect);
        Ring extra;
        int counter = 0;
        std::vector<Vec6f> kept;
        for (int round = 0;; round++) {
            for (;;) {
                Subdiv2D sd(rect);
                for (auto& p : outer) sd.insert(p);
                for (auto& p : extra) sd.insert(p);
                for (auto& r : holeRings) for (auto& p : r) sd.insert(p);
                std::vector<Vec4f> edges;
                sd.getEdgeList(edges);
                // outer ring check (sub_14000BEA0)
                Ring newOuter = withMidpoints(outer, edges);
                bool ok;
                if (newOuter.size() <= outer.size()) {
                    ok = true;
                } else {
                    outer = newOuter;
                    counter++;
                    ok = counter > 200;
                }
                if (!ok) continue;
                bool restart = false;
                for (size_t r = 0; r < holeRings.size(); r++) {
                    Ring nr = withMidpoints(holeRings[r], edges);
                    if (nr.size() > holeRings[r].size()) {
                        holeRings[r] = nr;
                        counter++;
                        if (counter <= 200) { restart = true; break; }
                    }
                }
                if (restart) continue;
                std::vector<Vec6f> tl;
                sd.getTriangleList(tl);
                kept.clear();
                float lowB = (float)(-kernel);
                for (auto& t : tl) {
                    float cx = (float)((double)((t[0] + t[2]) + t[4]) / 3.0);
                    float cy = (float)((double)((t[1] + t[3]) + t[5]) / 3.0);
                    if (lowB <= cx && cx < (float)kernel + (float)w && lowB <= cy && cy < (float)kernel + (float)h) {
                        Point2f cen(cx, cy);
                        if (pointPolygonTest(outer, cen, false) >= 0) {
                            bool inHole = false;
                            for (auto& r : holeRings) inHole = inHole || pointPolygonTest(r, cen, false) > 0;
                            if (!inHole) kept.push_back(t);
                        }
                    }
                }
                break;
            }
            if (round >= subdivision) break;
            std::vector<float> area(kept.size());
            float lo = 3.4028235e38f, hi = 0.0f;
            for (size_t i = 0; i < kept.size(); i++) {
                const Vec6f& t = kept[i];
                float a = (float)(((t[5] - t[1]) * t[2]) + ((t[3] - t[5]) * t[0])) + (float)((t[1] - t[3]) * t[4]);
                a = std::fabs(a) * 0.5f;
                if (std::isinf(a) || std::isnan(a)) a = 0.0f;
                area[i] = a;
                lo = std::fmin(a, lo);
                hi = std::fmax(a, hi);
            }
            float range = hi - lo;
            float bigThr = (range * 0.5f) + lo;
            float floorThr = (float)(h * w) * 0.005f;
            if (bigThr <= floorThr) bigThr = floorThr;
            float lowThr = ((round ? 0.1f : 0.001f) * range) + lo;
            for (size_t i = 0; i < kept.size(); i++) {
                float a = area[i];
                if (a >= 1.0f && lowThr <= a) {
                    const Vec6f& t = kept[i];
                    float cx = (float)((t[0] + t[2]) + t[4]) / 3.0f;
                    float cy = (float)((t[1] + t[3]) + t[5]) / 3.0f;
                    if (bigThr <= a) {
                        for (int v = 0; v < 3; v++) {
                            float px = t[v * 2], py = t[v * 2 + 1];
                            extra.push_back(Point2f(((cx - px) * 0.666f) + px, ((cy - py) * 0.666f) + py));
                        }
                    } else {
                        extra.push_back(Point2f(cx, cy));
                    }
                }
            }
        }
        for (auto& t : kept) {
            for (int v = 0; v < 6; v++) output.push_back(t[v] - (float)border);
        }
    }
    for (size_t i = 0; i < output.size(); i += 6)
        printf("%.9g %.9g %.9g %.9g %.9g %.9g\n", output[i], output[i + 1], output[i + 2], output[i + 3], output[i + 4], output[i + 5]);
    return 0;
}
