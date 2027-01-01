#pragma once

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace WallpaperEngine::Data::Utils {
inline void put16 (std::vector<uint8_t>& out, const uint16_t value) {
    out.push_back (static_cast<uint8_t> (value & 0xff));
    out.push_back (static_cast<uint8_t> (value >> 8));
}

inline void put32 (std::vector<uint8_t>& out, const uint32_t value) {
    for (int i = 0; i < 4; i++) {
	out.push_back (static_cast<uint8_t> (value >> (8 * i)));
    }
}

inline void putFloat (std::vector<uint8_t>& out, const float value) {
    uint32_t bits = 0;

    std::memcpy (&bits, &value, 4);
    put32 (out, bits);
}

// up to the first zero: whoever reads it goes on behind that one
inline void putText (std::vector<uint8_t>& out, const std::string& text) {
    out.insert (out.end (), text.c_str (), text.c_str () + std::strlen (text.c_str ()) + 1);
}
}
