#include "PuppetView.h"

#include <cmath>

namespace WallpaperEngine::Editor {
Mat4 operator* (const Mat4& left, const Mat4& right) {
    Mat4 out;

    for (int column = 0; column < 4; column++) {
	for (int row = 0; row < 4; row++) {
	    float sum = 0.0f;

	    for (int k = 0; k < 4; k++) {
		sum += left.at (k, row) * right.at (column, k);
	    }

	    out.at (column, row) = sum;
	}
    }

    return out;
}

Mat4 inverse (const Mat4& matrix) {
    double m[4][8];

    for (int row = 0; row < 4; row++) {
	for (int column = 0; column < 4; column++) {
	    m[row][column] = matrix.at (column, row);
	    m[row][column + 4] = row == column ? 1.0 : 0.0;
	}
    }

    for (int pivot = 0; pivot < 4; pivot++) {
	int best = pivot;

	for (int row = pivot + 1; row < 4; row++) {
	    if (std::abs (m[row][pivot]) > std::abs (m[best][pivot])) {
		best = row;
	    }
	}

	if (std::abs (m[best][pivot]) < 1e-12) {
	    return Mat4 ();
	}

	for (int column = 0; column < 8; column++) {
	    std::swap (m[pivot][column], m[best][column]);
	}

	const double scale = 1.0 / m[pivot][pivot];

	for (int column = 0; column < 8; column++) {
	    m[pivot][column] *= scale;
	}

	for (int row = 0; row < 4; row++) {
	    if (row == pivot) {
		continue;
	    }

	    const double factor = m[row][pivot];

	    for (int column = 0; column < 8; column++) {
		m[row][column] -= factor * m[pivot][column];
	    }
	}
    }

    Mat4 out;

    for (int row = 0; row < 4; row++) {
	for (int column = 0; column < 4; column++) {
	    out.at (column, row) = static_cast<float> (m[row][column + 4]);
	}
    }

    return out;
}

Mat4 rotate (const Mat4& matrix, float angle, const Vec3& axisIn) {
    const float c = std::cos (angle);
    const float s = std::sin (angle);
    const float length = std::sqrt (axisIn[0] * axisIn[0] + axisIn[1] * axisIn[1] + axisIn[2] * axisIn[2]);
    const Vec3 a = { axisIn[0] / length, axisIn[1] / length, axisIn[2] / length };
    const float t = 1.0f - c;
    Mat4 r;

    r.at (0, 0) = c + a[0] * a[0] * t;
    r.at (0, 1) = a[0] * a[1] * t + a[2] * s;
    r.at (0, 2) = a[0] * a[2] * t - a[1] * s;
    r.at (1, 0) = a[1] * a[0] * t - a[2] * s;
    r.at (1, 1) = c + a[1] * a[1] * t;
    r.at (1, 2) = a[1] * a[2] * t + a[0] * s;
    r.at (2, 0) = a[2] * a[0] * t + a[1] * s;
    r.at (2, 1) = a[2] * a[1] * t - a[0] * s;
    r.at (2, 2) = c + a[2] * a[2] * t;

    return matrix * r;
}

Vec3 transformPoint (const Mat4& matrix, const Vec3& point) {
    Vec3 out {};

    for (int row = 0; row < 3; row++) {
	out[static_cast<size_t> (row)] = matrix.at (0, row) * point[0] + matrix.at (1, row) * point[1]
	    + matrix.at (2, row) * point[2] + matrix.at (3, row);
    }

    return out;
}

void PuppetView::lookFrom (const Mat4& layer, const Vec3& cameraEye, const Vec3& cameraCentre, const Vec3& cameraUp) {
    const Mat4 back = inverse (layer);
    const Vec3 at = transformPoint (back, cameraEye);
    const Vec3 to = transformPoint (back, cameraCentre);
    const Vec3 raised
	= transformPoint (back, { cameraEye[0] + cameraUp[0], cameraEye[1] + cameraUp[1], cameraEye[2] + cameraUp[2] });
    const auto unit = [] (const Vec3& v) {
	const float length = std::sqrt (v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);

	return length > 0.0f ? Vec3 { v[0] / length, v[1] / length, v[2] / length } : Vec3 { 0, 0, 0 };
    };
    const auto cross = [] (const Vec3& a, const Vec3& b) {
	return Vec3 { a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0] };
    };
    const Vec3 ahead = unit ({ to[0] - at[0], to[1] - at[1], to[2] - at[2] });
    const Vec3 side = unit (cross (ahead, { raised[0] - at[0], raised[1] - at[1], raised[2] - at[2] }));

