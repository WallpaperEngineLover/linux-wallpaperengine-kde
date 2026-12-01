#pragma once

#include <array>
#include <cstddef>
#include <cstdlib>
#include <string>

namespace WallpaperEngine::Editor {
// the numbers of a "x y z" string like the compiler reads them: atof of each space separated word, a missing word is 0
template <size_t N> std::array<float, N> spacedFloats (const std::string& text) {
    std::array<float, N> numbers {};
    const char* at = text.c_str ();

    for (float& number : numbers) {
	if (*at == '\0') {
	    break;
	}

	number = static_cast<float> (std::strtod (at, nullptr));

	while (*at != '\0' && *at != ' ') {
	    at++;
	}

	while (*at == ' ') {
	    at++;
	}
    }

    return numbers;
}
}
