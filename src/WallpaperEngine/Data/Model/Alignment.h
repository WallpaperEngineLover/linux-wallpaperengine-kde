#pragma once

#include "Object.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

namespace WallpaperEngine::Data::Model {
// the nine names of WE's alignment table, in its order; the image setter, the text anchor and the script enums read it
inline constexpr std::array<std::string_view, 9> ALIGNMENT_NAMES
    = { "topleft", "top", "topright", "left", "center", "right", "bottomleft", "bottom", "bottomright" };

inline constexpr std::array<uint32_t, 9> ALIGNMENT_FLAGS = {
    ImageAlignment_Top | ImageAlignment_Left,
    ImageAlignment_Top,
    ImageAlignment_Top | ImageAlignment_Right,
    ImageAlignment_Left,
    ImageAlignment_Center,
    ImageAlignment_Right,
    ImageAlignment_Bottom | ImageAlignment_Left,
    ImageAlignment_Bottom,
    ImageAlignment_Bottom | ImageAlignment_Right,
};

inline std::optional<uint32_t> alignmentFlags (std::string_view name) {
    for (size_t index = 0; index < ALIGNMENT_NAMES.size (); index++) {
	if (ALIGNMENT_NAMES[index] == name) {
	    return ALIGNMENT_FLAGS[index];
	}
    }

    return std::nullopt;
}
}