    if (at[2] <= 1.0f || side == Vec3 { 0, 0, 0 }) {
	return;
    }

    eye = at;
    forward = ahead;
    right = side;
    up = cross (side, ahead);
}

std::optional<Vec3> PuppetView::seen (const Vec3& point) const {
    if (!eye) {
	return point;
    }

    const float distance = (*eye)[2] - point[2];

    if (distance <= (*eye)[2] * 0.001f) {
	return std::nullopt;
    }

    const float grown = (*eye)[2] / distance;

    return Vec3 { (*eye)[0] + (point[0] - (*eye)[0]) * grown, (*eye)[1] + (point[1] - (*eye)[1]) * grown, grown };
}

Vec3 PuppetView::unseen (const Vec3& place) const {
    if (!eye) {
	return place;
    }

    return { (*eye)[0] + (place[0] - (*eye)[0]) / place[2], (*eye)[1] + (place[1] - (*eye)[1]) / place[2],
	     (*eye)[2] - (*eye)[2] / place[2] };
}

bool PuppetView::turned () const {
    const Mat4 flat;

    for (size_t i = 0; i < 16; i++) {
	if (std::abs (view.v[i] - flat.v[i]) > 1e-6f) {
	    return true;
	}
    }

    return false;
}

void PuppetView::orbit (float dx, float dy, const Mat4& model) {
    const Mat4 back = inverse (model);
    const Mat4 localTurn = rotate (rotate (Mat4 (), dx, back.column (1)), dy, back.column (0));
    const Mat4 cameraTurn = rotate (rotate (Mat4 (), dx, up), dy, right);
    const Vec3 shift = { view.at (3, 0), view.at (3, 1), view.at (3, 2) };

    view = view * localTurn;

    for (int row = 0; row < 3; row++) {
	view.at (3, row)
	    = cameraTurn.at (0, row) * shift[0] + cameraTurn.at (1, row) * shift[1] + cameraTurn.at (2, row) * shift[2];
    }
}

void PuppetView::pan (float dx, float dy, const Mat4& model) {
    const Mat4 back = inverse (model);
    const auto across = [&] (const Vec3& axis, Vec3& out) {
	const float along = axis[0] * forward[0] + axis[1] * forward[1] + axis[2] * forward[2];

	out = { axis[0] - along * forward[0], axis[1] - along * forward[1], axis[2] - along * forward[2] };

	return out[0] * out[0] + out[1] * out[1] + out[2] * out[2];
    };
    Vec3 horizontal {};
    Vec3 vertical {};
    const float horizontalSquare = across (back.column (0), horizontal);
    const float verticalSquare = across (back.column (1), vertical);

    if (verticalSquare < 0.01f || horizontalSquare < 0.01f) {
	return;
    }

    const float half = layerHeight * 0.5f;
    const float horizontalScale = dx * half / std::sqrt (horizontalSquare);
    const float verticalScale = dy * -half / std::sqrt (verticalSquare);
    const Vec3 slide = { horizontal[0] * horizontalScale + vertical[0] * verticalScale,
			 horizontal[1] * horizontalScale + vertical[1] * verticalScale,
			 horizontal[2] * horizontalScale + vertical[2] * verticalScale };

    for (int row = 0; row < 3; row++) {
	view.at (3, row) += view.at (0, row) * slide[0] + view.at (1, row) * slide[1] + view.at (2, row) * slide[2];
    }
}

