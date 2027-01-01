#pragma once

#include <bit>
#include <cmath>
#include <cstdint>

namespace WallpaperEngine::Editor::Ucrt {
// sinf and cosf as the Windows C runtime computes them on a CPU with FMA3 (the code path of the 2.8.42 build's own
// copy, the same one ucrtbase.dll runs for assimp-vc143-mt64.dll): the argument as a
// double, reduced by pi / 2 with two fused steps, a Taylor polynomial of the reduced value in double precision, the
// result rounded to float. glibc rounds some results (about one input in 60) the other way. Arguments beyond what the
// first reduction covers (|x| above about 1.6e7) and not finite ones use the C library's value, which no model file has
namespace detail {
    constexpr double twoOverPi = 0.6366197723675814;
    constexpr double piOver2Hi = 1.5707963267341256;
    constexpr double piOver2Lo = 6.077100506506192e-11;

    inline void reduce (double x, int& quadrant, double& r) {
	const auto n = static_cast<double> (static_cast<int> (std::fma (x, twoOverPi, 0.5)));

	quadrant = static_cast<int> (n);
	r = std::fma (-n, piOver2Hi, x) - n * piOver2Lo;
    }

    // r + r^3 * (-1/6 + r^2 * (1/120 + r^2 * (-1/5040 + r^2 / 362880)))
    inline double sinPolynomial (double r) {
	const double r2 = r * r;
	double p = std::fma (r2, 2.7557319223985893e-06, -0.0001984126984126984);

	p = std::fma (p, r2, 0.008333333333333333);
	p = std::fma (p, r2, -0.16666666666666666);

	return std::fma (p, r * r2, r);
    }

