#pragma once

#include <array>
#include <cmath>
#include <limits>

#include "UcrtMath.h"

namespace WallpaperEngine::Editor::Assimp {
// Assimp 5.3.0's own float math (aiMatrix4x4t<float>, row major a1 a2 a3 a4 / b1 ...): the original's compiler gets
// the node transforms of an FBX from the importer's float chain and PreTransformVertices, so a rotated node has the
// rounding of cosf (pi / 2) = -4.37e-8 in it, which a double bake does not
using FMatrix = std::array<float, 16>;

inline FMatrix fIdentity () {
    FMatrix m {};

    m[0] = m[5] = m[10] = m[15] = 1.0f;

    return m;
}

// `a * b` of aiMatrix4x4t::operator*= : every element sums b's column against a's row in that order
inline FMatrix fMultiply (const FMatrix& a, const FMatrix& b) {
    FMatrix out {};

    for (size_t row = 0; row < 4; row++) {
	for (size_t column = 0; column < 4; column++) {
	    out[row * 4 + column] = b[0 * 4 + column] * a[row * 4 + 0] + b[1 * 4 + column] * a[row * 4 + 1]
		+ b[2 * 4 + column] * a[row * 4 + 2] + b[3 * 4 + column] * a[row * 4 + 3];
	}
    }

    return out;
}

inline FMatrix fTranslation (const std::array<float, 3>& v) {
    FMatrix m = fIdentity ();

    m[3] = v[0];
    m[7] = v[1];
    m[11] = v[2];

    return m;
}

inline FMatrix fScaling (const std::array<float, 3>& v) {
    FMatrix m = fIdentity ();

    m[0] = v[0];
    m[5] = v[1];
    m[10] = v[2];

    return m;
}

inline float degreesToRadians (float degrees) { return degrees * 0.0174532925f; }

// FBXConverter::GetRotationMatrix: the axes that turn are left multiplied in the order the rotation order names,
// axes of 1.19e-7 degrees or less do not turn at all
inline FMatrix fEuler (const std::array<float, 3>& degrees, int order) {
    constexpr float epsilon = 1.1920929e-7f;
    FMatrix temp[3] = { fIdentity (), fIdentity (), fIdentity () };
    bool identityAxis[3] = { true, true, true };

    // the original's Assimp compares the angle in radians with the epsilon (6.8e-6 degrees, found by trying angles
    // through its DLL)
    if (const float a = degreesToRadians (degrees[2]); std::fabs (a) > epsilon) {

	temp[2][0] = temp[2][5] = Ucrt::cosf (a);
	temp[2][4] = Ucrt::sinf (a);
	temp[2][1] = -temp[2][4];
	identityAxis[2] = false;
    }

    // the original's Assimp compares the angle in radians with the epsilon (6.8e-6 degrees, found by trying angles
    // through its DLL)
    if (const float a = degreesToRadians (degrees[1]); std::fabs (a) > epsilon) {

	temp[1][0] = temp[1][10] = Ucrt::cosf (a);
	temp[1][2] = Ucrt::sinf (a);
	temp[1][8] = -temp[1][2];
	identityAxis[1] = false;
    }

    // the original's Assimp compares the angle in radians with the epsilon (6.8e-6 degrees, found by trying angles
    // through its DLL)
    if (const float a = degreesToRadians (degrees[0]); std::fabs (a) > epsilon) {

	temp[0][5] = temp[0][10] = Ucrt::cosf (a);
	temp[0][9] = Ucrt::sinf (a);
	temp[0][6] = -temp[0][9];
	identityAxis[0] = false;
    }

    static const int ORDERS[6][3] = { { 2, 1, 0 }, { 1, 2, 0 }, { 0, 2, 1 }, { 2, 0, 1 }, { 1, 0, 2 }, { 0, 1, 2 } };
    const int* axes = ORDERS[order >= 0 && order < 6 ? order : 0];
    FMatrix out = fIdentity ();

    if (!identityAxis[axes[0]]) {
	out = temp[axes[0]];
    }

    if (!identityAxis[axes[1]]) {
	out = fMultiply (out, temp[axes[1]]);
    }

    if (!identityAxis[axes[2]]) {
	out = fMultiply (out, temp[axes[2]]);
    }

    return out;
}

inline float fDeterminant (const FMatrix& m) {
    const float a1 = m[0], a2 = m[1], a3 = m[2], a4 = m[3], b1 = m[4], b2 = m[5], b3 = m[6], b4 = m[7], c1 = m[8],
		c2 = m[9], c3 = m[10], c4 = m[11], d1 = m[12], d2 = m[13], d3 = m[14], d4 = m[15];

    return a1 * b2 * c3 * d4 - a1 * b2 * c4 * d3 + a1 * b3 * c4 * d2 - a1 * b3 * c2 * d4 + a1 * b4 * c2 * d3
	- a1 * b4 * c3 * d2 - a2 * b3 * c4 * d1 + a2 * b3 * c1 * d4 - a2 * b4 * c1 * d3 + a2 * b4 * c3 * d1
	- a2 * b1 * c3 * d4 + a2 * b1 * c4 * d3 + a3 * b4 * c1 * d2 - a3 * b4 * c2 * d1 + a3 * b1 * c2 * d4
	- a3 * b1 * c4 * d2 + a3 * b2 * c4 * d1 - a3 * b2 * c1 * d4 - a4 * b1 * c2 * d3 + a4 * b1 * c3 * d2
	- a4 * b2 * c3 * d1 + a4 * b2 * c1 * d3 - a4 * b3 * c1 * d2 + a4 * b3 * c2 * d1;
}

// aiMatrix4x4t::Inverse
inline FMatrix fInverse (const FMatrix& m) {
    const float a1 = m[0], a2 = m[1], a3 = m[2], a4 = m[3], b1 = m[4], b2 = m[5], b3 = m[6], b4 = m[7], c1 = m[8],
		c2 = m[9], c3 = m[10], c4 = m[11], d1 = m[12], d2 = m[13], d3 = m[14], d4 = m[15];
    const float det = fDeterminant (m);

    if (det == 0.0f) {
	FMatrix nan {};

	nan.fill (std::numeric_limits<float>::quiet_NaN ());

	return nan;
    }

    const float invdet = 1.0f / det;
    FMatrix r {};

    r[0] = invdet * (b2 * (c3 * d4 - c4 * d3) + b3 * (c4 * d2 - c2 * d4) + b4 * (c2 * d3 - c3 * d2));
    r[1] = -invdet * (a2 * (c3 * d4 - c4 * d3) + a3 * (c4 * d2 - c2 * d4) + a4 * (c2 * d3 - c3 * d2));
    r[2] = invdet * (a2 * (b3 * d4 - b4 * d3) + a3 * (b4 * d2 - b2 * d4) + a4 * (b2 * d3 - b3 * d2));
    r[3] = -invdet * (a2 * (b3 * c4 - b4 * c3) + a3 * (b4 * c2 - b2 * c4) + a4 * (b2 * c3 - b3 * c2));
    r[4] = -invdet * (b1 * (c3 * d4 - c4 * d3) + b3 * (c4 * d1 - c1 * d4) + b4 * (c1 * d3 - c3 * d1));
    r[5] = invdet * (a1 * (c3 * d4 - c4 * d3) + a3 * (c4 * d1 - c1 * d4) + a4 * (c1 * d3 - c3 * d1));
    r[6] = -invdet * (a1 * (b3 * d4 - b4 * d3) + a3 * (b4 * d1 - b1 * d4) + a4 * (b1 * d3 - b3 * d1));
    r[7] = invdet * (a1 * (b3 * c4 - b4 * c3) + a3 * (b4 * c1 - b1 * c4) + a4 * (b1 * c3 - b3 * c1));
    r[8] = invdet * (b1 * (c2 * d4 - c4 * d2) + b2 * (c4 * d1 - c1 * d4) + b4 * (c1 * d2 - c2 * d1));
    r[9] = -invdet * (a1 * (c2 * d4 - c4 * d2) + a2 * (c4 * d1 - c1 * d4) + a4 * (c1 * d2 - c2 * d1));
    r[10] = invdet * (a1 * (b2 * d4 - b4 * d2) + a2 * (b4 * d1 - b1 * d4) + a4 * (b1 * d2 - b2 * d1));
    r[11] = -invdet * (a1 * (b2 * c4 - b4 * c2) + a2 * (b4 * c1 - b1 * c4) + a4 * (b1 * c2 - b2 * c1));
    r[12] = -invdet * (b1 * (c2 * d3 - c3 * d2) + b2 * (c3 * d1 - c1 * d3) + b3 * (c1 * d2 - c2 * d1));
    r[13] = invdet * (a1 * (c2 * d3 - c3 * d2) + a2 * (c3 * d1 - c1 * d3) + a3 * (c1 * d2 - c2 * d1));
    r[14] = -invdet * (a1 * (b2 * d3 - b3 * d2) + a2 * (b3 * d1 - b1 * d3) + a3 * (b1 * d2 - b2 * d1));
    r[15] = invdet * (a1 * (b2 * c3 - b3 * c2) + a2 * (b3 * c1 - b1 * c3) + a3 * (b1 * c2 - b2 * c1));

    return r;
}

// aiMatrix3x3 (m).Inverse ().Transpose (), row by row: what turns the normals of a mesh the matrix moves
inline std::array<float, 9> fNormalMatrix (const FMatrix& m) {
    const float a1 = m[0], a2 = m[1], a3 = m[2], b1 = m[4], b2 = m[5], b3 = m[6], c1 = m[8], c2 = m[9], c3 = m[10];
    const float det = a1 * b2 * c3 - a1 * b3 * c2 + a2 * b3 * c1 - a2 * b1 * c3 + a3 * b1 * c2 - a3 * b2 * c1;
    const float invdet = 1.0f / det;

    return { invdet * (b2 * c3 - b3 * c2),  -invdet * (b1 * c3 - b3 * c1), invdet * (b1 * c2 - b2 * c1),
	     -invdet * (a2 * c3 - a3 * c2), invdet * (a1 * c3 - a3 * c1),  -invdet * (a1 * c2 - a2 * c1),
	     invdet * (a2 * b3 - a3 * b2),  -invdet * (a1 * b3 - a3 * b1), invdet * (a1 * b2 - a2 * b1) };
}

inline std::array<float, 3> fTurn (const std::array<float, 9>& m, const std::array<float, 3>& v) {
    return { m[0] * v[0] + m[1] * v[1] + m[2] * v[2], m[3] * v[0] + m[4] * v[1] + m[5] * v[2],
	     m[6] * v[0] + m[7] * v[1] + m[8] * v[2] };
}

// aiMatrix4x4t::IsIdentity: within 0.01 of the identity counts, PreTransformVertices copies such a node's vertices
// untouched
inline bool fIsIdentity (const FMatrix& m) {
    constexpr float epsilon = 10e-3f;

    for (size_t row = 0; row < 4; row++) {
	for (size_t column = 0; column < 4; column++) {
	    const float expected = row == column ? 1.0f : 0.0f;
	    const float value = m[row * 4 + column];

	    if (!(value <= expected + epsilon && value >= expected - epsilon)) {
		return false;
	    }
	}
    }

    return true;
}

inline std::array<float, 3> fApply (const FMatrix& m, const std::array<float, 3>& p) {
    return { m[0] * p[0] + m[1] * p[1] + m[2] * p[2] + m[3], m[4] * p[0] + m[5] * p[1] + m[6] * p[2] + m[7],
	     m[8] * p[0] + m[9] * p[1] + m[10] * p[2] + m[11] };
}

// aiQuaternion, aiMatrix3x3 and aiMatrix4x4::Decompose of Assimp 5.3.0, in float
struct FQuat {
    float w = 1.0f, x = 0.0f, y = 0.0f, z = 0.0f;
};

// aiQuaternion (aiMatrix3x3): the upper left 3 x 3 of the matrix
inline FQuat fQuatFromMatrix (const FMatrix& m) {
    const float a1 = m[0], a2 = m[1], a3 = m[2], b1 = m[4], b2 = m[5], b3 = m[6], c1 = m[8], c2 = m[9], c3 = m[10];
    const float t = a1 + b2 + c3;
    FQuat q;

    if (t > 0.0f) {
	const float s = std::sqrt (1 + t) * 2.0f;

	q.x = (c2 - b3) / s;
	q.y = (a3 - c1) / s;
	q.z = (b1 - a2) / s;
	q.w = 0.25f * s;
    } else if (a1 > b2 && a1 > c3) {
	const float s = std::sqrt (1.0f + a1 - b2 - c3) * 2.0f;

	q.x = 0.25f * s;
	q.y = (b1 + a2) / s;
	q.z = (a3 + c1) / s;
	q.w = (c2 - b3) / s;
    } else if (b2 > c3) {
	const float s = std::sqrt (1.0f + b2 - a1 - c3) * 2.0f;

	q.x = (b1 + a2) / s;
	q.y = 0.25f * s;
	q.z = (c2 + b3) / s;
	q.w = (a3 - c1) / s;
    } else {
	const float s = std::sqrt (1.0f + c3 - a1 - b2) * 2.0f;

	q.x = (a3 + c1) / s;
	q.y = (c2 + b3) / s;
	q.z = 0.25f * s;
	q.w = (b1 - a2) / s;
    }

    return q;
}

// aiMatrix4x4 (aiQuaternion::GetMatrix ())
inline FMatrix fMatrixFromQuat (const FQuat& q) {
    FMatrix m = fIdentity ();

    m[0] = 1.0f - 2.0f * (q.y * q.y + q.z * q.z);
    m[1] = 2.0f * (q.x * q.y - q.z * q.w);
    m[2] = 2.0f * (q.x * q.z + q.y * q.w);
    m[4] = 2.0f * (q.x * q.y + q.z * q.w);
    m[5] = 1.0f - 2.0f * (q.x * q.x + q.z * q.z);
    m[6] = 2.0f * (q.y * q.z - q.x * q.w);
    m[8] = 2.0f * (q.x * q.z - q.y * q.w);
    m[9] = 2.0f * (q.y * q.z + q.x * q.w);
    m[10] = 1.0f - 2.0f * (q.x * q.x + q.y * q.y);

    return m;
}

inline FQuat fQuatMultiply (const FQuat& a, const FQuat& b) {
    FQuat q;

    q.w = a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z;
    q.x = a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y;
    q.y = a.w * b.y + a.y * b.w + a.z * b.x - a.x * b.z;
    q.z = a.w * b.z + a.z * b.w + a.x * b.y - a.y * b.x;

    return q;
}

// aiMatrix4x4::Decompose (scaling, rotation, position)
inline void
fDecompose (const FMatrix& m, std::array<float, 3>& scaling, FQuat& rotation, std::array<float, 3>& position) {
    position = { m[3], m[7], m[11] };

    std::array<float, 3> cols[3] = { { m[0], m[4], m[8] }, { m[1], m[5], m[9] }, { m[2], m[6], m[10] } };
    const auto length
	= [] (const std::array<float, 3>& v) { return std::sqrt (v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); };

    scaling = { length (cols[0]), length (cols[1]), length (cols[2]) };

    if (fDeterminant (m) < 0) {
	scaling = { -scaling[0], -scaling[1], -scaling[2] };
    }

    for (int i = 0; i < 3; i++) {
	if (scaling[i] != 0.0f) {
	    const float inverse = 1.0f / scaling[i];

	    cols[i][0] *= inverse;
	    cols[i][1] *= inverse;
	    cols[i][2] *= inverse;
	}
    }

    FMatrix r = fIdentity ();

    r[0] = cols[0][0];
    r[1] = cols[1][0];
    r[2] = cols[2][0];
    r[4] = cols[0][1];
    r[5] = cols[1][1];
    r[6] = cols[2][1];
    r[8] = cols[0][2];
    r[9] = cols[1][2];
    r[10] = cols[2][2];
    rotation = fQuatFromMatrix (r);
}
}
