#pragma once

#include <array>
#include <cstdint>
#include <vector>

namespace WallpaperEngine::Editor {
struct AutoMeshOptions {
    // 0..4: refinement rounds
    int subdivision = 0;
    // 0..200: the mask is grown by blurring with a kernel of 2 * padding | 1
    int padding = 0;
    bool holes = true;
};

using AutoMeshTriangle = std::array<float, 6>;

/**
 * The automatic puppet mesh of resourcecompiler64.exe 2.8.42: triangles that cover the pixels of an
 * alpha plane (as sheetAlpha makes it) whose blurred alpha is above 8. `alpha` is width * height bytes, top row first.
 * The compiler works on the vertically flipped plane, so the coordinates come out in that frame (y counted from the
 * bottom row of the picture); the points and their order are what the real compiler writes (checked against it with
 * OpenCV 4.4.0 on a set of shapes).
 *
 * Parts of this are ported from OpenCV 4.4.0 (Apache License 2.0, Copyright (C) 2000-2020 Intel Corporation, Willow
 * Garage, Itseez, and others): the 8 bit Gaussian blur, findContours with the Teh-Chin chain approximation,
 * approxPolyDP, pointPolygonTest and Subdiv2D.
 */
std::vector<AutoMeshTriangle>
autoMeshTriangles (const uint8_t* alpha, int width, int height, const AutoMeshOptions& options);

namespace AutoMeshParts {
    struct Point {
	int x = 0, y = 0;
    };

    struct PointF {
	float x = 0, y = 0;
    };

    struct Contour {
	std::vector<Point> points;
	// like OpenCV's hierarchy: next sibling, previous sibling, first child, parent (-1 for none)
	int next = -1, previous = -1, child = -1, parent = -1;
    };

    // 8 bit Gaussian of size n (odd, 3..401), sigma 0, zero outside: the fixed point arithmetic of cv::GaussianBlur
    std::vector<uint8_t> gaussianBlur (const std::vector<uint8_t>& source, int width, int height, int n);

    enum class ChainApproximation { Tc89L1, Simple };

    // cv::findContours of a mask (non zero = set), `holes` selects RETR_CCOMP, else RETR_EXTERNAL
    std::vector<Contour> findContours (
	const std::vector<uint8_t>& mask, int width, int height, bool holes,
	ChainApproximation approximation = ChainApproximation::Tc89L1
    );

    // cv::approxPolyDP (int points)
    std::vector<Point> approxPolyDP (const std::vector<Point>& curve, double epsilon, bool closed = true);

    // cv::pointPolygonTest (float contour, no distance): 1 inside, 0 on the edge, -1 outside
    double pointPolygonTest (const std::vector<PointF>& contour, PointF pt);

    struct Rect {
	int x = 0, y = 0, width = 0, height = 0;
    };

    // cv::Subdiv2D (4.4.0) limited to insert, edges and triangles
    class Subdiv {
    public:
	explicit Subdiv (Rect rect);

	int insert (PointF pt);
	[[nodiscard]] std::vector<std::array<float, 4>> edgeList () const;
	[[nodiscard]] std::vector<std::array<float, 6>> triangleList () const;

    private:
	struct Vertex {
	    int firstEdge = 0;
	    int type = -1;
	    PointF point;
	};

	struct QuadEdge {
	    int next[4] = { 0, 0, 0, 0 };
	    int point[4] = { 0, 0, 0, 0 };
	};

	[[nodiscard]] int nextEdge (int edge) const;
	[[nodiscard]] static int rotateEdge (int edge, int rotate);
	[[nodiscard]] static int symEdge (int edge);
	[[nodiscard]] int getEdge (int edge, int nextEdgeType) const;
	int edgeOrg (int edge, PointF* point = nullptr) const;
	int edgeDst (int edge, PointF* point = nullptr) const;
	void splice (int edgeA, int edgeB);
	void setEdgePoints (int edge, int org, int dst);
	int connectEdges (int edgeA, int edgeB);
	void swapEdges (int edge);
	[[nodiscard]] int isRightOf (PointF pt, int edge) const;
	int newEdge ();
	void deleteEdge (int edge);
	int newPoint (PointF pt, bool isVirtual, int firstEdge = 0);
	int locate (PointF pt, int& edge, int& vertex);

	std::vector<Vertex> vertices;
	std::vector<QuadEdge> quadEdges;
	int freeQuadEdge = 0;
	int freePoint = 0;
	int recentEdge = 0;
	PointF topLeft, bottomRight;
    };

    Rect boundingRect (const std::vector<PointF>& points);
}
}