    // 1 - r^2 / 2 + r^4 * (1/24 + r^2 * (-1/720 + r^2 * (1/40320 - r^2 / 3628800)))
    inline double cosPolynomial (double r) {
	const double r2 = r * r;
	const double head = 1.0 - r2 * 0.5;
	double p = std::fma (r2, -2.755731922398589e-07, 2.4801587301587298e-05);

	p = std::fma (p, r2, -0.0013888888888888887);
	p = std::fma (p, r2, 0.041666666666666664);

	return std::fma (p, r2 * r2, head);
    }
}

inline float cosf (float value) {
    const uint32_t bits = std::bit_cast<uint32_t> (value) & 0x7FFFFFFFu;

    if (bits >= 1330188251u) {
	return std::cos (value);
    }

    const double x = std::fabs (static_cast<double> (value));

    if (bits > 1061752795u) {
	int n;
	double r;

	detail::reduce (x, n, r);

	double result = (n & 1) != 0 ? detail::sinPolynomial (r) : detail::cosPolynomial (r);

	// negative when (n + 1) / 2 is odd
	if ((((n + 1) >> 1) & 1) != 0) {
	    result = -result;
	}

	return static_cast<float> (result);
    }

    if (bits >= 1006632960u) {
	return static_cast<float> (detail::cosPolynomial (x));
    }

    if (bits >= 956301312u) {
	return static_cast<float> (std::fma (-(x * 0.5), x, 1.0));
    }

    return 1.0f;
}

inline float sinf (float value) {
    const uint32_t bits = std::bit_cast<uint32_t> (value) & 0x7FFFFFFFu;

    if (bits >= 1266680918u) {
	return std::sin (value);
    }

    const bool negative = std::signbit (value);
    const double x = std::fabs (static_cast<double> (value));

    if (bits > 1061752795u) {
	int n;
	double r;

	detail::reduce (x, n, r);

	double result = (n & 1) != 0 ? detail::cosPolynomial (r) : detail::sinPolynomial (r);

	// positive in the quadrants 0 and 1 of a positive argument, mirrored for a negative one
	const bool lower = (n & 3) >= 2;

	if (lower != negative) {
	    result = -result;
	}

	return static_cast<float> (result);
    }

    const double signed_x = negative ? -x : x;

    if (bits >= 1006632960u) {
	return static_cast<float> (detail::sinPolynomial (signed_x));
    }

    if (bits >= 956301312u) {
	const double cube = (signed_x * signed_x) * signed_x;

	return static_cast<float> (std::fma (-cube, 0.16666666666666666, signed_x));
    }

    return value;
}

// acosf as the Windows C runtime computes it: a rational function in float precision, for arguments of a half and more
// of the half angle, whose root is split so that its square is exact
inline float acosf (float value) {
    const uint32_t bits = std::bit_cast<uint32_t> (value) & 0x7F800000u;

    if (!(std::fabs (value) < 1.0f) || bits < 0x32800000u) {
	return std::acos (value);
    }

    const bool half = bits >= 0x3F000000u;
    const float x = std::fabs (value);
    const float r = half ? (1.0f - x) * 0.5f : x * x;
    const float root = half ? std::sqrt (r) : x;
    float p = std::fma (-0.0039613745f, r, -0.013381929f);

    p = std::fma (p, r, -0.056529868f);
    p = std::fma (p, r, 0.1841616f);

    const float u = (p * r) / std::fma (-0.8364113f, r, 1.1049696f);

    if (!half) {
	const auto tail = static_cast<double> (u * value);

	return static_cast<float> (1.5707963267948966 - (static_cast<double> (value) - (6.123233995736766e-17 - tail)));
    }

    if (value < 0.0f) {
	const double w = (static_cast<double> (root * u) - 6.123233995736766e-17) + static_cast<double> (root);

	return static_cast<float> (3.141592653589793 - (w + w));
    }

    const auto head = std::bit_cast<float> (std::bit_cast<uint32_t> (root) & 0xFFFF0000u);
    const float rest = std::fma (-head, head, r) / (head + root);

    return std::fma (u, root + root, rest + rest) + (head + head);
}

// atan2f as the Windows C runtime computes it. Finite arguments with x > 0 and y at least
// 2^13 times smaller than x give the quotient y / x; otherwise the smaller of |x| and |y| over the larger is reduced
// with a 256 entry table (ratios above 1/16), a short polynomial (above 1e-4) or taken as it is, then mirrored into the
// right octant and quadrant, all in double precision
inline float atan2f (float y, float x) {
    const auto dy = static_cast<double> (y);
    const auto dx = static_cast<double> (x);

    if (!std::isfinite (dy) || !std::isfinite (dx) || dy == 0.0 || dx == 0.0) {
	return static_cast<float> (std::atan2 (dy, dx));
    }

    const int difference = static_cast<int> ((std::bit_cast<uint64_t> (dy) >> 52) & 0x7FF)
	- static_cast<int> ((std::bit_cast<uint64_t> (dx) >> 52) & 0x7FF);

    if (difference > 26) {
	return static_cast<float> (std::atan2 (dy, dx));
    }

    if (difference < -13 && dx > 0.0) {
	if (difference >= -126) {
	    return static_cast<float> (dy / dx);
	}

	return static_cast<float> (std::atan2 (dy, dx));
    }

    if (difference < -26 && dx < 0.0) {
	return static_cast<float> (std::atan2 (dy, dx));
    }

    const double ax = std::fabs (dx);
    const double ay = std::fabs (dy);
    const bool swapped = ay > ax;
    const double num = swapped ? ax : ay;
    const double den = swapped ? ay : ax;
    double r = num / den;

    static constexpr uint64_t table[241]
	= { 0x3faff55bb72cfde9ULL, 0x3fb0f99ea71d52a6ULL, 0x3fb1f86dbf082d58ULL, 0x3fb2f719318a4a9aULL,
	    0x3fb3f59f0e7c559dULL, 0x3fb4f3fd677292fbULL, 0x3fb5f2324fd2d7b2ULL, 0x3fb6f03bdcea4b0cULL,
	    0x3fb7ee182602f10eULL, 0x3fb8ebc54478fb28ULL, 0x3fb9e94153cfdcf1ULL, 0x3fbae68a71c722b8ULL,
	    0x3fbbe39ebe6f07c3ULL, 0x3fbce07c5c3cca32ULL, 0x3fbddd21701eba6eULL, 0x3fbed98c2190043aULL,
	    0x3fbfd5ba9aac2f6dULL, 0x3fc068d584212b3dULL, 0x3fc0e6adccf40881ULL, 0x3fc1646541060850ULL,
	    0x3fc1e1fafb043726ULL, 0x3fc25f6e171a535cULL, 0x3fc2dcbdb2fba1ffULL, 0x3fc359e8edeb99a3ULL,
	    0x3fc3d6eee8c6626cULL, 0x3fc453cec6092a9eULL, 0x3fc4d087a9da4f17ULL, 0x3fc54d18ba11570aULL,
	    0x3fc5c9811e3ec269ULL, 0x3fc645bfffb3aa73ULL, 0x3fc6c1d4898933d8ULL, 0x3fc73dbde8a7d201ULL,
	    0x3fc7b97b4bce5b02ULL, 0x3fc8350be398ebc7ULL, 0x3fc8b06ee2879c28ULL, 0x3fc92ba37d050271ULL,
	    0x3fc9a6a8e96c8626ULL, 0x3fca217e601081a5ULL, 0x3fca9c231b403279ULL, 0x3fcb1696574d780bULL,
	    0x3fcb90d7529260a2ULL, 0x3fcc0ae54d768466ULL, 0x3fcc84bf8a742e6dULL, 0x3fccfe654e1d5395ULL,
	    0x3fcd77d5df205736ULL, 0x3fcdf110864c9d9dULL, 0x3fce6a148e96ec4dULL, 0x3fcee2e1451d980cULL,
	    0x3fcf5b75f92c80ddULL, 0x3fcfd3d1fc40dbe4ULL, 0x3fd025fa510665b5ULL, 0x3fd061eea03d6290ULL,
	    0x3fd09dc597d86362ULL, 0x3fd0d97ee509acb3ULL, 0x3fd1151a362431c9ULL, 0x3fd150973a9ce546ULL,
	    0x3fd18bf5a30bf178ULL, 0x3fd1c735212dd883ULL, 0x3fd2025567e47c95ULL, 0x3fd23d562b381041ULL,
	    0x3fd278372057ef45ULL, 0x3fd2b2f7fd9b5fe2ULL, 0x3fd2ed987a823cfeULL, 0x3fd328184fb58951ULL,
	    0x3fd362773707ebcbULL, 0x3fd39cb4eb76157bULL, 0x3fd3d6d129271134ULL, 0x3fd410cbad6c7d32ULL,
	    0x3fd44aa436c2af09ULL, 0x3fd4845a84d0c21bULL, 0x3fd4bdee586890e6ULL, 0x3fd4f75f73869978ULL,
	    0x3fd530ad9951cd49ULL, 0x3fd569d88e1b4cd7ULL, 0x3fd5a2e0175e0f4eULL, 0x3fd5dbc3fbbe768dULL,
	    0x3fd614840309cfe1ULL, 0x3fd64d1ff635c1c5ULL, 0x3fd685979f5fa6fdULL, 0x3fd6bdeac9cbd76cULL,
	    0x3fd6f61941e4def0ULL, 0x3fd72e22d53aa2a9ULL, 0x3fd7660752817501ULL, 0x3fd79dc6899118d1ULL,
	    0x3fd7d5604b63b3f7ULL, 0x3fd80cd46a14b1d0ULL, 0x3fd84422b8df95d7ULL, 0x3fd87b4b0c1ebedbULL,
	    0x3fd8b24d394a1b25ULL, 0x3fd8e92916f5cde8ULL, 0x3fd91fde7cd0c662ULL, 0x3fd9566d43a34907ULL,
	    0x3fd98cd5454d6b18ULL, 0x3fd9c3165cc58107ULL, 0x3fd9f93066168001ULL, 0x3fda2f233e5e530bULL,
	    0x3fda64eec3cc23fcULL, 0x3fda9a92d59e98cfULL, 0x3fdad00f5422058bULL, 0x3fdb056420ae9343ULL,
	    0x3fdb3a911da65c6cULL, 0x3fdb6f962e737efbULL, 0x3fdba473378624a5ULL, 0x3fdbd9281e528191ULL,
	    0x3fdc0db4c94ec9efULL, 0x3fdc42191ff11eb6ULL, 0x3fdc76550aad71f8ULL, 0x3fdcaa6872f3631bULL,
	    0x3fdcde53432c1350ULL, 0x3fdd121566b7f2adULL, 0x3fdd45aec9ec862bULL, 0x3fdd791f5a1226f4ULL,
	    0x3fddac670561bb4fULL, 0x3fdddf85bb026974ULL, 0x3fde127b6b0744afULL, 0x3fde4548066cf51aULL,
	    0x3fde77eb7f175a34ULL, 0x3fdeaa65c7cf28c4ULL, 0x3fdedcb6d43f8434ULL, 0x3fdf0ede98f393cfULL,
	    0x3fdf40dd0b541417ULL, 0x3fdf72b221a4e495ULL, 0x3fdfa45dd3029258ULL, 0x3fdfd5e0175fdf83ULL,
	    0x3fe0039c73c1a40bULL, 0x3fe01c341e82422dULL, 0x3fe034b709250488ULL, 0x3fe04d25314342e5ULL,
	    0x3fe0657e94db30cfULL, 0x3fe07dc3324e9b38ULL, 0x3fe095f30861a58fULL, 0x3fe0ae0e1639866cULL,
	    0x3fe0c6145b5b43daULL, 0x3fe0de05d7aa6f7cULL, 0x3fe0f5e28b67e295ULL, 0x3fe10daa77307a0dULL,
	    0x3fe1255d9bfbd2a8ULL, 0x3fe13cfbfb1b056eULL, 0x3fe1548596376469ULL, 0x3fe16bfa6f5137e1ULL,
	    0x3fe1835a88be7c13ULL, 0x3fe19aa5e5299f99ULL, 0x3fe1b1dc87904284ULL, 0x3fe1c8fe7341f64fULL,
	    0x3fe1e00babdefeb3ULL, 0x3fe1f7043557138aULL, 0x3fe20de813e823b1ULL, 0x3fe224b74c1d192aULL,
	    0x3fe23b71e2cc9e6aULL, 0x3fe25217dd17e501ULL, 0x3fe268a940696da6ULL, 0x3fe27f261273d1b3ULL,
	    0x3fe2958e59308e30ULL, 0x3fe2abe21aded073ULL, 0x3fe2c2215e024465ULL, 0x3fe2d84c2961e48bULL,
	    0x3fe2ee628406cbcaULL, 0x3fe30464753b090aULL, 0x3fe31a52048874beULL, 0x3fe3302b39b78856ULL,
	    0x3fe345f01cce37bbULL, 0x3fe35ba0b60eccceULL, 0x3fe3713d0df6c503ULL, 0x3fe386c52d3db11eULL,
	    0x3fe39c391cd41719ULL, 0x3fe3b198e5e2564aULL, 0x3fe3c6e491c78dc4ULL, 0x3fe3dc1c2a188504ULL,
	    0x3fe3f13fb89e96f4ULL, 0x3fe4064f47569f48ULL, 0x3fe41b4ae06fea41ULL, 0x3fe430328e4b26d5ULL,
	    0x3fe445065b795b55ULL, 0x3fe459c652badc7fULL, 0x3fe46e727efe4715ULL, 0x3fe4830aeb5f7bfdULL,
	    0x3fe4978fa3269ee1ULL, 0x3fe4ac00b1c71762ULL, 0x3fe4c05e22de94e4ULL, 0x3fe4d4a8023414e8ULL,
	    0x3fe4e8de5bb6ec04ULL, 0x3fe4fd013b7dd17eULL, 0x3fe51110adc5ed81ULL, 0x3fe5250cbef1e9faULL,
	    0x3fe538f57b89061eULL, 0x3fe54ccaf0362c8fULL, 0x3fe5608d29c70c34ULL, 0x3fe5743c352b33b9ULL,
	    0x3fe587d81f732fbaULL, 0x3fe59b60f5cfab9dULL, 0x3fe5aed6c5909517ULL, 0x3fe5c2399c244260ULL,
	    0x3fe5d58987169b18ULL, 0x3fe5e8c6941043cfULL, 0x3fe5fbf0d0d5cc49ULL, 0x3fe60f084b46e05eULL,
	    0x3fe6220d115d7b8dULL, 0x3fe634ff312d1f3bULL, 0x3fe647deb8e20b8fULL, 0x3fe65aabb6c07b02ULL,
	    0x3fe66d663923e086ULL, 0x3fe6800e4e7e2857ULL, 0x3fe692a40556fb6aULL, 0x3fe6a5276c4b0575ULL,
	    0x3fe6b798920b3d98ULL, 0x3fe6c9f7855c3198ULL, 0x3fe6dc44551553aeULL, 0x3fe6ee7f10204aefULL,
	    0x3fe700a7c5784633ULL, 0x3fe712be84295198ULL, 0x3fe724c35b4fae7bULL, 0x3fe736b65a172dffULL,
	    0x3fe748978fba8e0fULL, 0x3fe75a670b82d8d8ULL, 0x3fe76c24dcc6c6c0ULL, 0x3fe77dd112ea22c7ULL,
	    0x3fe78f6bbd5d315eULL, 0x3fe7a0f4eb9c19a2ULL, 0x3fe7b26cad2e50fdULL, 0x3fe7c3d311a6092bULL,
	    0x3fe7d528289fa093ULL, 0x3fe7e66c01c114fdULL, 0x3fe7f79eacb97898ULL, 0x3fe808c03940694aULL,
	    0x3fe819d0b7158a4cULL, 0x3fe82ad036000005ULL, 0x3fe83bbec5cdee22ULL, 0x3fe84c9c7653f7eaULL,
	    0x3fe85d69576cc2c5ULL, 0x3fe86e2578f87ae5ULL, 0x3fe87ed0eadc5a2aULL, 0x3fe88f6bbd023118ULL,
	    0x3fe89ff5ff57f1f7ULL, 0x3fe8b06fc1cf3dfeULL, 0x3fe8c0d9145cf49dULL, 0x3fe8d13206f8c4caULL,
	    0x3fe8e17aa99cc05dULL, 0x3fe8f1b30c44f167ULL, 0x3fe901db3eeef187ULL, 0x3fe911f35199833bULL,
	    0x3fe921fb54442d18ULL };

    if (r > 0.0625) {
	const int index = static_cast<int> (std::fma (256.0, r, 0.5));
	const double scaledDen = den * 256.0;
	const auto fi = static_cast<double> (index);
	const double top = std::fma (num, 256.0, -(den * fi));
	const double bottom = std::fma (num, fi, scaledDen);
	const double q = top / bottom;
	const double q2 = q * q;
	const double base = q + std::bit_cast<double> (table[index - 16]);

	r = std::fma (-(q2 * q), std::bit_cast<double> (0x3fd5555555550877ULL), base);
    } else if (!(0.0001 > r)) {
	const double r2 = r * r;
	double poly = std::fma (
	    -std::bit_cast<double> (0x3fc2492482bd6be1ULL), r2, std::bit_cast<double> (0x3fc99999999643a3ULL)
	);

	poly = std::fma (-poly, r2, std::bit_cast<double> (0x3fd5555555555538ULL));
	r = std::fma (-(r2 * r), poly, r);
    }

    if (swapped) {
	r = 1.5707963267948966 - r;
    }

    if (dx < 0.0) {
	r = 3.141592653589793 - r;
    }

    if (dy < 0.0) {
	r = -r;
    }

    return static_cast<float> (r);
}
}
