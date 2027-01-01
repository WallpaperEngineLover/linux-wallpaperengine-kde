#pragma once

#include <cstdint>
#include <unordered_map>
#include <vector>

// The steps between the triangles of a depth map and the ground the reactive fog lies on, in the order they run. Every
// one is a function of Wallpaper Engine 2.9.74 (wallpaperui.dll, the address is next to it) and gives the same numbers
namespace WallpaperEngine::Editor::FogSurface {
constexpr int MostFaces = 0x2000;
constexpr double FullScale = 65535.0;
// how far apart things may be that still belong together, in the 0 - 65535 of the picture
constexpr double Reach = 491.5125;

struct Point {
    double x = 0.0, y = 0.0, z = 0.0;
};

struct Lens {
    double width, height, distance;

    [[nodiscard]] double aspect () const { return width / height; }
    // x and y as 0 - 65535 and depth as 0 - 255 -> the place in the scene
    [[nodiscard]] Point place (const Point& sample) const;
};

// Three corners a face. A side is named by the corner it starts at
struct Surface {
    std::vector<Point> points;
    std::vector<int> corners;
};

constexpr int nextSide (int side) { return side % 3 == 2 ? side - 2 : side + 1; }
constexpr int lastSide (int side) { return nextSide (nextSide (side)); }

inline bool atEnd (double value) { return value == 0.0 || value == FullScale; }
inline bool onRim (const Point& point) { return atEnd (point.x) || atEnd (point.y); }
inline bool alongRim (const Point& a, const Point& b) {
    return (a.x == b.x && atEnd (a.x)) || (a.y == b.y && atEnd (a.y));
}

// Pairs the sides that run from a to b with those from b to a
class SidePairs {
public:
    // the open side that goes the other way, or -1 and this one stays open
    int match (uint32_t from, uint32_t to, int side);

private:
    std::unordered_map<uint64_t, int> m_open;
};

// for every side the one of the neighbouring face, -1 where there is none
std::vector<int> neighbours (const std::vector<int>& corners);

// a face with next to no area whose middle corner lies on the line between the others
bool isSliver (const Surface& surface, int firstSide, double aspect);

// 1803CCF50: the faces that look up, and the holes and slivers between them. `touches` tells for every face whether it
// has a neighbour at all
Surface groundOf (const Surface& surface, const Lens& lens, std::vector<bool>& touches);
// 1803CDBA0: points of the outline that are next to each other become one
void weld (Surface& surface, double aspect);
// 1803D0310: faces between outlines that run along each other
void bridge (Surface& surface, double aspect);
// 1803DF9D0: cuts off spikes and narrow necks, leaves out what is too small and fills the holes
void tidy (Surface& surface, const std::vector<bool>& touches, const Lens& lens);
// 1803EFF30: even triangles instead of the ones that followed the depth
void remesh (Surface& surface, const Lens& lens);
// 1803D27F0: how far every point is from where the ground ends, along its sides. Sides between two such ends get a
// point in the middle first. The picture's border is no end
std::vector<float> endDistances (Surface& surface, const Lens& lens);
}