std::vector<Vec3> worldPositions (
    const Mat4& model, const std::vector<std::array<float, 2>>& positions, const std::vector<float>& depth
) {
    std::vector<Vec3> out (positions.size ());

    for (size_t i = 0; i < positions.size (); i++) {
	out[i] = transformPoint (model, { positions[i][0], positions[i][1], i < depth.size () ? depth[i] : 0.0f });
    }

    return out;
}

std::vector<Vec3> vertexNormals (
    const std::vector<std::array<float, 2>>& positions, const std::vector<float>& depth,
    const std::vector<std::array<uint32_t, 3>>& faces
) {
    std::vector<Vec3> sum (positions.size (), Vec3 { 0, 0, 0 });

    for (const auto& face : faces) {
	if (face[0] >= positions.size () || face[1] >= positions.size () || face[2] >= positions.size ()) {
	    continue;
	}

	const auto point = [&] (uint32_t i) {
	    return Vec3 { positions[i][0], positions[i][1], i < depth.size () ? depth[i] : 0.0f };
	};
	const Vec3 a = point (face[0]);
	const Vec3 b = point (face[1]);
	const Vec3 c = point (face[2]);
	const Vec3 u = { b[0] - a[0], b[1] - a[1], b[2] - a[2] };
	const Vec3 v = { c[0] - a[0], c[1] - a[1], c[2] - a[2] };
	Vec3 n = { u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0] };
	// every face counts the same whatever its size, as in the original
	const float size = std::sqrt (n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);

	if (size <= 0.0f) {
	    continue;
	}

	n = { n[0] / size, n[1] / size, n[2] / size };

	// the winding of the triangle in the mesh's plane decides which side is the front
	const float winding = (b[0] - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (b[1] - a[1]);

	if (winding < 0.0f) {
	    n = { -n[0], -n[1], -n[2] };
	}

	for (const uint32_t i : face) {
	    for (size_t k = 0; k < 3; k++) {
		sum[i][k] += n[k];
	    }
	}
    }

    for (auto& n : sum) {
	const float length = std::sqrt (n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);

	n = length > 1e-12f ? Vec3 { n[0] / length, n[1] / length, n[2] / length } : Vec3 { 0, 0, 1 };
    }

    return sum;
}

float shadingGrey (const Vec3& viewNormal) {
    const float length
	= std::sqrt (viewNormal[0] * viewNormal[0] + viewNormal[1] * viewNormal[1] + viewNormal[2] * viewNormal[2]);
    const float toward = 0.57735026919f;
    const float screenX = length > 0.0f ? viewNormal[0] / length : 0.0f;
    const float screenY = length > 0.0f ? viewNormal[1] / length : 0.0f;
    const float screenZ = length > 0.0f ? viewNormal[2] / length : 0.0f;
    const float light = (screenX + screenY + screenZ) * toward * 0.5f + 0.5f;

    return std::pow (std::max (light, 0.0f), 0.7f);
}

std::optional<Vec3>
pickMesh (const std::vector<Vec3>& world, const std::vector<std::array<uint32_t, 3>>& faces, float x, float y) {
    std::optional<Vec3> best;

    for (const auto& face : faces) {
	const Vec3& a = world[face[0]];
	const Vec3& b = world[face[1]];
	const Vec3& c = world[face[2]];
	const float area = (b[0] - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (b[1] - a[1]);

	if (std::abs (area) < 1e-9f) {
	    continue;
	}

	const float u = ((b[0] - x) * (c[1] - y) - (c[0] - x) * (b[1] - y)) / area;
	const float v = ((c[0] - x) * (a[1] - y) - (a[0] - x) * (c[1] - y)) / area;
	const float w = 1.0f - u - v;

	if (u < 0.0f || v < 0.0f || w < 0.0f) {
	    continue;
	}

	const float z = u * a[2] + v * b[2] + w * c[2];

	if (!best || z > (*best)[2]) {
	    best = Vec3 { x, y, z };
	}
    }

    return best;
}
}
