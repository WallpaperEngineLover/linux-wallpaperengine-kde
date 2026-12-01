#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

namespace WallpaperEngine::Editor {
// The sample a linear scan would pick: the first one with the smallest `(dx * dx + dy * dy) + dz * dz` in float, a
// sample counts only when that is below 3.4e38 (the scan starts there with index 0), a sample or query that is not a
// finite number never wins. The scan costs every sample for every query, this one a grid over x and y: the cells go
// outwards ring by ring until what is left cannot be nearer
class NearestSample {
public:
    explicit NearestSample (const std::vector<std::array<float, 3>>& points) : m_points (points) {
	if (points.size () < MIN_FOR_GRID) {
	    return;
	}

	double low[2] = { std::numeric_limits<double>::max (), std::numeric_limits<double>::max () };
	double high[2] = { std::numeric_limits<double>::lowest (), std::numeric_limits<double>::lowest () };
	size_t placed = 0;

	for (const auto& point : points) {
	    if (!std::isfinite (point[0]) || !std::isfinite (point[1])) {
		continue;
	    }

	    placed++;

	    for (int axis = 0; axis < 2; axis++) {
		low[axis] = std::min (low[axis], static_cast<double> (point[axis]));
		high[axis] = std::max (high[axis], static_cast<double> (point[axis]));
	    }
	}

	const double width = high[0] - low[0];
	const double height = high[1] - low[1];

	if (placed < MIN_FOR_GRID || !std::isfinite (width) || !std::isfinite (height)) {
	    return;
	}

	const double cells = std::max (1.0, static_cast<double> (placed) / 2.0);
	const double area = std::max (width, 1e-9) * std::max (height, 1e-9);

	m_cell = std::max (std::sqrt (area / cells), std::max (width, height) / 4096.0);

	if (!(m_cell > 0.0) || !std::isfinite (m_cell)) {
	    return;
	}

	m_originX = low[0];
	m_originY = low[1];
	m_columns = static_cast<int> (width / m_cell) + 1;
	m_rows = static_cast<int> (height / m_cell) + 1;
	m_cells.assign (static_cast<size_t> (m_columns) * static_cast<size_t> (m_rows), {});

	for (size_t i = 0; i < points.size (); i++) {
	    if (std::isfinite (points[i][0]) && std::isfinite (points[i][1])) {
		m_cells[cellOf (points[i][0], points[i][1])].push_back (static_cast<uint32_t> (i));
	    }
	}

	m_grid = true;
    }

    [[nodiscard]] size_t nearest (float x, float y, float z) const {
	Best best;

	if (!m_grid || !std::isfinite (x) || !std::isfinite (y)) {
	    for (size_t i = 0; i < m_points.size (); i++) {
		consider (best, i, x, y, z);
	    }

	    return best.index;
	}

	// a query far out is held at the cell next to the grid before it becomes an int
	const int column
	    = static_cast<int> (std::clamp (std::floor ((x - m_originX) / m_cell), -1.0, double (m_columns)));
	const int row = static_cast<int> (std::clamp (std::floor ((y - m_originY) / m_cell), -1.0, double (m_rows)));
	const int rings = std::max (m_columns, m_rows) + 2;

	for (int ring = 0; ring <= rings; ring++) {
	    const int firstRow = std::max (row - ring, 0);
	    const int lastRow = std::min (row + ring, m_rows - 1);
	    const int firstColumn = std::max (column - ring, 0);
	    const int lastColumn = std::min (column + ring, m_columns - 1);

	    for (int cy = firstRow; cy <= lastRow; cy++) {
		if (cy == row - ring || cy == row + ring) {
		    for (int cx = firstColumn; cx <= lastColumn; cx++) {
			visit (best, cx, cy, x, y, z);
		    }
		} else {
		    if (column - ring >= 0) {
			visit (best, column - ring, cy, x, y, z);
		    }

		    if (ring > 0 && column + ring < m_columns) {
			visit (best, column + ring, cy, x, y, z);
		    }
		}
	    }

	    // what is in a cell further out is at least `ring` cells away in x or y (the query lies inside its cell, or
	    // beyond the grid, which only adds distance)
	    const double reach = static_cast<double> (ring) * m_cell;

	    if (best.found && static_cast<double> (best.distance) < reach * reach * 0.999) {
		break;
	    }
	}

	return best.index;
    }

private:
    static constexpr size_t MIN_FOR_GRID = 64;

    struct Best {
	size_t index = 0;
	float distance = 3.4e38f;
	bool found = false;
    };

    void visit (Best& best, int cx, int cy, float x, float y, float z) const {
	for (const uint32_t i : m_cells[static_cast<size_t> (cy) * m_columns + cx]) {
	    consider (best, i, x, y, z);
	}
    }

    void consider (Best& best, size_t i, float x, float y, float z) const {
	const auto& point = m_points[i];
	const float dx = point[0] - x, dy = point[1] - y;
	const float dz = point[2] - z;
	const float distance = (dx * dx + dy * dy) + dz * dz;

	if (distance < best.distance || (best.found && distance == best.distance && i < best.index)) {
	    best.distance = distance;
	    best.index = i;
	    best.found = true;
	}
    }

    [[nodiscard]] size_t cellOf (float x, float y) const {
	const int column
	    = std::clamp (static_cast<int> ((static_cast<double> (x) - m_originX) / m_cell), 0, m_columns - 1);
	const int row = std::clamp (static_cast<int> ((static_cast<double> (y) - m_originY) / m_cell), 0, m_rows - 1);

	return static_cast<size_t> (row) * m_columns + column;
    }

    const std::vector<std::array<float, 3>>& m_points;
    bool m_grid = false;
    double m_cell = 0.0;
    double m_originX = 0.0;
    double m_originY = 0.0;
    int m_columns = 0;
    int m_rows = 0;
    std::vector<std::vector<uint32_t>> m_cells;
};
}
