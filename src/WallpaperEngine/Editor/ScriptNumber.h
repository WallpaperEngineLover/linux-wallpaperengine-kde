#pragma once

#include <charconv>
#include <cmath>
#include <cstdlib>
#include <string>

namespace WallpaperEngine::Editor {
// a number the way JavaScript writes it: the shortest digits that read back as the same double, with an exponent only
// below 1e-6 and from 1e21 on
inline std::string scriptNumber (double value) {
    if (std::isnan (value)) {
	return "NaN";
    }

    // -0 is 0 too
    if (value == 0.0) {
	return "0";
    }

    const std::string sign = value < 0.0 ? "-" : "";

    if (std::isinf (value)) {
	return sign + "Infinity";
    }

    char text[32];
    const auto done = std::to_chars (text, text + sizeof (text), std::abs (value), std::chars_format::scientific);
    std::string digits (text, done.ptr);
    const size_t mark = digits.find ('e');
    const int exponent = std::atoi (digits.c_str () + mark + 1);

    digits.resize (mark);

    if (digits.size () > 1) {
	digits.erase (1, 1);
    }

    const int count = static_cast<int> (digits.size ());

    if (exponent < -6 || exponent > 20) {
	return sign + digits.substr (0, 1) + (count > 1 ? "." + digits.substr (1) : "") + (exponent < 0 ? "e-" : "e+")
	    + std::to_string (std::abs (exponent));
    }

    if (exponent < 0) {
	return sign + "0." + std::string (static_cast<size_t> (-exponent - 1), '0') + digits;
    }

    if (count <= exponent + 1) {
	return sign + digits + std::string (static_cast<size_t> (exponent + 1 - count), '0');
    }

    return sign + digits.insert (static_cast<size_t> (exponent) + 1, ".");
}
}
